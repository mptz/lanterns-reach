#pragma once
// A 3D node's sub-cubes (design/terrain-states.md, "Sub-cubes"; the octree
// overhaul, proposals/octree-overhaul.md): its 8 octants, each drawn with
// a fine mesh at the node's cell size and a coarse one at twice it.
// Octant index x + 2y + 4z, by the half of the node each axis lies in.

#include <array>
#include <cstdint>
#include <functional>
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

// A Brick's cells downsampled 2× by point sampling (owner, 2026-12-12: each
// 2×2×2 block takes its minimum corner's kind (air, water, solid; a solid
// one, the material of the corner's column's topmost solid cell in the
// block, so a top keeps its grass), as the Cartographer's Bricks
// take the sample at each cell's minimum corner, so the downsample matches a
// Brick made at twice the spacing where both read the same fields; the
// average height kept to within half a fine cell, at any slope). Thin
// features may vanish or stay by their alignment (natural terrain; player
// builds, often a block thick, may want another rule, owner 2026-12-12).
// The coarse 32³ in the low corner of a 64³ cell array (index
// brickCellIndex), the rest air.
std::vector<cartographer::WorldgenMaterial> downsample(const Brick<cartographer::WorldgenMaterial>& b);

// The octant of a node's box holding a point (clamped to the box).
int octantAt(const cartographer::NodeBox& box, const glm::dvec3& p);

// Seam caps (design/terrain-states.md, "Sub-cubes"; owner, 2026-12-12:
// isotropic), across an internal octant plane (fine 32, coarse 16, on every
// axis) between a coarse sub-cube and a fine one. Each mesh carries the caps
// that fill a crack beside the other kind and lie buried in solid beside
// its own kind. "Solid": neither air nor water.
// A coarse mesh's: a coarse cell solid beside fine cells that aren't, its
// face toward the plane, added where the coarse cell across is solid too
// (else the coarse mesh has that face already) and any of the 2×2 fine
// cells just across the plane isn't solid.
// `appearance(material, face)` gives the face's appearance id. Opaque quads,
// one coarse cell each, no slope normal.
// `normal(cell)`, if given, is a cap's slope normal code (slope_normal.h; a
// mesh coarser than 1 unit): the cell's, as the faces beside it carry.
using CapNormal = std::function<std::uint32_t(glm::ivec3 cell)>;
void addCaps(WorldMesh& coarse, const Brick<cartographer::WorldgenMaterial>& fine, const std::vector<cartographer::WorldgenMaterial>& coarseCells,
             const std::function<std::uint32_t(cartographer::WorldgenMaterial, int face)>& appearance, const CapNormal& normal = {});
// A fine mesh's (point sampling lets coarse be air where fine is solid): a
// fine cell solid beside a fine cell that is solid too (so the fine mesh has
// no face there) whose coarse cell is air, its face toward the plane.
void addFineCaps(WorldMesh& fine, const Brick<cartographer::WorldgenMaterial>& cells, const std::vector<cartographer::WorldgenMaterial>& coarseCells,
                 const std::function<std::uint32_t(cartographer::WorldgenMaterial, int face)>& appearance, const CapNormal& normal = {});

}  // namespace sub_cubes
