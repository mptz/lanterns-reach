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

// Placeholders, all, judged by eye (v0.2.15 steps f to h).
//   landmass, the height in units: one series at gain ½ from 262,144 down
//   to 4 (owner, 2026-12-05: the top octave 262,144, continents about 25
//   miles across; height to come from the ridged mountains, so landmass's
//   own relief gentle, peaking near 4,000), its top amplitude kLandmassTop:
//   every octave's steepest slope the same, about 0.36 of the λ/32 line's
//   0.28. Peaks (1024² samples at 4,096 spacing, seed "lantern"): 4,237,
//   lowest −4,521 (0.70 of the summed amplitude, about 6,000).
//   caves, the 3D field that carves: 512 down to 4 (owner, 2026-12-05: 512
//   added for bigger chambers), gain 0.6, normalised so the amplitudes sum
//   to 1.
// Tiers by wavelength (seed_keys.h): near up to 512, far from 1,024.
constexpr double kLandmassTop = 3000.0;
constexpr double kCavesSum = 2.4580096;  // Σ 0.6^i, i = 0..7
constexpr Band kLandmass[] = {
    {Tier::Far, 0, 9, 262144.0, kLandmassTop, 0.5f},
    {Tier::Near, 9, 8, 512.0, kLandmassTop / 512.0, 0.5f},
};
// erosion (E): landmass's wavelengths, each octave weighing 1 (its sum
// decays: terra_toy.h).
constexpr Band kErosion[] = {
    {Tier::Far, 0, 9, 262144.0, 1.0, 1.0f},
    {Tier::Near, 9, 8, 512.0, 1.0, 1.0f},
};
// ranges: one octave at 65,536 (its zero lines about 6 miles apart);
// trigger (T): 65,536 and 32,768, the ranges along its zero lines;
// mountains: ridged, 65,536 down to 4 (owner, 2026-12-05: features at the
// trigger's scale, knife-edges to a few feet), gain 0.5 throughout
// (amplitudes relative: the height scales).
constexpr Band kRanges[] = {
    {Tier::Far, 0, 1, 65536.0, 1.0, 0.5f},
};
constexpr Band kTrigger[] = {
    {Tier::Far, 0, 2, 131072.0, 1.0, 0.5f},
};
// terraces (C, the terrace control): as erosion's, each octave weighing 1
// (its sum decays).
constexpr Band kTerraces[] = {
    {Tier::Far, 0, 9, 262144.0, 1.0, 1.0f},
    {Tier::Near, 9, 8, 512.0, 1.0, 1.0f},
};
constexpr Band kMountains[] = {
    {Tier::Far, 0, 7, 65536.0, 1.0, 0.5f},
    {Tier::Near, 7, 8, 512.0, 1.0 / 128.0, 0.5f},
};
constexpr Band kCaves[] = {
    {Tier::Near, 0, 8, 512.0, 1.0 / kCavesSum, 0.6f},
};

// The tuning the tables are built from (tune), and whether they are.
Tuning gTuning = defaultTuning();
std::atomic<bool> gBuilt{false};

struct Table {
    std::array<Band, std::size(kLandmass)> landmass;      // kLandmass with the tuned gains
    BiasProfile bias;
    ErosionTuning erosionTuning;  // its far, mid and near curve points by wavelength, not tiers
    MountainTuning mountains;
    TerraceTuning terraces;
    std::vector<Step> schedule;  // the per-octave engine's (terra_toy.h)
    std::array<std::vector<Octave>, kFieldIdCount> octaves;
    std::array<double, kFieldIdCount> total{};
};

std::span<const Band> bandsOf(const Table& t, Field f) {
    switch (f) {
        case Field::Landmass: return t.landmass;
        case Field::Erosion: return kErosion;
        case Field::Ranges: return kRanges;
        case Field::Trigger: return kTrigger;
        case Field::Terraces: return kTerraces;
        case Field::Mountains: return kMountains;
        case Field::Caves: return kCaves;
    }
    return {};
}

// Erosion's curves for an octave of landmass (terra_toy.h): the far curve
// down to the far band's finest (512, so no far octave exceeds its max:
// the far tiles' 16-bit span), then far to mid by 128 (log₂ 7, the mid
// band's centre) and mid to near by 11 (log₂ 3.5, the near band's), in
// log₂ wavelength.
struct Table;
ErosionBand erosionRange(const Table& t, double wavelength);

