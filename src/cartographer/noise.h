#pragma once
// The noise (deps/noise; versions.md v0.2.15 steps e2 and f): FastNoise2's
// Simplex and SuperSimplex, unmodified, with exact floating point (owner,
// 2026-12-05: FASTNOISE2_STRICT_FP, so every SIMD level gives the same
// bits), summed by FastNoise2's FBm at lacunarity 2. Keyed by blending
// whole fields (worldgen/seed-keys): a field's octaves in one tier and key
// region are one stock FBm field, seeded with the region's field seed (FBm
// adds one per octave), evaluated in the region's own frame: a point's
// offset from the region's centre, turned by the region's rotation, over
// the band's top wavelength (no offset, owner 2026-12-05: the region's
// seed and rotation make regions independent, and one offset for all of a
// band's octaves can't keep their lattices apart). Each octave's values are in
// [−1, 1] (FastNoise2's documented range for both), so a band's sum is
// within its amplitudes' sum. Evaluated directly at the points asked for,
// in batches, never cached.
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

// The steepest change of one octave per wavelength, for the tests' checks
// of the noise and of blending's continuity: testNoise's measured 8.93, a
// quarter more as margin (nothing at run time depends on it since v0.2.15
// step i).
inline constexpr double kNoiseSlope = 11.2;

// One field's band of octaves in one key region, prepared once.
struct NoiseField {
    glm::dvec3 centre{0.0};  // the region's centre (z 0 for columns)
    glm::dmat3 frame{1.0};   // world offset → noise coordinates: the turn over the top wavelength
    std::int32_t seed = 0;
    NoiseKind kind = NoiseKind::Simplex;
    bool twoD = true;
    float gain = 0.5f;
    // Ridged (v0.2.15 step h, `mountains`): FastNoise2's FractalRidged, each
    // octave 1 − 2|noise| (in [−1, 1], a sharp crest along the noise's zero
    // line, twice its slope), summed like FBm; each octave's amplitude
    // also times lerp(1, 1 − |noise|, weighted) of the octave above's, so
    // detail stays on the crests and thins in the troughs (FastNoise2's
    // weighted strength; 0: none).
    bool ridged = false;
    float weighted = 0.0f;
};
NoiseField prepareField(const FieldParams& region, const KeyId& id, double topWavelength, NoiseKind kind, float gain,
                        bool ridged = false, float weighted = 0.0f);

// The SIMD level FastNoise2 may use: the best this CPU has, or at most the
// one named (tests: every level gives the same bits).
enum class SimdLevel : std::uint8_t { Best, SSE2, SSE41, AVX2, AVX512 };
// Whether this CPU runs a level (Best always).
bool simdLevelAvailable(SimdLevel level);

// The field's first `octaves` octaves (1 to 16), summed by FBm (octave i
// weighted gain^i), at each point (z ignored for 2D), into `out` (as many).
void evaluate(const NoiseField& f, int octaves, std::span<const glm::dvec3> points, std::span<float> out,
              SimdLevel level = SimdLevel::Best);
// One point, by the same path (so its bits are a batch's).
double evaluate(const NoiseField& f, int octaves, const glm::dvec3& p);
// Octave `octave` alone (0 the band's top), unweighted, as FastNoise2's
// fractals take it: positions × 2^octave, seed + octave (v0.2.15 step h:
// the per-octave engine, design/worldgen.md). A grid's points as the grid
// evaluate below; one point by the same path (a grid of one).
std::size_t evaluateOctave(const NoiseField& f, int octave, std::span<const double> xs, std::span<const double> ys,
                           std::span<const double> zs, std::span<const int> zCount, std::span<float> out,
                           SimdLevel level = SimdLevel::Best);
double evaluateOctave(const NoiseField& f, int octave, const glm::dvec3& p);
// The two halves of a 2D grid's evaluateOctave, so a band's coordinates
// are found once for all its octaves: the noise coordinates of the
// product of xs and ys (x fastest; floats, as evaluate takes them), and
// octave `octave` at them (each × 2^octave, exact) into `out`.
void octaveCoordinates(const NoiseField& f, std::span<const double> xs, std::span<const double> ys, std::span<float> tx,
                       std::span<float> ty);
void evaluateOctaveAt(const NoiseField& f, int octave, std::span<const float> tx, std::span<const float> ty, std::span<float> out,
                      SimdLevel level = SimdLevel::Best);
// At every point of the product of per-axis coordinates (x fastest, then
// y, then z; one z for 2D), each point's bits as evaluated alone.
void evaluate(const NoiseField& f, int octaves, std::span<const double> xs, std::span<const double> ys,
              std::span<const double> zs, std::span<float> out, SimdLevel level = SimdLevel::Best);
// The same at only the first zCount[i + xs.size() × j] z coordinates of
// each column (i, j), packed into the front of `out` in the same order;
// returns how many. (The caves at the points below the surface: v0.2.15
// step g.)
std::size_t evaluate(const NoiseField& f, int octaves, std::span<const double> xs, std::span<const double> ys,
                     std::span<const double> zs, std::span<const int> zCount, std::span<float> out,
                     SimdLevel level = SimdLevel::Best);

}  // namespace cartographer
