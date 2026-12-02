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

double toyOctave(const FieldParams& region, std::uint32_t octave, double wavelength, KeyGrid grid,
                 const glm::dvec3& p) {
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
    const glm::dvec3 q = grid == KeyGrid::Column ? glm::dvec3(p.x, p.y, 0.0) : p;
    double sum = 0.0;
    for (int i = 0; i < 3; ++i) {
        const double phase = kTau * unit(splitmix(seed ^ (std::uint64_t{3} + static_cast<std::uint64_t>(i))));
        sum += std::sin(k * glm::dot(dirs[i], q) + phase);
    }
    return sum / 3.0;
}

double FieldSampler::octave(Tier tier, std::uint32_t octave, double wavelength, const glm::dvec3& p) {
    const Blend b = blendAt(tier, grid_, p);
    double v = 0.0;
    for (int i = 0; i < b.count; ++i) {
        const Blend::Term& t = b.terms[static_cast<std::size_t>(i)];
        v += t.weight * toyOctave(params(t.region), octave, wavelength, grid_, p);
    }
    return v;
}

const FieldParams& FieldSampler::params(const KeyId& region) {
    for (const Cached& c : cache_)
        if (c.region == region) return c.params;
    cache_.push_back({region, fieldParams(keys_.lookup(region), field_, grid_)});
    return cache_.back().params;
}

}  // namespace cartographer