Table build() {
    Table t;
    for (std::size_t i = 0; i < t.landmass.size(); ++i) {
        t.landmass[i] = kLandmass[i];
        t.landmass[i].gain = gTuning.landmassGain[static_cast<std::size_t>(kLandmass[i].tier)];
    }
    t.bias = kDefaultBias;
    t.bias.deepFloor = gTuning.caveFloor;
    const ErosionTuning& e = gTuning.erosion;
    t.erosionTuning = e;
    FATAL_UNLESS(e.decay >= 0.0 && e.decay < 1.0 && e.spread > 0.0, "erosion's decay out of [0, 1), or its spread not positive");
    FATAL_UNLESS(e.far.max <= 1.0, "erosion's far max over 1 (the far tiles' 16-bit span)");
    for (const ErosionBand& b : {e.far, e.mid, e.near}) FATAL_UNLESS(b.floor > 0.0 && b.floor <= b.max, "an erosion band out of range");
    t.mountains = gTuning.mountains;
    t.terraces = gTuning.terraces;
    {
        const TerraceTuning& tr = t.terraces;
        FATAL_UNLESS(tr.k >= 0.0 && tr.riser > 0.0 && tr.riser <= 1.0 && tr.spreadF > 0.0 && tr.spreadR > 0.0 && tr.decay >= 0.0 &&
                         tr.decay < 1.0,
                     "a terrace tuning out of range");
    }
    {
        const MountainTuning& m = t.mountains;
        FATAL_UNLESS(m.height >= 0.0 && m.width > 0.0 && m.edge > 0.0 && m.talus >= 0.0 && m.cliffCap >= 0.0 && m.strength >= 0.0 &&
                         m.strength <= 1.0 && m.depth >= 0.0 && m.fade > 0.0 && m.coast > 0.0 && m.coast <= 1.0 &&
                         m.shelf > 0.0 && m.trench >= 0.0 && m.triggerLevel <= 1.0 && m.continentGain >= 0.0 && m.lift >= 0 && m.lift <= 9,
                     "a mountain tuning out of range");
    }
    for (Field f : kFields) {
        auto& out = t.octaves[fieldId(f)];
        for (const Band& b : bandsOf(t, f)) {
            FATAL_UNLESS(b.first == out.size(), "a field's bands out of order");
            double a = b.amplitude;
            for (int i = 0; i < b.count; ++i, a *= static_cast<double>(b.gain)) {
                out.push_back({b.first + static_cast<std::uint32_t>(i), b.top / static_cast<double>(1 << i), a, b.tier});
            }
        }
        for (const Octave& o : out) t.total[fieldId(f)] += o.amplitude;
    }
    // The schedule: every octave of C, F and R, coarsest first, C then F
    // then R at a wavelength; σ, C's sd down to each wavelength.
    {
        const auto add = [&](Field f) {
            for (const Band& b : bandsOf(t, f)) {
                double a = b.amplitude;
                for (int i = 0; i < b.count; ++i, a *= static_cast<double>(b.gain)) {
                    Step s{f, b, i, b.top / static_cast<double>(1 << i), a};
                    // R's octaves in M's units: M = height × R / A + the lift
                    // (+ the trigger's offset), so each adds height / A × its own.
                    if (f == Field::Mountains) s.amplitude *= t.mountains.height / t.total[fieldId(Field::Mountains)];
                    s.lifts = f == Field::Landmass && t.mountains.height > 0.0 && b.first + static_cast<std::uint32_t>(i) + 1 == static_cast<std::uint32_t>(t.mountains.lift);
                    if (f == Field::Landmass) {
                        const ErosionBand r = erosionRange(t, s.wavelength);
                        s.floor = r.floor;
                        s.max = r.max;
                    }
                    s.terraced = t.terraces.k > 0.0 && (f == Field::Landmass || f == Field::Mountains);
                    t.schedule.push_back(s);
                }
            }
        };
        if (t.terraces.k > 0.0) add(Field::Terraces);
        add(Field::Erosion);
        add(Field::Landmass);
        if (t.mountains.height > 0.0) add(Field::Mountains);
        const auto order = [](Field f) { return f == Field::Terraces ? 0 : f == Field::Erosion ? 1 : f == Field::Landmass ? 2 : 3; };
        std::stable_sort(t.schedule.begin(), t.schedule.end(), [&](const Step& l, const Step& r) {
            return l.wavelength != r.wavelength ? l.wavelength > r.wavelength : order(l.field) < order(r.field);
        });
        // σ of the decaying sums: var ← decay² var + 1 an octave.
        bool firstR = true;
        double varC = 0.0, varE = 0.0;
        for (Step& s : t.schedule) {
            if (s.field == Field::Mountains) {
                s.firstR = firstR;
                firstR = false;
            }
            if (s.field == Field::Terraces) varC = t.terraces.decay * t.terraces.decay * varC + 1.0;
            if (s.field == Field::Erosion) varE = e.decay * e.decay * varE + 1.0;
            s.sigma = kNoiseSd * std::sqrt(varC);
            s.sigmaE = kNoiseSd * std::sqrt(varE);
        }
    }
    gBuilt = true;
    return t;
}

