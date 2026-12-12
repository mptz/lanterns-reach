#pragma once
// One worldwide noise field per octave (versions.md v0.2.16 step d, the
// baseline; proposals/global-noise-field.md). Each octave is one lattice over
// the whole world, its corners hashed with the seed of the key region they
// lie in, so the field is continuous everywhere with no blending, and a
// region's seed decides nothing outside the corners it owns.
//
//   - Kernels: our own Simplex 2D, SuperSimplex 2D and Simplex 3D, ported
//     from FastNoise2's (lattice_simd.inl), compiled once per SIMD level with
//     strict floating point, so every level gives the same bits.
//   - Precision (owner, 2026-12-11): f32 holds only a point's offset from an
//     anchor lattice point a few cells away, never a world coordinate; the
//     anchor's integer indices go to the hash. A point's anchor comes from a
//     fixed global grid of anchor blocks, never from the box it is sampled
//     in, so a point has the same bits in every box. 2D: blocks one cell
//     across, axis-aligned, anchored at a lattice point near their corner.
//     3D: blocks 3 cells across, their corners lattice points (the points
//     3 cells apart on every axis are), so a block's anchor and a point's
//     offset are separable by axis and the offsets are exact.
//   - Ownership (owner, 2026-12-11: axis-aligned key regions, no bands): a
//     corner belongs to the region its world position lies in. A box whose
//     points are farther than the kernel's reach from every region boundary
//     takes one seed. Near a boundary each corner is decided by a
//     deterministic function of its global indices alone, so every box
//     decides it the same way: in 3D exactly, in integers (6x = 5i − j − k);
//     in 2D in f32, the global indices split into a coarse part (a multiple
//     of 256, its term found in f64 once per box) and a fine part (the
//     kernel's), to about 2⁻¹⁶ of a cell.
//   - Hash: FastNoise2's prime hash, each corner with its region's seed (the
//     baseline; a per-lattice-point table of keyed hashes is the experiment
//     measured against it).
//
// Values are in [−1, 1], FastNoise2's bounds for each kind.

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string_view>

#include <glm/vec3.hpp>

namespace noise {

enum class Kind : std::uint8_t { Simplex2, SuperSimplex2, Simplex3 };
constexpr bool is3D(Kind k) { return k == Kind::Simplex3; }

// The SIMD level the kernels may use: the best this CPU has, or at most the
// one named (tests: every level gives the same bits).
enum class SimdLevel : std::uint8_t { Best, SSE2, SSE41, AVX2, AVX512 };
bool simdLevelAvailable(SimdLevel level);
// Names as BEACON_NOISE_SIMD takes them: "best", "sse2", "sse41", "avx2",
// "avx512".
const char* simdLevelName(SimdLevel level);
std::optional<SimdLevel> simdLevelNamed(std::string_view name);
// Measurement (v0.2.16 step d, step 4): every call that asks for Best runs
// at this level instead (Best: no override). The app sets it from
// BEACON_NOISE_SIMD, beacon_tests likewise; it must be available.
void forceSimdLevel(SimdLevel level);
SimdLevel forcedSimdLevel();

// One octave: its kind and frequency, lattice cells a unit (a power of two,
// so a sample's position in cells is exact).
struct Octave {
    Kind kind = Kind::Simplex2;
    double frequency = 1.0;
};

// Key regions as the noise sees them: axis-aligned cubes (squares in 2D) of
// `spacing` units from `offset` on every axis, each with its own seed.
struct Regions {
    std::int64_t spacing = 1;
    std::int64_t offset = 0;
    // The region holding a world coordinate, on one axis.
    std::int64_t at(double c) const;
};
// A region's seed, by its index on each axis (z 0 in 2D). Called once per
// region a box needs, before its points are evaluated.
using SeedOf = std::function<std::int32_t(std::int64_t rx, std::int64_t ry, std::int64_t rz)>;

// How far from a point, in lattice cells (unskewed), a corner contributes:
// the kernel's falloff radius. A box's keys are the regions within it.
double reach(Kind k);
// How far past a box's points, in units, the regions it takes seeds from
// reach at an octave: the kernel's reach with a margin (lattice.cpp). The
// keys a box needs are the regions within this of its points.
double regionPad(Kind k, double frequency);

// The octave at every point of the product of per-axis coordinates (x
// fastest, then y, then z; one z for 2D, which is ignored); with zCount, only
// each column's first zCount[i + xs.size() × j] z coordinates, packed into
// the front of `out` in the same order. Returns how many values it wrote.
std::size_t evaluate(const Octave& octave, const Regions& regions, const SeedOf& seedOf, std::span<const double> xs,
                     std::span<const double> ys, std::span<const double> zs, std::span<const int> zCount, std::span<float> out,
                     SimdLevel level = SimdLevel::Best);
// One point, by the same path (a grid of one, so its bits are a grid's).
double evaluate(const Octave& octave, const Regions& regions, const SeedOf& seedOf, const glm::dvec3& p,
                SimdLevel level = SimdLevel::Best);

// Tests: every box takes the per-corner path, near a boundary or not (it
// must give the one-seed path's bits wherever both apply).
void forcePerCornerOwnership(bool on);

}  // namespace noise
