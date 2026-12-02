// The toy noise (toy_noise.h).

#include "cartographer/toy_noise.h"

#include <cmath>
#include <numbers>

#include <glm/mat3x3.hpp>

namespace cartographer {

namespace {

constexpr double kTau = 2.0 * std::numbers::pi;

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

}  // namespace

ToyOctave prepareToyOctave(const FieldParams& region, std::uint32_t octave, double wavelength, KeyGrid grid) {
    // The octave's seed, as FastNoise2's fractal node would give it: the
    // field seed plus the octave index (worldgen/seed-keys).
    const std::uint64_t seed = splitmix(std::uint64_t{region.seed + octave});
    const double k = kTau / wavelength;
    glm::dmat3 turn = region.rotation * aboutZ(kTau * unit(splitmix(seed ^ 1)));
    glm::dvec3 dirs[3];
    if (grid == KeyGrid::Column) {
        for (int i = 0; i < 3; ++i) {
            const double a = kTau * static_cast<double>(i) / 3.0;
            dirs[i] = turn * glm::dvec3(std::cos(a), std::sin(a), 0.0);
        }
    } else {
        turn = turn * aboutX(kTau * unit(splitmix(seed ^ 2)));
        dirs[0] = turn[0];
        dirs[1] = turn[1];
        dirs[2] = turn[2];
    }
    ToyOctave o;
    o.twoD = grid == KeyGrid::Column;
    for (int i = 0; i < 3; ++i) {
        o.wave[i] = dirs[i] * k;
        o.phase[i] = kTau * unit(splitmix(seed ^ (std::uint64_t{3} + static_cast<std::uint64_t>(i))));
    }
    return o;
}

double evaluate(const ToyOctave& o, const glm::dvec3& p) {
    const glm::dvec3 q = o.twoD ? glm::dvec3(p.x, p.y, 0.0) : p;
    double sum = 0.0;
    for (int i = 0; i < 3; ++i) sum += std::sin(glm::dot(o.wave[i], q) + o.phase[i]);
    return sum / 3.0;
}

double FieldSampler::octave(Tier tier, std::uint32_t octave, double wavelength, const glm::dvec3& p) {
    double v = 0.0;
    forEachBlendTerm(tier, grid_, p, [&](const KeyId& region, double weight) {
        v += weight * evaluate(prepared(region, octave, wavelength), p);
    });
    return v;
}

const ToyOctave& FieldSampler::prepared(const KeyId& region, std::uint32_t octave, double wavelength) {
    if (last_ < cache_.size() && cache_[last_].region == region && cache_[last_].octave == octave) return cache_[last_].prepared;
    for (std::size_t i = 0; i < cache_.size(); ++i)
        if (cache_[i].region == region && cache_[i].octave == octave) {
            last_ = i;
            return cache_[i].prepared;
        }
    const FieldParams params = fieldParams(keys_.lookup(region), field_, grid_);
    cache_.push_back({region, octave, prepareToyOctave(params, octave, wavelength, grid_)});
    last_ = cache_.size() - 1;
    return cache_.back().prepared;
}

}  // namespace cartographer
