#pragma once
// The pure half of meshing a terrain node (versions.md v0.2.21 c): from a
// Cartographer result's node data to its meshes, reading nothing of the
// trees or the view, so it can run in a goal actor's turn. The view's
// install half (TerrainView) decides what is drawn: items, fine or coarse,
// probes, held and seen.

#include <array>
#include <cstddef>
#include <vector>

#include "cartographer/grid.h"
#include "chunk_mesh.h"
#include "sub_cubes.h"
#include "surveyor.h"
#include "worldgen_translation.h"

// What meshing reads, all of it fixed while a request is out (the block
// definitions, the state table, the worldgen palette's translation and the
// Surveyor's rules as given to the request).
struct NodeMeshInputs {
    const BlockRegistry& registry;
    const StateTable& states;
    const WorldgenTranslation& translation;
    SurveyorRules rules;
};

struct NodeMeshes {
    enum class Kind : std::uint8_t {
        None,      // nothing to draw (a root, no Brick, not a draw node, or empty)
        Slabs,     // a column node's slabs or far surface
        WaterBox,  // a uniform water Brick: one mesh, no sub-cubes
        SubCubes,  // a 3D draw node: each octant's fine and coarse mesh
    };
    Kind kind = Kind::None;
    std::vector<WorldMesh> slabs;  // Slabs, or WaterBox's one mesh
    std::array<WorldMesh, sub_cubes::kOctants> fine, coarse;
    // For the view's stats.
    double columnMs = 0.0;   // a column node's meshing
    bool chunkMeshed = false;  // a 3D Brick was meshed (Stats::chunks)
    double chunkMs = 0.0, subCubeMs = 0.0;
    std::size_t chunkQuads = 0;
};

// `atRungSize`: the node, when its request was made, was a 3D draw node or a
// downgrade's replacement (TerrainNode::atRungSize), so its Brick is meshed.
NodeMeshes meshTerrainNode(const cartographer::NodeData& d, bool atRungSize, const NodeMeshInputs& in);
