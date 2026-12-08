// Terra's toy generator (terra_toy.h).

#include "cartographer/terra_toy.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <numbers>
#include <vector>

#include "fatal.h"

namespace cartographer::terra {

namespace {

// Placeholders, all, judged by eye (v0.2.15 steps f and g).
//   landmass, the height in units: amplitude λ/32 an octave from 65,536
//   down to 4 (step g, owner: the 2D height reaches into the 3D, the 2D
//   itself sampling down to 16 at the handover's 4-unit spacing), so every
//   octave's steepest slope is about 0.28 at gain ½: one uniform spectrum
//   (owner, 2026-12-05: "vanilla" terrain, smooth at the fine end, to start
//   nonlinear transformations from). Above it the continental tier,
//   524,288 to 131,072: 4,000 at gain 0.6, flatter than the λ/32 line, so
//   the terrain sits "on top" of gentle continents (owner, 2026-12-05); its
//   finest, 1,440, is under the far band's 2,048, the one rise in the
//   spectrum. 2× the λ/64 first tried, with steepness to come from other
//   fields multiplying it. Peaks (over 4.2 million units square, four
//   seeds): mean max 8,424, worst 8,683 (at continental 0.8 they were
//   9,650 and 9,986).
//   caves, the 3D field that carves: 512 down to 4 (owner, 2026-12-05: 512
//   added for bigger chambers), gain 0.6, normalised so the amplitudes sum
//   to 1.
// Tiers by wavelength (worldgen/seed-keys): near up to 32, mid 64 to 256,
// far 512 to 65,536, continental above.
constexpr double kCavesSum = 2.4580096;  // Σ 0.6^i, i = 0..7
constexpr Band kLandmass[] = {
    {Tier::Continental, 0, 3, 524288.0, 4000.0, 0.6f},
    {Tier::Far, 3, 8, 65536.0, 2048.0, 0.5f},
    {Tier::Mid, 11, 3, 256.0, 8.0, 0.5f},
    {Tier::Near, 14, 4, 32.0, 1.0, 0.5f},
};
// erosion and erosionDetail: one octave each, at 16,384 and 8,192
// (together the noise of the two-octave field they replace).
constexpr Band kErosion[] = {
    {Tier::Far, 0, 1, 16384.0, 1.0, 0.5f},
};
constexpr Band kErosionDetail[] = {
    {Tier::Far, 0, 1, 8192.0, 1.0, 0.5f},
};
// ranges: one octave at 65,536 (its zero lines about 6 miles apart);
// mountains: ridged, 32,768 down to 512 in the far tier and 256 down to 64
// in the mid, gain 0.5 throughout (amplitudes relative: the height scales).
constexpr Band kRanges[] = {
    {Tier::Far, 0, 1, 65536.0, 1.0, 0.5f},
};
constexpr Band kMountains[] = {
    {Tier::Far, 0, 7, 32768.0, 1.0, 0.5f},
    {Tier::Mid, 7, 3, 256.0, 1.0 / 128.0, 0.5f},
};
constexpr Band kCaves[] = {
    {Tier::Far, 0, 1, 512.0, 1.0 / kCavesSum, 0.6f},
    {Tier::Mid, 1, 3, 256.0, 0.6 / kCavesSum, 0.6f},
    {Tier::Near, 4, 4, 32.0, 0.1296 / kCavesSum, 0.6f},
};

// The tuning the tables are built from (tune), and whether they are.
Tuning gTuning = defaultTuning();
std::atomic<bool> gBuilt{false};

struct Table {
    std::array<Band, std::size(kLandmass)> landmass;  // kLandmass with the tuned gains
    BiasProfile bias;
    std::array<ErosionBand, kTierCount> erosion{};                   // per tier (continental: ×1)
    std::array<double, kTierCount> gainSlope{}, amplitude{};       // per tier: the factor's steepest per unit x, the band's unscaled amplitude
    double knee = 0.1;
    MountainTuning mountains;
    double terraceSlope = 1.0;  // the terrace mix's steepest per unit of R
    std::array<std::vector<Octave>, kFieldIdCount> octaves;
    std::array<double, kFieldIdCount> total{};
};

std::span<const Band> bandsOf(const Table& t, Field f) {
    switch (f) {
        case Field::Landmass: return t.landmass;
        case Field::Erosion: return kErosion;
        case Field::ErosionDetail: return kErosionDetail;
        case Field::Ranges: return kRanges;
        case Field::Mountains: return kMountains;
        case Field::Caves: return kCaves;
    }
    return {};
}

Table build() {
    Table t;
    for (std::size_t i = 0; i < t.landmass.size(); ++i) {
        t.landmass[i] = kLandmass[i];
        t.landmass[i].gain = gTuning.landmassGain[static_cast<std::size_t>(kLandmass[i].tier)];
    }
    t.bias = kDefaultBias;
    t.bias.deepFloor = gTuning.caveFloor;
    t.erosion.fill({1.0, 1.0, 0.0});
    const ErosionTuning& e = gTuning.erosion;
    t.erosion[static_cast<std::size_t>(Tier::Far)] = {e.far.floor, e.far.max, 0.0};
    t.erosion[static_cast<std::size_t>(Tier::Mid)] = e.mid;
    t.erosion[static_cast<std::size_t>(Tier::Near)] = e.near;
    t.knee = e.knee;
    FATAL_UNLESS(t.knee >= 0.0 && t.knee < 1.0, "erosion's knee out of [0, 1)");
    FATAL_UNLESS(e.far.max <= 1.0, "erosion's far max over 1 (the far tiles' 16-bit span)");
    // d/dv at most (v the mix): the smoothstep's 1.5 (max − floor) /
    // (1 − knee) per unit of its input, u's 2 φ(0) / σ per unit v, and the
    // triangle wave's 2 · rounds.
    const double du = 2.0 / (kErosionSigma * std::sqrt(2.0 * std::numbers::pi));
    for (std::size_t i = 0; i < kTierCount; ++i) {
        const ErosionBand& b = t.erosion[i];
        FATAL_UNLESS(b.floor > 0.0 && b.floor <= b.max && b.rounds >= 0.0, "an erosion band out of range");
        const double input = i == static_cast<std::size_t>(Tier::Far) ? 1.0 : 2.0 * b.rounds;
        t.gainSlope[i] = 1.5 * (b.max - b.floor) / (1.0 - t.knee) * input * du;
    }
    t.mountains = gTuning.mountains;
    {
        const MountainTuning& m = t.mountains;
        FATAL_UNLESS(m.height >= 0.0 && m.width > 0.0 && m.edge > 0.0 && m.talus >= 0.0 && m.cliffCap >= 0.0 && m.step > 0.0 &&
                         m.riser > 0.0 && m.riser <= 1.0 && m.terrace >= 0.0 && m.terrace <= 1.0,
                     "a mountain tuning out of range");
        t.terraceSlope = (1.0 - m.terrace) + 1.5 * m.terrace / m.riser;
    }
    for (Field f : kFields) {
        auto& out = t.octaves[fieldId(f)];
        for (const Band& b : bandsOf(t, f)) {
            FATAL_UNLESS(b.first == out.size(), "a field's bands out of order");
            double a = b.amplitude;
            const auto ti = static_cast<std::size_t>(b.tier);
            for (int i = 0; i < b.count; ++i, a *= static_cast<double>(b.gain)) {
                const double scale = f == Field::Landmass ? t.erosion[ti].max : 1.0;
                out.push_back({b.first + static_cast<std::uint32_t>(i), b.top / static_cast<double>(1 << i), a * scale, b.tier});
                if (f == Field::Landmass) t.amplitude[ti] += a;
            }
        }
        for (const Octave& o : out) t.total[fieldId(f)] += o.amplitude;
    }
    gBuilt = true;
    return t;
}

const Table& table() {
    static const Table t = build();
    return t;
}

double lerp(double a, double b, double s) { return a + (b - a) * s; }

}  // namespace

const char* fieldName(Field f) {
    switch (f) {
        case Field::Landmass: return "landmass";
        case Field::Erosion: return "erosion";
        case Field::ErosionDetail: return "erosionDetail";
        case Field::Ranges: return "ranges";
        case Field::Mountains: return "mountains";
        case Field::Caves: return "caves";
    }
    return "?";
}

Tuning defaultTuning() {
    Tuning t{};
    for (const Band& b : kLandmass) t.landmassGain[static_cast<std::size_t>(b.tier)] = b.gain;
    t.caveFloor = kDefaultBias.deepFloor;
    t.erosion = kDefaultErosion;
    t.mountains = kDefaultMountains;
    return t;
}

void tune(const Tuning& t) {
    FATAL_UNLESS(!gBuilt, "the terrain tuned after its tables were in use");
    gTuning = t;
}

const BiasProfile& biasProfile() { return table().bias; }

std::span<const Band> bands(Field f) { return bandsOf(table(), f); }

int octavesSampled(const Band& b, double finest) {
    int n = 0;
    while (n < b.count && b.top / static_cast<double>(1 << n) >= finest) ++n;
    return n;
}

double bandAmplitude(const Band& b, int n) {
    double sum = 0.0, a = b.amplitude;
    for (int i = 0; i < n; ++i, a *= static_cast<double>(b.gain)) sum += a;
    return sum;
}

std::span<const Octave> octaves(Field f) { return table().octaves[fieldId(f)]; }

namespace {

double fieldOmitted(Field f, std::int64_t spacing) {
    double sum = 0.0;
    if (sampledInFull(f)) return 0.0;
    for (const Octave& o : octaves(f))
        if (o.wavelength < finestSampled(spacing)) sum += o.amplitude;
    return sum;
}

// R's change per unit of the ridged sum, at most: height / A (R's steepest
// in r / A is the height: ((r / A + 1) / 2) ≤ 1).
double mountainScale() {
    const Table& t = table();
    return t.mountains.height / t.total[fieldId(Field::Mountains)];
}

// M's range: [−terrace × step, height + terrace × step].
double mountainRange() {
    const MountainTuning& m = table().mountains;
    return m.height + 2.0 * m.terrace * m.step;
}

// M's change for R's change dr: the terrace's steepest times it, or dr
// plus terrace × step (a stair moves at most a step more than R), never
// past M's range.
double mountainDelta(double dr) {
    const Table& t = table();
    return std::min(std::min(t.terraceSlope * dr, dr + t.mountains.terrace * t.mountains.step), mountainRange());
}

// The belt at |q|.
double beltAt(double a, const MountainTuning& m) {
    if (a <= m.width) return 1.0;
    if (a >= m.width + m.edge) return 0.0;
    const double x = 1.0 - (a - m.width) / m.edge;
    return x * x * (3.0 - 2.0 * x);
}

}  // namespace

bool mountainsOn() { return table().mountains.height > 0.0; }

double omittedAmplitude(Field f, std::int64_t spacing) {
    const double base = fieldOmitted(f, spacing);
    if (f != Field::Landmass || !mountainsOn()) return base;
    // The belt is the same at every spacing (ranges in full): max of base's
    // and M's.
    return std::max(base, mountainDelta(mountainScale() * fieldOmitted(Field::Mountains, spacing)));
}

double erosionMax(Tier tier) { return table().erosion[static_cast<std::size_t>(tier)].max; }

namespace {

// erf(x) for x ≥ 0, Abramowitz and Stegun 7.1.27 (terra_toy.h).
inline double erfApprox(double x) {
    const double p = 1.0 + x * (0.278393 + x * (0.230389 + x * (0.000972 + x * 0.078108)));
    const double p2 = p * p;
    return 1.0 - 1.0 / (p2 * p2);
}

}  // namespace

ErosionAt erosionAt(double n0, double n1) {
    // 2Φ(|v| / σ) − 1 for each mix.
    constexpr double k = 1.0 / (kErosionSigma * std::numbers::sqrt2);
    return {erfApprox(std::abs(n0 + 0.5 * n1) * k), erfApprox(std::abs(n1 - 0.5 * n0) * k)};
}

ErosionCurve erosionCurve(Tier tier) {
    const Table& t = table();
    const ErosionBand& b = t.erosion[static_cast<std::size_t>(tier)];
    return {b.floor, b.max, b.rounds, t.knee, tier == Tier::Far};
}

namespace {

double fieldBetween(Field f, std::int64_t spacing, double reach);

}  // namespace

double betweenSamples(Field f, std::int64_t spacing, double reach) {
    const double base = fieldBetween(f, spacing, reach);
    if (f != Field::Landmass || !mountainsOn()) return base;
    const Table& t = table();
    const double m = mountainDelta(mountainScale() * fieldBetween(Field::Mountains, spacing, reach));
    // b's change: the smoothstep's steepest 1.5 / edge per unit of q.
    const double db = std::min(1.5 / t.mountains.edge * fieldBetween(Field::Ranges, spacing, reach), 1.0);
    return std::max(base, m) + t.mountains.cliffCap * db;
}

namespace {

double fieldBetween(Field f, std::int64_t spacing, double reach) {
    const Table& t = table();
    double sum = 0.0;
    // A scaled band's factor changing over `reach` (never past its range).
    if (f == Field::Landmass)
        for (const Band& b : t.landmass) {
            const auto ti = static_cast<std::size_t>(b.tier);
            const ErosionBand& e = t.erosion[ti];
            if (e.floor == e.max || octavesSampled(b, finestSampled(spacing)) == 0) continue;
            // Either mix moves at most |Δn₀| + |Δn₁| / 2 or |Δn₁| + |Δn₀| / 2.
            const double d0 = betweenSamples(Field::Erosion, spacing, reach), d1 = betweenSamples(Field::ErosionDetail, spacing, reach);
            const double dv = b.tier == Tier::Far ? d0 + 0.5 * d1 : d1 + 0.5 * d0;
            sum += t.amplitude[ti] * std::min(t.gainSlope[ti] * dv, e.max - e.floor);
        }
    const double finest = sampledInFull(f) ? 0.0 : finestSampled(spacing);
    const double ridged = ridgedField(f) ? 2.0 : 1.0;  // 1 − 2|n|: twice the noise's slope
    for (const Octave& o : octaves(f))
        if (o.wavelength >= finest)
            sum += std::min(ridged * kNoiseSlope * o.amplitude / o.wavelength * reach, 2.0 * o.amplitude);  // never past its range
    return sum;
}

}  // namespace

double localSurfaceMargin(std::int64_t spacing, double reach, double qLo, double qHi) {
    const double base = fieldOmitted(Field::Landmass, spacing) + fieldBetween(Field::Landmass, spacing, reach);
    if (!mountainsOn()) return base;
    const MountainTuning& m = table().mountains;
    // q anywhere in the node: its sampled range widened by its own change
    // over the reach (in full: nothing omitted); b falls with |q|.
    const double mq = fieldBetween(Field::Ranges, spacing, reach), lo = qLo - mq, hi = qHi + mq;
    const double aMin = lo <= 0.0 && hi >= 0.0 ? 0.0 : std::min(std::abs(lo), std::abs(hi)), aMax = std::max(std::abs(lo), std::abs(hi));
    if (beltAt(aMin, m) == 0.0) return base;  // no range here: the base alone
    const double mountain =
        mountainDelta(mountainScale() * (fieldOmitted(Field::Mountains, spacing) + fieldBetween(Field::Mountains, spacing, reach)));
    // b's change from a sample to a point within reach (the samples hold b
    // itself), only where the widened |q| meets the edge.
    const bool edge = aMin < m.width + m.edge && aMax > m.width;
    const double db = edge ? std::min(1.5 / m.edge * mq, 1.0) : 0.0;
    return std::max(base, mountain) + m.cliffCap * db;
}

double withMountains(double base, double q, double ridged) {
    const Table& t = table();
    const MountainTuning& m = t.mountains;
    if (m.height <= 0.0) return base;
    // The belt.
    const double b = beltAt(std::abs(q), m);
    if (b == 0.0) return base;
    // The ridged surface, then its cliff bands.
    const double u = 0.5 * (ridged / t.total[fieldId(Field::Mountains)] + 1.0);
    const double r = m.height * u * u;
    const double steps = r / m.step;
    const double i = std::floor(steps), fr = steps - i;
    double up = 0.0;
    if (fr > 1.0 - m.riser) {
        const double x = (fr - (1.0 - m.riser)) / m.riser;
        up = x * x * (3.0 - 2.0 * x);
    }
    const double mountain = r + m.terrace * (m.step * (i + up) - r);
    // The smooth ramp over the base (the talus at the foot), capped.
    const double x = mountain - base, k = m.talus;
    const double ramp = x >= k ? x : x <= -k ? 0.0 : (x + k) * (x + k) / (4.0 * k);
    return base + b * std::min(ramp, m.cliffCap);
}

double totalAmplitude(Field f) { return table().total[fieldId(f)]; }

double lowestSurface() { return kSeaLevel - totalAmplitude(Field::Landmass); }

double bias(double d, const BiasProfile& p) {
    FATAL_UNLESS(d > 0.0, "the bias above the surface, where nothing is solid");
    if (d < p.crustDepth) return p.crust;
    if (d < p.fallDepth) return lerp(p.crust, p.deepFloor, (d - p.crustDepth) / (p.fallDepth - p.crustDepth));
    return p.deepFloor;
}

WorldgenMaterial material(double z, bool solid, double top, double crustDepth) {
    if (!solid) return z < kSeaLevel && z >= top - crustDepth ? kWater : kWorldgenAir;
    const double depth = top - z;  // below the column's top face
    if (top > kSeaLevel) return depth < 1.0 ? kGrass : depth < kSoilDepth ? kDirt : kStone;
    return depth < kSoilDepth ? kGravel : kStone;
}

WorldgenMaterial waterBand(double depth) {
    int b = 0;
    while (b < 4 && depth >= kWaterBandDepths[b]) ++b;
    return kWaterBands[b];
}

const WorldgenPalette& palette() {
    static constexpr WorldgenPaletteEntry kEntries[] = {
        {kGrass, "grass", "01M8F3N34M3986D3R50903C7NN"},
        {kDirt, "dirt", "01M8F3N34KP3V5GR6YZN05KRG3"},
        {kStone, "stone", "01M8F3N34NT0J4AT96PQW8A0GH"},
        {kGravel, "gravel", "01M8F3N34M3986D3R50903C7NP"},
        {kWater, "water", "01M93FNT8TTJRN7HX5FPV4HERK"},  // static_water (v0.2.14 step f), until fluids
        // Coarse water by depth band (opaque_water_1 to _5), shallowest first.
        {kWaterBands[0], "water, under 2 deep", "01M93KW0Q3GEX4H4PTD87K40Y2"},
        {kWaterBands[1], "water, 2 to 6 deep", "01M93KW0Q3GEX4H4PTD87K40Y3"},
        {kWaterBands[2], "water, 6 to 14 deep", "01M93KW0Q4H5JA8VPFN70Y213M"},
        {kWaterBands[3], "water, 14 to 30 deep", "01M93KW0Q4H5JA8VPFN70Y213N"},
        {kWaterBands[4], "water, 30 or more deep", "01M93KW0Q4H5JA8VPFN70Y213P"},
    };
    static constexpr WorldgenPalette kPalette{kEntries};
    return kPalette;
}

}  // namespace cartographer::terra
