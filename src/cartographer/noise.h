#pragma once
// The noise (deps/noise; versions.md v0.2.15 step e2): FastNoise2's Simplex
// and SuperSimplex, unmodified, with exact floating point (owner,
// 2026-12-05: FASTNOISE2_STRICT_FP, so every SIMD level gives the same
// bits). Keyed by blending whole fields (worldgen/seed-keys): an octave in
// a key region is one stock FastNoise2 field, seeded with the region's
// field seed plus the octave's index (as FastNoise2's fractal node seeds
// its octaves), evaluated in the region's own frame: a point's offset from
// the region's centre, turned by the region's rotation and a rotation per
// octave, over the wavelength, plus an offset per octave (so no two
// octaves' lattices align, worldgen/noise-fields). Values are in [−1, 1]
// (FastNoise2's documented range for both). Evaluated directly at the
// points asked for, in batches, never cached.
//
// FastNoise2's headers stay in noise.cpp.

#include <cstdint>
#include <span>

#include <glm/mat3x3.hpp>
#include <glm/vec3.hpp>

#include "cartographer/seed_keys.h"

namespace cartographer {

// SuperSimplex for coarse, large-scale fields, Simplex for finer ones
// (owner, 2026-12-05; the generator picks per field).
enum class NoiseKind : std::uint8_t { Simplex, SuperSimplex };

// One octave in one key region, prepared once.
struct NoiseOctave {
    glm::dvec3 centre{0.0};  // the region's centre (z 0 for columns)
    glm::dmat3 frame{1.0};   // world offset → noise coordinates: the turn over the wavelength
    glm::dvec3 offset{0.0};  // in noise coordinates
    std::int32_t seed = 0;
    NoiseKind kind = NoiseKind::Simplex;
    bool twoD = true;
};
NoiseOctave prepareOctave(const FieldParams& region, const KeyId& id, std::uint32_t octave, double wavelength, NoiseKind kind);

// The SIMD level FastNoise2 may use: the best this CPU has, or at most the
// one named (tests: every level gives the same bits).
enum class SimdLevel : std::uint8_t { Best, SSE2, SSE41, AVX2, AVX512 };
// Whether this CPU runs a level (Best always).
bool simdLevelAvailable(SimdLevel level);

// The octave at each point (z ignored for 2D), into `out` (as many).
void evaluate(const NoiseOctave& o, std::span<const glm::dvec3> points, std::span<float> out,
              SimdLevel level = SimdLevel::Best);
// One point, by the same path (so its bits are a batch's).
double evaluate(const NoiseOctave& o, const glm::dvec3& p);

}  // namespace cartographer
