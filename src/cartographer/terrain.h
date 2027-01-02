#pragma once
// Terra's terrain from sampled fields (versions.md v0.2.11 step e; v0.2.15
// steps f and i): the density at a sample, the sampled surface's range and
// classification, a column
// node's topmost-solid height field, and Bricks at a cube node's spacing.
//
//   solid where z < surface and bias(surface − z) + caves > 0
//
// `surface` comes from the node's 2D grid at the sample's column; `caves` is
// the node's 3D noise, sampled only below `surface` (v0.2.15 step g: caves
// only carve), and column nodes have none. A cell of a Brick at spacing
// s takes the sample at its minimum corner, so cells at every spacing share
// positions.

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>


#include "brick.h"
#include "cartographer/grid.h"
#include "cartographer/worldgen_material.h"

namespace cartographer {

// The digest's per-entry term for worldgen materials (data/content-digest's
// H; the Cartographer's own, compared by sampled regeneration).
std::uint64_t worldgenDigestTerm(const WorldgenMaterial& m);

// A node's sampled grids, before its data is made (internal to the
// Cartographer; public for tests).
struct TerrainInputs {
    const NodeBox& box;
    const std::vector<FieldGrid>& fields;  // its 2D fields, and 3D noise for a cube node
    const Grid* field(std::uint32_t id) const;
};
// `surface` at a sample of the node's 2D grids.
double surfaceAt(const TerrainInputs& in, int i, int j);
// The density at a sample of a cube node's 3D grid: bias + caves below
// `surface`, and −crust above it (air; the caves field isn't read there).
double densityAt(const TerrainInputs& in, int i, int j, int k);
namespace terra {
enum class Rock : std::uint8_t;  // terra.h
struct TieredRock;
}
// The rock at a world point within a node's geology lattice (v0.2.43;
// design/geology.md, geology/rock-selection), as its cells read it.
terra::Rock rockAt(const TerrainInputs& in, double x, double y, double z);
// The same with its tier (v0.2.44 a).
terra::TieredRock tieredRockAt(const TerrainInputs& in, double x, double y, double z);
// The specific rock at a point (v0.2.44 c): its terra::Member, −1 in a node
// that chooses none (coarser than 2×); and the node's chunk set and its
// corners' lists (corner q at the box's min + (q & 1, q >> 1 & 1, q >> 2 &
// 1) × its size).
int memberAt(const TerrainInputs& in, double x, double y, double z);
struct MemberSets {
    bool members = false;
    std::uint64_t set = 0;
    std::array<std::uint64_t, 8> corners{};
};
MemberSets memberSets(const TerrainInputs& in);
// The surface's range over the node's footprint as sampled (its own cells'
// columns), exact at spacing 1 (world/octave-pyramid's decision: no bounds
// from the generator's formulas).
SurfaceBounds surfaceBounds(const TerrainInputs& in);
// A cube node's materials at its spacing: 64³ cells, each from the sample at
// its minimum corner, by the topmost-solid rule (terra.h).
std::vector<WorldgenMaterial> cellMaterials(const TerrainInputs& in);
// The solidity of the cells in a shell one cell thick around a cube node
// (render/voxel-ao; v0.2.45): (i, j, k) from −1 to 64 at index (i + 1) + 66
// ((j + 1) + 66 (k + 1)), 1 where the neighbouring node's own cell is solid
// (neither air nor water), by the same rule as its cells (so the neighbour's
// Brick agrees); the node's own cells left 0.
std::vector<std::uint8_t> shellSolidity(const TerrainInputs& in);
// The cave walls' normals of a cube node's cells (NodeContent::caveNormals,
// v0.2.42 e): from its grids and the cells made from them.
std::vector<NodeContent::CaveNormal> caveNormals(const TerrainInputs& in, const std::vector<WorldgenMaterial>& cells);
// A cube node's classification from its own cells: air, water, or (chunks
// only) solid where every cell is, else mixed. Relative to its level, a
// statement about what it sampled, except where exact (`certain`): at chunk
// size, whose cells are the voxels, and air above the declared ceiling.
Classification classify(const TerrainInputs& in, const std::vector<WorldgenMaterial>& cells);
// The same without keeping the cells (stops at the first that rules out every
// uniform kind).
Classification classify(const TerrainInputs& in);
ColumnTop columnTop(const TerrainInputs& in);

// A 2D grid's gradient (v0.2.42 b): per sample of `heights` (x fastest, n0 ×
// n1, `spacing` apart), central differences, one-sided at the edges.
void gradient(const std::vector<float>& heights, int n0, int n1, double spacing, std::vector<float>& dx, std::vector<float>& dy);
// The surface fields of a node's `landmass` grid (kSurfaceSlopeX, Y).
std::vector<FieldGrid> surfaceFields(const Grid& landmass);

// A hand-made ColumnTop's slopes from its `surface` (columnTop fills them).
void fillSlope(ColumnTop& top);
// The node's Brick from its cells (cellMaterials).
// `extent` (1 to 64): the cells hold materials only in their low extent³ corner,
// the rest air (sub_cubes::downsample's coarse cells); the corner alone is read,
// and the Brick is the same as from every cell.
std::unique_ptr<Brick<WorldgenMaterial>> buildBrick(const std::vector<WorldgenMaterial>& cells, int extent = kChunkSize);

}  // namespace cartographer
