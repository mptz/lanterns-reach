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
//   - No skirts (owner, 2026-12-03: see how the seams look first): a side at
//     the tile's edge reaches down to the neighbour's top, from the apron.
//   - Water: where water stands over the top, a translucent face at its
//     level.
// The tile's materials come from the Cartographer's worldgen palette, through
// the translation to the World's states.

#include <cstdint>
#include <vector>

#include "cartographer/grid.h"
#include "state_table.h"
#include "world_query.h"
#include "worldgen_translation.h"

struct ColumnMeshOptions {
    // Cut the tile into square pieces of this many cells a side as well
    // (0: none), each its own mesh with its own origin, faces never crossing
    // a piece: so a piece can be hidden alone (the 2D under 3D chunks).
    int cutCells = 0;
};

// The node's meshes, one per non-empty slab (and piece), by piece, then lowest first.
std::vector<WorldMesh> meshColumnNode(const cartographer::NodeBox& box, const cartographer::ColumnTop& top,
                                      const WorldgenTranslation& translation, const StateTable& states,
                                      ColumnMeshOptions options = {});