const Table& table() {
    static const Table t = build();
    return t;
}

ErosionBand erosionRange(const Table& t, double wavelength) {
    const ErosionBand& far = t.erosionTuning.far;
    const ErosionBand& mid = t.erosionTuning.mid;
    const ErosionBand& near = t.erosionTuning.near;
    const auto mix = [](const ErosionBand& a, const ErosionBand& b, double s) {
        return ErosionBand{a.floor + (b.floor - a.floor) * s, a.max + (b.max - a.max) * s};
    };
    const double l = std::log2(wavelength);
    if (l >= 9.0) return far;
    if (l >= 7.0) return mix(far, mid, (9.0 - l) / 2.0);
    if (l > 3.5) return mix(mid, near, (7.0 - l) / 3.5);
    return near;
}

double lerp(double a, double b, double s) { return a + (b - a) * s; }

}  // namespace

const char* fieldName(Field f) {
    switch (f) {
        case Field::Landmass: return "landmass";
        case Field::Erosion: return "erosion";
        case Field::Ranges: return "ranges";
        case Field::Trigger: return "trigger";
        case Field::Terraces: return "terraces";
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
    t.terraces = kDefaultTerraces;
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

// smoothstep on [0, 1], clamped.
double smooth01(double x) {
    if (x <= 0.0) return 0.0;
    if (x >= 1.0) return 1.0;
    return x * x * (3.0 - 2.0 * x);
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

double erosionMaxAt(double wavelength) { return erosionRange(table(), wavelength).max; }

double withMountains(double base, double q, double mountain, double trigger, double lifted) {
    const Table& t = table();
    const MountainTuning& m = t.mountains;
    if (m.height <= 0.0) return base;
    // The smooth ramp (the talus at the foot).
    const auto ramp = [k = m.talus](double x) { return x >= k ? x : x <= -k ? 0.0 : (x + k) * (x + k) / (4.0 * k); };
    if (!m.belts) {
        // Everywhere (terra_toy.h): [a] the base's coast, [b] M's, mixed
        // by w.
        const double w = smooth01((q + m.coast) / (2.0 * m.coast));
        // The triggers' offset, on the raising only (P = −the larger of
        // βD and γ min(L − level, 0), those on; none with both off).
        const bool ranges = m.triggerHeight > 0.0, continental = m.continentGain > 0.0;
        const double dr = m.triggerHeight * ((1.0 - 2.0 * std::abs(trigger)) - m.triggerLevel);
        // The continental one only buries (below the level), so M on the
        // high ground stands as it is, the rare peak not lifted past it.
        const double dc = m.continentGain * std::min(lifted - m.continentLevel, 0.0);
        const double p = ranges && continental ? -std::max(dr, dc) : ranges ? -dr : continental ? -dc : 0.0;
        // The cuts (the trench, [b]'s min) from M as it stood before it was
        // centred, M + height / 2, so the coasts stay close to as they were
        // (the same M shifted, not a second one; to be redone with the
        // continental trigger).
        const double cutting = mountain + 0.5 * m.height;
        double a = 0.0, b = 0.0;
        if (w < 1.0) {
            // M less P over the land, M's mirror under the sea, each damped
            // to nothing at the shore.
            if (base >= 0.0) a = base + smooth01(base / m.shelf) * ramp(std::max(mountain - p, 0.0) - base);
            else a = base - smooth01(-base / m.shelf) * ramp(base + m.trench * cutting);
        }
        if (w > 0.0) {
            // M less w × depth: above sea level the max, below the min,
            // each faded in from 0.
            // P off the raising only.
            const double mp = cutting - w * m.depth, up = mountain - w * m.depth - p;
            b = up >= 0.0  ? base + smooth01(up / m.fade) * ramp(up - base)
                : mp < 0.0 ? base - smooth01(-mp / m.fade) * ramp(base - mp)
                           : base;
        }
        return a + w * (b - a);
    }
    // The belt.
    const double b = beltAt(std::abs(q), m);
    if (b == 0.0) return base;
    // Over the base, capped.
    return base + b * std::min(ramp(mountain - base), m.cliffCap);
}

bool terracesOn() { return table().terraces.k > 0.0; }

std::span<const Step> schedule() { return table().schedule; }

ShapeGrid::ShapeGrid(std::size_t n) : size(n), f(n, 0.0), r(n, 0.0), c(n, 0.0), e(n, 0.0), w(n, 1.0), prev(n, 0.0), l(n, 0.0) {}

namespace {

constexpr std::size_t kShapeBlock = 64;  // points a terracing pass tests at once

// floor, branch-free and without the library call (SSE2 has no rounding
// instruction), so the loops vectorise: round to nearest by the 2⁵² + 2⁵¹
// trick (exact for |x| < 2⁵¹, which every value here is), then down a
// step where that rounded up.
inline double fastFloor(double x) {
    constexpr double kMagic = 6755399441055744.0;
    const double i = (x + kMagic) - kMagic;
    return i > x ? i - 1.0 : i;
}
inline double clamp01(double x) { return x < 0.0 ? 0.0 : x > 1.0 ? 1.0 : x; }
inline double smoothClamped(double x) {
    const double t = clamp01(x);
    return t * t * (3.0 - 2.0 * t);
}

// Q (terra_toy.h): z to steps of `step` (its reciprocal given), mixed in by
// m (m 0: z exactly, z + 0 × y). The stair stands (1 − riser) / 2 of a
// step above its step's foot, so over a step it averages z (the tread's
// −fr and the riser's smoothstep, mean riser / 2 − 1/2, made up): an
// overlay that neither lowers nor raises the land (owner, 2026-12-05).
inline double quantise(double z, double step, double perStep, double riser, double perRiser, double m) {
    const double steps = z * perStep;
    const double i = fastFloor(steps), fr = steps - i;
    const double up = smoothClamped((fr - (1.0 - riser)) * perRiser);
    return z + m * (step * (i + up + 0.5 * (1.0 - riser)) - z);
}

}  // namespace

void shape(const Step& s, std::span<const double> noise, ShapeGrid& g) {
    const Table& t = table();
    const TerraceTuning& tr = t.terraces;
    const std::size_t n = noise.size();
    FATAL_UNLESS(n == g.size, "an octave for a grid of another size");
    const double amp = s.amplitude;
    double* __restrict c = g.c.data();
    const double* __restrict nv = noise.data();
    switch (s.field) {
        case Field::Terraces: {
            const double decay = tr.decay;
            for (std::size_t k = 0; k < n; ++k) c[k] = decay * c[k] + nv[k];
            return;
        }
        case Field::Erosion: {
            double* __restrict e = g.e.data();
            const double decay = t.erosionTuning.decay;
            for (std::size_t k = 0; k < n; ++k) e[k] = decay * e[k] + nv[k];
            return;
        }
        case Field::Landmass: {
            double* __restrict f = g.f.data();
            const double* __restrict e = g.e.data();
            // Erosion's factor, floor + (max − floor) × smoothstep(E × scale + shift).
            const double floor = s.floor, range = s.max - s.floor;
            const double eScale = s.sigmaE > 0.0 ? 1.0 / (s.sigmaE * t.erosionTuning.spread) : 0.0;
            const double eShift = 0.5 - t.erosionTuning.at / t.erosionTuning.spread;
            const auto factor = [&](std::size_t k) { return floor + range * smoothClamped(e[k] * eScale + eShift); };
            if (!s.terraced || s.sigma <= 0.0) {
                for (std::size_t k = 0; k < n; ++k) f[k] += factor(k) * (amp * nv[k]);
                break;
            }
            // The octave's own contribution quantised, then weathered and added.
            const double step = tr.k * amp, perStep = 1.0 / step, riser = tr.riser, perRiser = 1.0 / riser;
            // smoothstep((C/σ − atF) / spreadF + 1/2) = smoothstep(C × scale + shift)
            const double scale = 1.0 / (s.sigma * tr.spreadF), shift = 0.5 - tr.atF / tr.spreadF;
            // In blocks: where no point of one is terraced (most), the octave as it is.
            double m[kShapeBlock];
            for (std::size_t k0 = 0; k0 < n; k0 += kShapeBlock) {
                const std::size_t k1 = std::min(n, k0 + kShapeBlock);
                bool any = false;
                for (std::size_t k = k0; k < k1; ++k) {
                    m[k - k0] = smoothClamped(c[k] * scale + shift);
                    any = any || m[k - k0] > 0.0;
                }
                if (any)
                    for (std::size_t k = k0; k < k1; ++k) f[k] += factor(k) * quantise(amp * nv[k], step, perStep, riser, perRiser, m[k - k0]);
                else
                    for (std::size_t k = k0; k < k1; ++k) f[k] += factor(k) * (amp * nv[k]);
            }
            break;
        }
        case Field::Mountains: {
            double* __restrict r = g.r.data();
            double* __restrict w = g.w.data();
            double* __restrict prev = g.prev.data();
            const double strength = t.mountains.strength;
            // lerp(1, 1 − |n| above, strength), none on the first octave
            if (!s.firstR)
                for (std::size_t k = 0; k < n; ++k) w[k] *= 1.0 - prev[k] * strength;
            if (!s.terraced || s.sigma <= 0.0) {
                for (std::size_t k = 0; k < n; ++k) {
                    const double a = nv[k] < 0.0 ? -nv[k] : nv[k];
                    r[k] += amp * w[k] * (1.0 - 2.0 * a);
                    prev[k] = a;
                }
                return;
            }
            // The octave's own (weighted) contribution quantised, then added.
            const double step = tr.k * amp, perStep = 1.0 / step, riser = tr.riser, perRiser = 1.0 / riser;
            // tri(kTriangle × C/σ), then smoothstep((tri − atR) / spreadR + 1/2).
            const double toX = kTriangle / s.sigma;
            const double perSpread = 1.0 / tr.spreadR, shift = 0.5 - tr.atR / tr.spreadR;
            double m[kShapeBlock];
            for (std::size_t k0 = 0; k0 < n; k0 += kShapeBlock) {
                const std::size_t k1 = std::min(n, k0 + kShapeBlock);
                bool any = false;
                for (std::size_t k = k0; k < k1; ++k) {
                    const double x = c[k] * toX;
                    const double d = 2.0 * (x - fastFloor(x)) - 1.0;
                    const double tri = 1.0 - (d < 0.0 ? -d : d);
                    m[k - k0] = smoothClamped(tri * perSpread + shift);
                    any = any || m[k - k0] > 0.0;
                }
                for (std::size_t k = k0; k < k1; ++k) {
                    const double a = nv[k] < 0.0 ? -nv[k] : nv[k];
                    const double v = amp * w[k] * (1.0 - 2.0 * a);
                    r[k] += any ? quantise(v, step, perStep, riser, perRiser, m[k - k0]) : v;
                    prev[k] = a;
                }
            }
            return;
        }
        default: return;
    }
    // Landmass's first `lift` octaves go into M too (owner, 2026-12-05):
    // added to it once they are all in.
    if (s.lifts)
        for (std::size_t k = 0; k < n; ++k) {
            g.r[k] += g.f[k];
            g.l[k] = g.f[k];
        }
}

double totalAmplitude(Field f) { return table().total[fieldId(f)]; }

float ridgedWeighting(Field f) { return ridgedField(f) ? static_cast<float>(table().mountains.strength) : 0.0f; }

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
