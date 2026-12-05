#pragma once
// Composition (world/octave-pyramid's recursion; versions.md v0.2.11 step
// d), internal to the Cartographer. Per field, a level's composed field is
//     P_k = I_k(P_{k−1}) + Σ_{j ∈ B_k} A_j S_j(G_k)
// on its grid G_k: the parent's composed field interpolated onto the grid
// first, then the level's octaves in order of index, each evaluated at the
// grid's points. I_k is the 4-point Dubuc–Deslauriers subdivision (a sample
// on the parent's lattice is copied; one halfway between takes −1/16, 9/16,
// 9/16, −1/16 of its four neighbours), applied along x, then y, then z, each
// sum in index order from zero, in double; samples are stored as float.
//
// Every sample is therefore a pure function of its world position and its
// parent's samples, so a node composed from its parent, the same node cut
// from its sibling set's shared grid, and a chain composed from the root in
// one request hold the same bits (acceptance 3). The library is built with
// floating-point contraction off, so no fused multiply-add changes a sum.

#include <array>
#include <cstdint>
#include <optional>

#include "cartographer/grid.h"
#include "cartographer/key_cache.h"
#include "cartographer/seed_keys.h"

namespace cartographer {

// A cuboid of world space, [min, min + size) per axis (z unused in 2D).
struct Region {
    std::array<std::int64_t, 3> min{};
    std::array<std::int64_t, 3> size{};
};
// The region aligned outwards to a multiple of 2^log2 on each used axis.
Region alignedOut(const Region& r, int log2, bool threeD);
// The geometry of a grid over a region at a spacing: the region's samples,
// its far edge and the apron.
Grid emptyGrid(const Region& r, std::int64_t spacing, bool threeD);

// One level of one field's composition: the grid over `region` at
// `spacing`, the parent's field interpolated onto it (none at the top of a
// chain), then the field's octaves binned at `binLog2`, in order.
Grid composeLevel(std::uint32_t field, int binLog2, const Region& region, std::int64_t spacing, bool threeD,
                  const Grid* parent, const KeyView& keys);

// The interpolation alone (tests and tools): the parent's samples at the
// grid's points, in double, before the level's octaves.
std::vector<double> interpolate(const Grid& parent, const Grid& geometry);

}  // namespace cartographer
