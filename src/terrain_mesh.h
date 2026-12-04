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
//   - Skirts: at the tile's edges, an exposed side reaches two cells further
//     down than the neighbour's top (the neighbour may be coarser, up to
//     twice the spacing, and see the joint differently), so no gap shows.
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
    bool skirts = true;  // tests can turn them off
    // Cut the tile into square pieces of this many cells a side as well
    // (0: none), each its own mesh with its own origin, faces never crossing
    // a piece: so a piece can be hidden alone (the 2D under 3D chunks).
    int cutCells = 0;
};

struct ColumnMeshStats {
    std::size_t topQuads = 0, sideQuads = 0, skirtQuads = 0, waterQuads = 0, slabs = 0;
};

// The node's meshes, one per non-empty slab (and piece), by piece, then lowest first.
std::vector<WorldMesh> meshColumnNode(const cartographer::NodeBox& box, const cartographer::ColumnTop& top,
                                      const WorldgenTranslation& translation, const StateTable& states,
                                      ColumnMeshOptions options = {}, ColumnMeshStats* stats = nullptr);
