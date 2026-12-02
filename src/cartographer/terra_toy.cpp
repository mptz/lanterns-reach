// Terra's toy generator (terra_toy.h).

#include "cartographer/terra_toy.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "fatal.h"

namespace cartographer::terra {

namespace {

// Octave wavelengths halve (owner, 2026-11-29): one octave per field per
// level, evenly, which suits the pyramid best. Real noise keeps lacunarity
// near but not exactly 2 against lattice artifacts (worldgen/noise-fields),
// so its bins will sometimes hold two octaves or none; the toy's sinusoids
// have no lattice, and the binning stays general (tested on made-up octaves).
constexpr double kLacunarity = 2.0;

struct FieldShape {
    double longest;      // the coarsest octave's wavelength
    double shortest;     // octaves stop above this
    double persistence;  // amplitude ratio per octave (unused when amplitudeIsHeight)
    bool amplitudeIsHeight;  // amplitude = λ/8 units (`surface`-like, world/octave-pyramid)
};

// Placeholders, all. The coarse fields are normalised so their amplitudes
// sum to 1 (values within ±1).
constexpr FieldShape kShapes[kFieldCount] = {
    {65536.0, 2048.0, 0.5, false},   // landmass: continents to about 2 km
    {32768.0, 1024.0, 0.5, false},   // uplift: mountain ranges
    {16384.0, 512.0, 0.5, false},    // erosion
    {512.0, 1.5, 0.0, true},         // detail: `surface`'s own octaves, down to 2 units (chunks)
    {131072.0, 8192.0, 0.5, false},  // weirdness: regional, slow
    {256.0, 3.0, 0.6, false},        // caves: the 3D density noise, 256 down to 4 units
};

struct Table {
    std::array<std::vector<Octave>, kFieldCount> octaves;
    std::array<double, kFieldCount> total{};
};

Table build() {
    Table t;
    for (int f = 0; f < kFieldCount; ++f) {
        const FieldShape& s = kShapes[f];
        std::vector<Octave>& out = t.octaves[static_cast<std::size_t>(f)];
        double weight = 1.0;
        std::uint32_t index = 0;
        for (double lambda = s.longest; lambda > s.shortest; lambda /= kLacunarity, ++index) {
            const int bin = binLog2For(lambda);
            out.push_back({index, lambda, s.amplitudeIsHeight ? lambda / 8.0 : weight, bin, tierFor(bin)});
            weight *= s.persistence;
        }
        double sum = 0.0;
        for (const Octave& o : out) sum += o.amplitude;
        if (!s.amplitudeIsHeight) {
            for (Octave& o : out) o.amplitude /= sum;
            sum = 1.0;
        }
        t.total[static_cast<std::size_t>(f)] = sum;
    }
    return t;
}

const Table& table() {
    static const Table t = build();
    return t;
}

double lerp(double a, double b, double s) { return a + (b - a) * s; }
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }

// A piecewise-linear function through (x, y) points, flat beyond the ends.
struct Point {
    double x, y;
};
double piecewise(std::span<const Point> pts, double x) {
    if (x <= pts.front().x) return pts.front().y;
    for (std::size_t i = 1; i < pts.size(); ++i)
        if (x <= pts[i].x) return lerp(pts[i - 1].y, pts[i].y, (x - pts[i - 1].x) / (pts[i].x - pts[i - 1].x));
    return pts.back().y;
}

// The coast profile: `landmass` to height (units). Steepest segment:
// 520 units over 0.75, about 693 per unit of landmass.
constexpr Point kCoast[] = {{-1.0, -600.0}, {-0.25, -80.0}, {0.0, -4.0}, {0.05, 4.0}, {0.3, 40.0}, {1.0, 120.0}};
constexpr double kMountainHeight = 1600.0;  // the tallest ridge above the base (units)
constexpr double kRidgeStart = 0.55;        // ridged uplift (1 − |uplift|) above this makes mountains
constexpr double kLandStart = 0.02, kLandFull = 0.32;  // mountains fade in from the coast
constexpr double kErosionDamping = 0.7;     // full erosion takes this share off a mountain

// Weird regions: `weirdness` above about 0.35, fully weird by 0.6, rising
// weakly with height (placeholders).
constexpr double kWeirdStart = 0.35, kWeirdFull = 0.6;
constexpr double kWeirdPerUnitHeight = 0.3 / 65536.0;

constexpr BiasProfile kNormal{4.0, -1.5, 1.5, 8.0, 40.0, 0.25};
constexpr BiasProfile kWeird{48.0, -1.5, 0.6, 6.0, 30.0, 0.1};

}  // namespace

