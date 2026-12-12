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

// Who owns each corner a box's points read (owner, 2026-12-11: one path
// for every box, no test skipped): on each world axis at most one region
// boundary (a box takes at most 2 regions an axis), the corner's region
// index on that axis 1 if it is at or past it, and a seed per region (index
// rx + 2 ry + 4 rz; every entry filled). The tests are exact integers in
// indices relative to the box's origin (r = i − i0, under kSpan), so every
// box decides a corner alike:
//   2D: x: Q × ri − P × (ri + rj) ≥ t[0], y: Q × rj − P × (ri + rj) ≥ t[1],
//   P/Q ≈ G₂ (a corner's unskewed x is i − G₂ (i + j); the line is off the
//   true boundary by at most 3.3e-4 of a cell at the largest indices, inside
//   regionPad's margin of 1/1024).
//   3D: x: 6 ri − (ri + rj + rk) ≥ t[0] (6x = 5i − j − k, exact), and its
//   turns for y and z.
//   An axis without a boundary has t = kNoBoundary, which no corner reaches.
inline constexpr std::int32_t kOwnP = 413403, kOwnQ = 1956244;
inline constexpr std::int32_t kSpan = 512;
inline constexpr std::int32_t kNoBoundary = 0x7fffffff;
struct Ownership {
    std::int32_t origin[3] = {0, 0, 0};  // i0, j0, k0
    std::int32_t t[3] = {kNoBoundary, kNoBoundary, kNoBoundary};
    std::int32_t seeds[8] = {};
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
