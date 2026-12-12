#pragma once
// The interface between the scalar preparation (lattice.cpp) and the kernels
// (lattice_simd.inl, compiled once per SIMD level by FastSIMD). Internal to
// src/noise.

#include <cstddef>
#include <cstdint>

namespace noise::detail {

// Arrays given to a kernel are padded to a multiple of this (the widest
// register set: AVX-512's 16 lanes, two registers).
inline constexpr std::size_t kPad = 32;

// The coarse part of a global lattice index is a multiple of this; a box's
// corners span less than 2 × kCoarse on each axis from its plan's origin.
inline constexpr int kCoarseLog2 = 8;
inline constexpr std::int32_t kCoarse = 1 << kCoarseLog2;

// Who owns each corner a box's points read. One seed, or per corner: on
// each world axis up to two region boundaries, the corner's region index
// on that axis being how many it is at or past, and a seed per region
// (index rx + 3 ry + 9 rz).
//   2D: a boundary's test is c[slot] + (A × fi + B × fj) ≥ 0 for x and
//   c[slot] + (B × fi + A × fj) ≥ 0 for y, with A = 1 − G₂, B = −G₂ (f32),
//   (fi, fj) the corner's fine parts ((i − i0) & 255), slot = coarse i +
//   2 × coarse j ((i − i0) >> 8, 0 or 1), and c the boundary's term for each
//   slot's coarse corner, from f64 (lattice.cpp).
//   3D: exact, d[slot] + (5 fi − fj − fk) ≥ 0 for x (and its turns for y and
//   z), slot = coarse i + 2 coarse j + 4 coarse k, d an integer.
struct Ownership {
    bool single = true;
    std::int32_t seed = 0;            // single: every corner's
    std::int32_t origin[3] = {0, 0, 0};  // i0, j0, k0: multiples of kCoarse
    int boundaries[3] = {0, 0, 0};    // per world axis, 0 to 2
    float c[3][2][4] = {};            // 2D: per axis, boundary and slot
    std::int32_t d[3][2][8] = {};     // 3D: per axis, boundary and slot
    int regions = 1;                  // seeds in use
    std::int32_t seeds[27] = {};
};

// The kernels, one dispatch class per SIMD level. Each takes n points (n a
// multiple of kPad): their offsets from their anchors in lattice cells
// (unskewed), and their anchors' global lattice indices (skewed).
class Kernels {
public:
    virtual ~Kernels() = default;
    virtual void simplex2(const Ownership& own, std::size_t n, const float* x, const float* y, const std::int32_t* ai,
                          const std::int32_t* aj, float* out) const = 0;
    virtual void superSimplex2(const Ownership& own, std::size_t n, const float* x, const float* y, const std::int32_t* ai,
                               const std::int32_t* aj, float* out) const = 0;
    virtual void simplex3(const Ownership& own, std::size_t n, const float* x, const float* y, const float* z,
                          const std::int32_t* ai, const std::int32_t* aj, const std::int32_t* ak, float* out) const = 0;
};

}  // namespace noise::detail