const char* fieldName(Field f) {
    switch (f) {
        case Field::Landmass: return "landmass";
        case Field::Uplift: return "uplift";
        case Field::Erosion: return "erosion";
        case Field::Detail: return "detail";
        case Field::Weirdness: return "weirdness";
        case Field::Caves: return "caves";
    }
    return "?";
}

int binLog2For(double wavelength) {
    FATAL_UNLESS(wavelength >= 2.0, "an octave finer than full detail samples (2 units)");
    const int b = static_cast<int>(std::floor(std::log2(32.0 * wavelength)));
    return b >= kRootFoldLog2 ? kRootLog2 : b;
}

Tier tierFor(int binLog2) {
    if (binLog2 <= spec(Tier::Near).topLog2) return Tier::Near;
    if (binLog2 <= spec(Tier::Mid).topLog2) return Tier::Mid;
    return Tier::Far;
}

std::span<const Octave> octaves(Field f) { return table().octaves[static_cast<std::size_t>(f)]; }

double remainingAmplitude(Field f, int log2Size) {
    double sum = 0.0;
    for (const Octave& o : octaves(f))
        if (o.binLog2 < log2Size) sum += o.amplitude;
    return sum;
}

double totalAmplitude(Field f) { return table().total[static_cast<std::size_t>(f)]; }

double surfaceBase(double landmass, double uplift, double erosion) {
    const double coast = piecewise(kCoast, landmass);
    const double ridge = 1.0 - std::min(std::abs(uplift), 1.0);
    const double m = clamp01((ridge - kRidgeStart) / (1.0 - kRidgeStart));
    const double land = clamp01((landmass - kLandStart) / (kLandFull - kLandStart));
    const double damp = 1.0 - kErosionDamping * clamp01((erosion + 1.0) / 2.0);
    return coast + kMountainHeight * m * land * damp;
}

double weirdShare(double weirdness, double z) {
    return clamp01((weirdness + kWeirdPerUnitHeight * z - kWeirdStart) / (kWeirdFull - kWeirdStart));
}

BiasProfile biasProfile(double s) {
    return {lerp(kNormal.ramp, kWeird.ramp, s),           lerp(kNormal.cap, kWeird.cap, s),
            lerp(kNormal.crust, kWeird.crust, s),         lerp(kNormal.crustDepth, kWeird.crustDepth, s),
            lerp(kNormal.fallDepth, kWeird.fallDepth, s), lerp(kNormal.deepFloor, kWeird.deepFloor, s)};
}

double bias(double d, const BiasProfile& p) {
    if (d < -p.ramp) return p.cap;
    if (d < 0.0) return p.cap * (-d / p.ramp);
    if (d < 1.0) return p.crust * d;
    if (d < p.crustDepth) return p.crust;
    if (d < p.fallDepth) return lerp(p.crust, p.deepFloor, (d - p.crustDepth) / (p.fallDepth - p.crustDepth));
    return p.deepFloor;
}

WorldgenMaterial material(double z, bool solid, double top) {
    if (!solid) return z < kSeaLevel && z >= top ? kWater : kWorldgenAir;
    const double depth = top - z;  // below the column's top face
    if (top > kSeaLevel) return depth < 1.0 ? kGrass : depth < kSoilDepth ? kDirt : kStone;
    return depth < kSoilDepth ? kGravel : kStone;
}

const WorldgenPalette& palette() {
    static constexpr WorldgenPaletteEntry kEntries[] = {
        {kGrass, "grass", "01M8F3N34M3986D3R50903C7NN"},
        {kDirt, "dirt", "01M8F3N34KP3V5GR6YZN05KRG3"},
        {kStone, "stone", "01M8F3N34NT0J4AT96PQW8A0GH"},
        {kGravel, "gravel", "01M8F3N34M3986D3R50903C7NP"},
        {kWater, "water", "01M8F3N34M3986D3R50903C7NG"},  // glass_blue, the stand-in for water
    };
    static constexpr WorldgenPalette kPalette{kEntries};
    return kPalette;
}

}  // namespace cartographer::terra
