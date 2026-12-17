#pragma once
// A made 3D node's occupancy (octree step 6d; owner, 2026-12-12): one bit per
// 2×2×2 block of its Brick's cells (32³ bits, 4 KB), set where any cell of
// the block is solid (not air, not water), so a ray tested against it errs
// toward blocking: thin walls the point-sampled coarse mesh may lose still
// count. Derived data the tree keeps beside its meshes, for the sweep's
// line-of-sight (Terrain::firstVisibleAlong): a geometry test, not what is
// drawn (water and translucency don't block). Brick is the node's own cells
// at its own size, so a coarse node's block is two of its cells.

#include <array>
#include <cstdint>

#include <glm/vec3.hpp>

#include "brick.h"
#include "cartographer/worldgen_material.h"

namespace occupancy {

inline constexpr int kSide = 32;
inline constexpr int kBits = kSide * kSide * kSide;
inline constexpr int kWords = kBits / 64;

struct Grid {
    std::array<std::uint64_t, kWords> bits{};
    static constexpr int index(int x, int y, int z) { return x + kSide * (y + kSide * z); }
    bool solid(int x, int y, int z) const { return (bits[static_cast<std::size_t>(index(x, y, z) >> 6)] >> (index(x, y, z) & 63) & 1u) != 0; }
    void set(int x, int y, int z) { bits[static_cast<std::size_t>(index(x, y, z) >> 6)] |= std::uint64_t{1} << (index(x, y, z) & 63); }
    // Any block solid.
    bool any() const {
        for (std::uint64_t w : bits)
            if (w != 0) return true;
        return false;
    }
};

// The grid of a node's Brick.
Grid build(const Brick<cartographer::WorldgenMaterial>& b);

// Whether the segment from `a` to `b`, in the node's block units (0 to 32 a
// side; the ends may lie on or outside its faces, the segment is clipped to
// them), passes through a solid block.
bool blocked(const Grid& g, const glm::dvec3& a, const glm::dvec3& b);

}  // namespace occupancy
