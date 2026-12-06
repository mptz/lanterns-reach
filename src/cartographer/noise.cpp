// The noise (noise.h).

#include "cartographer/noise.h"

#include <array>
#include <cmath>
#include <numbers>
#include <vector>

#include <FastNoise/FastNoise.h>

#include "cartographer/scratch.h"
#include "fatal.h"

namespace cartographer {

namespace {

std::uint64_t splitmix(std::uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}
double unit(std::uint64_t h) { return static_cast<double>(h >> 11) * 0x1.0p-53; }  // [0, 1)

FastSIMD::FeatureSet featureSet(SimdLevel l) {
    switch (l) {
        case SimdLevel::SSE2: return FastSIMD::FeatureSet::SSE2;
        case SimdLevel::SSE41: return FastSIMD::FeatureSet::SSE41;
        case SimdLevel::AVX2: return FastSIMD::FeatureSet::AVX2;
        case SimdLevel::AVX512: return FastSIMD::FeatureSet::AVX512;
        default: return FastSIMD::FeatureSet::Max;
    }
}

// The FBm nodes in use, made per thread so no node (nor its reference
// count) is shared: one per SIMD level, kind, gain and octave count, over a
// source of feature scale 1 (positions arrive in noise coordinates).
struct FbmKey {
    SimdLevel level;
    NoiseKind kind;
    float gain;
    int octaves;
    bool operator==(const FbmKey&) const = default;
};
const FastNoise::Generator& fbm(const FbmKey& k) {
    struct Entry {
        FbmKey key;
        FastNoise::SmartNode<FastNoise::FractalFBm> node;
    };
    thread_local std::vector<Entry> made;
    for (const Entry& e : made)
        if (e.key == k) return *e.node;
    const FastSIMD::FeatureSet fs = featureSet(k.level);
    FastNoise::SmartNode<FastNoise::Generator> source;
    if (k.kind == NoiseKind::Simplex) {
        auto n = FastNoise::New<FastNoise::Simplex>(fs);
        FATAL_UNLESS(n, "FastNoise2 has no generator for a SIMD level");
        n->SetScale(1.0f);
        source = n;
    } else {
        auto n = FastNoise::New<FastNoise::SuperSimplex>(fs);
        FATAL_UNLESS(n, "FastNoise2 has no generator for a SIMD level");
        n->SetScale(1.0f);
        source = n;
    }
    auto f = FastNoise::New<FastNoise::FractalFBm>(fs);
    FATAL_UNLESS(f, "FastNoise2 has no generator for a SIMD level");
    f->SetSource(source);
    f->SetOctaveCount(k.octaves);
    f->SetLacunarity(2.0f);
    f->SetGain(k.gain);
    made.push_back({k, f});
    return *made.back().node;
}

// Per thread, the batch's coordinates (kept between calls).
struct Scratch {
    ScratchBuffer<float> x, y, z;
};

}  // namespace

NoiseField prepareField(const FieldParams& region, const KeyId& id, double topWavelength, NoiseKind kind, float gain) {
    const std::uint64_t h = splitmix(region.seed);
    const bool twoD = id.grid == KeyGrid::Column;
    NoiseField f;
    const double s = static_cast<double>(spacing(id.tier)), off = static_cast<double>(spec(id.tier).offset);
    f.centre = {off + (static_cast<double>(id.x) + 0.5) * s, off + (static_cast<double>(id.y) + 0.5) * s,
                twoD ? 0.0 : off + (static_cast<double>(id.z) + 0.5) * s};
    f.frame = glm::transpose(region.rotation) / topWavelength;  // world → the region's axes, in top wavelengths
    for (int a = 0; a < 3; ++a) f.offset[a] = twoD && a == 2 ? 0.0 : 16.0 * unit(splitmix(h ^ (1 + static_cast<std::uint64_t>(a))));
    f.seed = static_cast<std::int32_t>(region.seed);
    f.kind = kind;
    f.twoD = twoD;
    f.gain = gain;
    return f;
}

bool simdLevelAvailable(SimdLevel level) {
    if (level == SimdLevel::Best) return true;
    const auto have = static_cast<std::uint32_t>(FastSIMD::DetectCpuMaxFeatureSet());
    const auto want = static_cast<std::uint32_t>(featureSet(level));
    return (have & want) == want;
}

namespace {

// A point's noise coordinates (the one expression every path uses).
glm::vec3 noiseCoordinates(const NoiseField& f, const glm::dvec3& p) {
    glm::dvec3 d = p - f.centre;
    if (f.twoD) d.z = 0.0;
    const glm::dvec3 q = f.frame * d + f.offset;
    return {static_cast<float>(q.x), static_cast<float>(q.y), static_cast<float>(q.z)};
}

void generate(const NoiseField& f, int octaves, std::span<const float> tx, std::span<const float> ty,
              std::span<const float> tz, std::span<float> out, SimdLevel level) {
    const FastNoise::Generator& g = fbm({level, f.kind, f.gain, octaves});
    const int count = static_cast<int>(out.size());
    if (f.twoD) g.GenPositionArray2D(out.data(), count, tx.data(), ty.data(), 0.0f, 0.0f, f.seed);
    else g.GenPositionArray3D(out.data(), count, tx.data(), ty.data(), tz.data(), 0.0f, 0.0f, 0.0f, f.seed);
}

}  // namespace

void evaluate(const NoiseField& f, int octaves, std::span<const glm::dvec3> points, std::span<float> out, SimdLevel level) {
    FATAL_UNLESS(points.size() == out.size(), "noise asked for a different count of values than points");
    FATAL_UNLESS(octaves >= 1 && octaves <= 16, "an FBm of no octaves, or more than 16");
    if (points.empty()) return;
    thread_local Scratch scratch;
    const std::size_t n = points.size();
    const std::span<float> tx = scratch.x.take(n), ty = scratch.y.take(n), tz = scratch.z.take(n);
    for (std::size_t i = 0; i < n; ++i) {
        const glm::vec3 q = noiseCoordinates(f, points[i]);
        tx[i] = q.x;
        ty[i] = q.y;
        tz[i] = q.z;
    }
    generate(f, octaves, tx, ty, tz, out, level);
}

void evaluate(const NoiseField& f, int octaves, std::span<const double> xs, std::span<const double> ys,
              std::span<const double> zs, std::span<float> out, SimdLevel level) {
    const std::size_t n = xs.size() * ys.size() * zs.size();
    FATAL_UNLESS(n == out.size(), "noise asked for a different count of values than points");
    FATAL_UNLESS(octaves >= 1 && octaves <= 16, "an FBm of no octaves, or more than 16");
    if (n == 0) return;
    thread_local Scratch scratch;
    const std::span<float> tx = scratch.x.take(n), ty = scratch.y.take(n), tz = scratch.z.take(n);
    std::size_t i = 0;
    for (const double z : zs)
        for (const double y : ys)
            for (const double x : xs) {
                const glm::vec3 q = noiseCoordinates(f, {x, y, z});
                tx[i] = q.x;
                ty[i] = q.y;
                tz[i++] = q.z;
            }
    generate(f, octaves, tx, ty, tz, out, level);
}

double evaluate(const NoiseField& f, int octaves, const glm::dvec3& p) {
    float v = 0.0f;
    evaluate(f, octaves, std::span<const glm::dvec3>(&p, 1), std::span<float>(&v, 1));
    return static_cast<double>(v);
}

}  // namespace cartographer
