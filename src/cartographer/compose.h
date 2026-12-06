#pragma once
// Sampling (versions.md v0.2.15 step f), internal to the Cartographer: a
// field's grid over a region at a spacing, every sample the field's octaves
// of wavelength at least 4 times the spacing (terra::finestSampled), summed
// at the sample's position, coarsest band first, each band's blend over key
// regions in order, in double; samples are stored as float. No parent data,
// no interpolation: every sample is a pure function of its world position
// and the spacing, so a node made alone, the same node cut from its sibling
// set's shared grid, and a probe at one of its samples hold the same bits.
// The library is built with floating-point contraction off, so no fused
// multiply-add changes a sum.

#include <array>
#include <cstdint>

#include "cartographer/grid.h"
#include "cartographer/key_cache.h"
#include "cartographer/terra_toy.h"

namespace cartographer {

// A cuboid of world space, [min, min + size) per axis (z unused in 2D).
struct Region {
    std::array<std::int64_t, 3> min{};
    std::array<std::int64_t, 3> size{};
};
// The geometry of a grid over a region at a spacing: the region's samples,
// its far edge and the apron.
Grid emptyGrid(const Region& r, std::int64_t spacing, bool threeD);

// The field's grid over `region` at `spacing` (3D for a 3D field).
Grid sampleField(terra::Field field, const Region& region, std::int64_t spacing, const KeyView& keys);

}  // namespace cartographer
