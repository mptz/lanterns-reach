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
    bool ridged = false;
    float weighted = 0.0f;
    bool operator==(const FbmKey&) const = default;
};
const FastNoise::Generator& fbm(const FbmKey& k) {
    struct Entry {
        FbmKey key;
        FastNoise::SmartNode<FastNoise::Generator> node;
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
    if (k.ridged) {
        auto f = FastNoise::New<FastNoise::FractalRidged>(fs);
        FATAL_UNLESS(f, "FastNoise2 has no generator for a SIMD level");
        f->SetSource(source);
        f->SetOctaveCount(k.octaves);
        f->SetLacunarity(2.0f);
        f->SetGain(k.gain);
        f->SetWeightedStrength(k.weighted);
        made.push_back({k, f});
        return *made.back().node;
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

NoiseField prepareField(const FieldParams& region, const KeyId& id, double topWavelength, NoiseKind kind, float gain, bool ridged, float weighted) {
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
    f.ridged = ridged;
    f.weighted = ridged ? weighted : 0.0f;
    return f;
}

bool simdLevelAvailable(SimdLevel level) {
    if (level == SimdLevel::Best) return true;
    const auto have = static_cast<std::uint32_t>(FastSIMD::DetectCpuMaxFeatureSet());
    const auto want = static_cast<std::uint32_t>(featureSet(level));
    return (have & want) == want;
}

namespace {

// A point's noise coordinates, frame × (p − centre) + offset, as one
// column of the frame per axis: ((x's + y's) + z's) + offset, glm's own
// order for frame × d, so a grid can take each axis's column once a
// coordinate and give every point the same bits as a lone point.
glm::dvec3 axisTerm(const NoiseField& f, int axis, double p) {
    const double d = f.twoD && axis == 2 ? 0.0 : p - f.centre[axis];
    return f.frame[axis] * d;
}
glm::dvec3 combine(const NoiseField& f, const glm::dvec3& x, const glm::dvec3& y, const glm::dvec3& z) {
    return x + y + z + f.offset;
}
glm::vec3 noiseCoordinates(const NoiseField& f, const glm::dvec3& p) {
    const glm::dvec3 q = combine(f, axisTerm(f, 0, p.x), axisTerm(f, 1, p.y), axisTerm(f, 2, p.z));
    return {static_cast<float>(q.x), static_cast<float>(q.y), static_cast<float>(q.z)};
}

// The bare source for one octave, per thread, SIMD level, kind and octave:
// feature scale 2^−octave, so it takes positions × 2^octave itself, inside
// its SIMD loop (exact: a power of 2), as a fractal's octave does.
const FastNoise::Generator& source(SimdLevel level, NoiseKind kind, int octave) {
    struct Entry {
        SimdLevel level;
        NoiseKind kind;
        int octave;
        FastNoise::SmartNode<FastNoise::Generator> node;
    };
    thread_local std::vector<Entry> made;
    for (const Entry& e : made)
        if (e.level == level && e.kind == kind && e.octave == octave) return *e.node;
    const float scale = std::ldexp(1.0f, -octave);
    const FastSIMD::FeatureSet fs = featureSet(level);
    FastNoise::SmartNode<FastNoise::Generator> n;
    if (kind == NoiseKind::Simplex) {
        auto s = FastNoise::New<FastNoise::Simplex>(fs);
        FATAL_UNLESS(s, "FastNoise2 has no generator for a SIMD level");
        s->SetScale(scale);
        n = s;
    } else {
        auto s = FastNoise::New<FastNoise::SuperSimplex>(fs);
        FATAL_UNLESS(s, "FastNoise2 has no generator for a SIMD level");
        s->SetScale(scale);
        n = s;
    }
    made.push_back({level, kind, octave, n});
    return *made.back().node;
}

// The FBm of `octaves` octaves, or with `single` ≥ 0 that octave alone, as
// FastNoise2's fractals take it: positions × 2^single (exact in float),
// seed + single.
void generate(const NoiseField& f, int octaves, std::span<float> tx, std::span<float> ty, std::span<float> tz,
              std::span<float> out, SimdLevel level, int single = -1) {
    const int count = static_cast<int>(out.size());
    if (single >= 0) {
        const FastNoise::Generator& g = source(level, f.kind, single);
        if (f.twoD) g.GenPositionArray2D(out.data(), count, tx.data(), ty.data(), 0.0f, 0.0f, f.seed + single);
        else g.GenPositionArray3D(out.data(), count, tx.data(), ty.data(), tz.data(), 0.0f, 0.0f, 0.0f, f.seed + single);
        return;
    }
    const FastNoise::Generator& g = fbm({level, f.kind, f.gain, octaves, f.ridged, f.weighted});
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
    const std::span<float> tx = scratch.x.take(n), ty = scratch.y.take(n), tz = f.twoD ? std::span<float>() : scratch.z.take(n);
    for (std::size_t i = 0; i < n; ++i) {
        const glm::vec3 q = noiseCoordinates(f, points[i]);
        tx[i] = q.x;
        ty[i] = q.y;
        if (!f.twoD) tz[i] = q.z;
    }
    generate(f, octaves, tx, ty, tz, out, level);
}

namespace {

std::size_t evaluateGrid(const NoiseField& f, int octaves, std::span<const double> xs, std::span<const double> ys,
                         std::span<const double> zs, std::span<const int> zCount, std::span<float> out, SimdLevel level, int single) {
    const std::size_t n = xs.size() * ys.size() * zs.size();
    FATAL_UNLESS(zCount.empty() || zCount.size() == xs.size() * ys.size(), "a z count per column of another grid");
    FATAL_UNLESS(single >= 0 || (octaves >= 1 && octaves <= 16), "an FBm of no octaves, or more than 16");
    if (n == 0) return 0;
    thread_local Scratch scratch;
    thread_local std::vector<glm::dvec3> columns;  // each axis's frame column × its coordinates
    const std::span<float> tx = scratch.x.take(n), ty = scratch.y.take(n), tz = f.twoD ? std::span<float>() : scratch.z.take(n);
    columns.clear();
    for (const double x : xs) columns.push_back(axisTerm(f, 0, x));
    for (const double y : ys) columns.push_back(axisTerm(f, 1, y));
    for (const double z : zs) columns.push_back(axisTerm(f, 2, z));
    const glm::dvec3* cx = columns.data();
    const glm::dvec3* cy = cx + xs.size();
    const glm::dvec3* cz = cy + ys.size();
    std::size_t m = 0;
    for (std::size_t k = 0; k < zs.size(); ++k)
        for (std::size_t j = 0; j < ys.size(); ++j)
            for (std::size_t h = 0; h < xs.size(); ++h) {
                if (!zCount.empty() && static_cast<int>(k) >= zCount[h + xs.size() * j]) continue;
                const glm::dvec3 q = combine(f, cx[h], cy[j], cz[k]);
                tx[m] = static_cast<float>(q.x);
                ty[m] = static_cast<float>(q.y);
                if (!f.twoD) tz[m] = static_cast<float>(q.z);
                ++m;
            }
    FATAL_UNLESS(out.size() >= m, "noise asked for fewer values than points");
    if (m > 0) generate(f, octaves, tx.first(m), ty.first(m), f.twoD ? tz : tz.first(m), out.first(m), level, single);
    return m;
}

}  // namespace

std::size_t evaluate(const NoiseField& f, int octaves, std::span<const double> xs, std::span<const double> ys,
                     std::span<const double> zs, std::span<const int> zCount, std::span<float> out, SimdLevel level) {
    return evaluateGrid(f, octaves, xs, ys, zs, zCount, out, level, -1);
}

std::size_t evaluateOctave(const NoiseField& f, int octave, std::span<const double> xs, std::span<const double> ys,
                           std::span<const double> zs, std::span<const int> zCount, std::span<float> out, SimdLevel level) {
    FATAL_UNLESS(octave >= 0 && octave < 24, "an octave out of range");
    return evaluateGrid(f, 0, xs, ys, zs, zCount, out, level, octave);
}

void evaluate(const NoiseField& f, int octaves, std::span<const double> xs, std::span<const double> ys,
              std::span<const double> zs, std::span<float> out, SimdLevel level) {
    FATAL_UNLESS(xs.size() * ys.size() * zs.size() == out.size(), "noise asked for a different count of values than points");
    (void)evaluate(f, octaves, xs, ys, zs, {}, out, level);
}

double evaluate(const NoiseField& f, int octaves, const glm::dvec3& p) {
    float v = 0.0f;
    evaluate(f, octaves, std::span<const glm::dvec3>(&p, 1), std::span<float>(&v, 1));
    return static_cast<double>(v);
}

void octaveCoordinates(const NoiseField& f, std::span<const double> xs, std::span<const double> ys, std::span<float> tx,
                       std::span<float> ty) {
    FATAL_UNLESS(f.twoD && tx.size() == xs.size() * ys.size() && ty.size() == tx.size(), "octave coordinates for a 3D field, or the wrong count");
    // As evaluateGrid: each axis's frame column once a coordinate, then
    // ((x's + y's) + z's) + offset per point, z's the 2D zero.
    thread_local std::vector<glm::dvec3> columns;
    columns.clear();
    for (const double x : xs) columns.push_back(axisTerm(f, 0, x));
    for (const double y : ys) columns.push_back(axisTerm(f, 1, y));
    const glm::dvec3 cz = axisTerm(f, 2, 0.0);
    std::size_t m = 0;
    for (std::size_t j = 0; j < ys.size(); ++j)
        for (std::size_t h = 0; h < xs.size(); ++h, ++m) {
            const glm::dvec3 q = combine(f, columns[h], columns[xs.size() + j], cz);
            tx[m] = static_cast<float>(q.x);
            ty[m] = static_cast<float>(q.y);
        }
}

void evaluateOctaveAt(const NoiseField& f, int octave, std::span<const float> tx, std::span<const float> ty, std::span<float> out,
                      SimdLevel level) {
    FATAL_UNLESS(f.twoD && tx.size() == out.size() && ty.size() == out.size(), "an octave's points and values of different counts");
    FATAL_UNLESS(octave >= 0 && octave < 24, "an octave out of range");
    if (out.empty()) return;
    source(level, f.kind, octave).GenPositionArray2D(out.data(), static_cast<int>(out.size()), tx.data(), ty.data(), 0.0f, 0.0f,
                                                      f.seed + octave);
}

double evaluateOctave(const NoiseField& f, int octave, const glm::dvec3& p) {
    // As a grid of one point (its coordinates' bits are a grid's).
    float v = 0.0f;
    const double x = p.x, y = p.y, z = f.twoD ? 0.0 : p.z;
    (void)evaluateOctave(f, octave, std::span<const double>(&x, 1), std::span<const double>(&y, 1), std::span<const double>(&z, 1), {},
                         std::span<float>(&v, 1));
    return static_cast<double>(v);
}

}  // namespace cartographer
