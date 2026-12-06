// The noise (noise.h).

#include "cartographer/noise.h"

#include <array>
#include <cmath>
#include <numbers>
#include <vector>

#include <FastNoise/FastNoise.h>

#include "fatal.h"

namespace cartographer {

namespace {

constexpr double kTau = 2.0 * std::numbers::pi;
constexpr int kLevels = 5;  // SimdLevel's values

std::uint64_t splitmix(std::uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}
double unit(std::uint64_t h) { return static_cast<double>(h >> 11) * 0x1.0p-53; }  // [0, 1)

glm::dmat3 aboutZ(double a) {
    const double c = std::cos(a), s = std::sin(a);
    return {glm::dvec3(c, s, 0.0), glm::dvec3(-s, c, 0.0), glm::dvec3(0.0, 0.0, 1.0)};
}
glm::dmat3 aboutX(double a) {
    const double c = std::cos(a), s = std::sin(a);
    return {glm::dvec3(1.0, 0.0, 0.0), glm::dvec3(0.0, c, s), glm::dvec3(0.0, -s, c)};
}

FastSIMD::FeatureSet featureSet(SimdLevel l) {
    switch (l) {
        case SimdLevel::SSE2: return FastSIMD::FeatureSet::SSE2;
        case SimdLevel::SSE41: return FastSIMD::FeatureSet::SSE41;
        case SimdLevel::AVX2: return FastSIMD::FeatureSet::AVX2;
        case SimdLevel::AVX512: return FastSIMD::FeatureSet::AVX512;
        default: return FastSIMD::FeatureSet::Max;
    }
}

// The two generators at each SIMD level, made once (their generation calls
// are const, so threads share them). Feature scale 1: positions arrive in
// noise coordinates.
struct Generators {
    FastNoise::SmartNode<FastNoise::Simplex> simplex;
    FastNoise::SmartNode<FastNoise::SuperSimplex> superSimplex;
    const FastNoise::Generator& of(NoiseKind k) const {
        return k == NoiseKind::Simplex ? static_cast<const FastNoise::Generator&>(*simplex)
                                       : static_cast<const FastNoise::Generator&>(*superSimplex);
    }
};
const Generators& generators(SimdLevel l) {
    static const std::array<Generators, kLevels> all = [] {
        std::array<Generators, kLevels> g;
        for (int i = 0; i < kLevels; ++i) {
            const FastSIMD::FeatureSet fs = featureSet(static_cast<SimdLevel>(i));
            g[static_cast<std::size_t>(i)].simplex = FastNoise::New<FastNoise::Simplex>(fs);
            g[static_cast<std::size_t>(i)].superSimplex = FastNoise::New<FastNoise::SuperSimplex>(fs);
            FATAL_UNLESS(g[static_cast<std::size_t>(i)].simplex && g[static_cast<std::size_t>(i)].superSimplex,
                         "FastNoise2 has no generator for a SIMD level");
            g[static_cast<std::size_t>(i)].simplex->SetScale(1.0f);
            g[static_cast<std::size_t>(i)].superSimplex->SetScale(1.0f);
        }
        return g;
    }();
    return all[static_cast<std::size_t>(l)];
}

// Per thread, the batch's coordinates (kept between calls).
struct Scratch {
    std::vector<float> x, y, z;
};

}  // namespace

NoiseOctave prepareOctave(const FieldParams& region, const KeyId& id, std::uint32_t octave, double wavelength, NoiseKind kind) {
    // The octave's seed, as FastNoise2's fractal node would give it: the
    // field seed plus the octave index (worldgen/seed-keys).
    const std::uint32_t seed = region.seed + octave;
    const std::uint64_t h = splitmix(seed);
    const bool twoD = id.grid == KeyGrid::Column;
    // Simplex octaves each get their own turn so their lattice directions
    // don't stack up. SuperSimplex (OpenSimplex2S) is close enough to
    // isotropic that it doesn't need one (owner, 2026-12-05); its octaves keep
    // the region's rotation and their own offset.
    glm::dmat3 turn = region.rotation;
    if (kind == NoiseKind::Simplex) {
        turn = turn * aboutZ(kTau * unit(splitmix(h ^ 1)));
        if (!twoD) turn = turn * aboutX(kTau * unit(splitmix(h ^ 2)));
    }
    NoiseOctave o;
    const double s = static_cast<double>(spacing(id.tier)), off = static_cast<double>(spec(id.tier).offset);
    o.centre = {off + (static_cast<double>(id.x) + 0.5) * s, off + (static_cast<double>(id.y) + 0.5) * s,
                twoD ? 0.0 : off + (static_cast<double>(id.z) + 0.5) * s};
    o.frame = glm::transpose(turn) / wavelength;  // world → the octave's own axes, in wavelengths
    for (int a = 0; a < 3; ++a) o.offset[a] = twoD && a == 2 ? 0.0 : 16.0 * unit(splitmix(h ^ (3 + static_cast<std::uint64_t>(a))));
    o.seed = static_cast<std::int32_t>(seed);
    o.kind = kind;
    o.twoD = twoD;
    return o;
}

bool simdLevelAvailable(SimdLevel level) {
    if (level == SimdLevel::Best) return true;
    const auto have = static_cast<std::uint32_t>(FastSIMD::DetectCpuMaxFeatureSet());
    const auto want = static_cast<std::uint32_t>(featureSet(level));
    return (have & want) == want;
}

void evaluate(const NoiseOctave& o, std::span<const glm::dvec3> points, std::span<float> out, SimdLevel level) {
    FATAL_UNLESS(points.size() == out.size(), "noise asked for a different count of values than points");
    if (points.empty()) return;
    thread_local Scratch t;
    const std::size_t n = points.size();
    t.x.resize(n);
    t.y.resize(n);
    t.z.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        glm::dvec3 d = points[i] - o.centre;
        if (o.twoD) d.z = 0.0;
        const glm::dvec3 q = o.frame * d + o.offset;
        t.x[i] = static_cast<float>(q.x);
        t.y[i] = static_cast<float>(q.y);
        t.z[i] = static_cast<float>(q.z);
    }
    const FastNoise::Generator& g = generators(level).of(o.kind);
    const int count = static_cast<int>(n);
    if (o.twoD) g.GenPositionArray2D(out.data(), count, t.x.data(), t.y.data(), 0.0f, 0.0f, o.seed);
    else g.GenPositionArray3D(out.data(), count, t.x.data(), t.y.data(), t.z.data(), 0.0f, 0.0f, 0.0f, o.seed);
}

double evaluate(const NoiseOctave& o, const glm::dvec3& p) {
    float v = 0.0f;
    evaluate(o, std::span<const glm::dvec3>(&p, 1), std::span<float>(&v, 1));
    return static_cast<double>(v);
}

}  // namespace cartographer
