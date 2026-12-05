#pragma once
// A column node (2D terrain tile) drawn as blocks at its own spacing
// (versions.md v0.2.12; Stand-ins in v0.2: until v0.2.13's far surfaces):
// one block column per sample of its 64² footprint, its top face at the
// node's top height, its sides down to each lower neighbour (render/terrain).
//   - Packed quads hold 6-bit positions, so a tile's mesh is cut into
//     vertical slabs of 64 cells, each its own WorldMesh with its own origin
//     (WorldMesh::cellLog2 = the node's spacing, log2).
//   - Top faces merge greedily where neighbours are level and alike; side
//     faces don't merge.
//   - Skirts (owner, 2026-12-04, after seeing the seams: v0.2.12 had none):
//     at the tile's edge a side reaches two cells below the neighbour's top
//     (from the apron), and is drawn unless the neighbour is two or more
//     cells higher. A neighbour may be coarser, up to twice the spacing
//     (2:1 balance), and round the joint's height differently, so no gap
//     shows.
//   - The sea (v0.2.14 step f): its top at sea level, opaque water, like any
//     other top; the 2D draws nothing translucent.
// The tile's materials come from the Cartographer's worldgen palette, through
// the translation to the World's states (the sea: opaque water by depth
// band).

#include <cstdint>
#include <vector>

#include "cartographer/grid.h"
#include "state_table.h"
#include "world_query.h"
#include "worldgen_translation.h"

// The node's meshes, one per non-empty slab, lowest first.
std::vector<WorldMesh> meshColumnNode(const cartographer::NodeBox& box, const cartographer::ColumnTop& top,
                                      const WorldgenTranslation& translation, const StateTable& states);
