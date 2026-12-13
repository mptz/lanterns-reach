#pragma once
// A 3D node's sub-cubes (design/terrain-states.md, "Sub-cubes"; the octree
// overhaul, proposals/octree-overhaul.md): its 8 octants, each drawn with
// a fine mesh at the node's cell size and a coarse one at twice it.
// Octant index x + 2y + 4z, by the half of the node each axis lies in.

#include <array>
#include <cstdint>
#include <vector>

#include <glm/vec3.hpp>

#include "brick.h"
#include "cartographer/request.h"
#include "cartographer/worldgen_material.h"
#include "world_query.h"

namespace sub_cubes {

inline constexpr int kOctants = 8;

// A mesh's quads by octant of its cells (`half` cells: 32 for a node's own
// cells, 16 for its coarse mesh's), quads crossing an octant boundary split
// there (so close to what meshing each 32³ sub-cube alone gives).
std::array<WorldMesh, kOctants> splitByOctant(const WorldMesh& m, int half = 32);

// How many quads each octant's split mesh holds (splitByOctant's counts,
// without the meshes).
std::array<int, kOctants> quadsByOctant(const WorldMesh& m, int half = 32);

// A Brick's cells downsampled 2× (owner, 2026-12-12: a 2×2×2 block solid if
// any cell is, as its topmost solid cell; else water if any; else air): the
// coarse 32³ in the low corner of a 64³ cell array (index brickCellIndex),
// the rest air.
std::vector<cartographer::WorldgenMaterial> downsample(const Brick<cartographer::WorldgenMaterial>& b);

// The octant of a node's box holding a point (clamped to the box).
int octantAt(const cartographer::NodeBox& box, const glm::dvec3& p);

}  // namespace sub_cubes
