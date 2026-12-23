#pragma once
// The pure half of meshing a terrain node (versions.md v0.2.21 c): from a
// Cartographer result's node data to its meshes, reading nothing of the
// trees or the view, so it can run in a goal actor's turn. The view's
// install half (SurveyorDraw) decides what is drawn: items, fine or coarse,
// probes, held and seen.

#include <array>
#include <cstddef>
#include <vector>

#include "cartographer/grid.h"
#include "chunk_mesh.h"
#include "node_meshes.h"
#include "surveyor_rules.h"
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


// `atRungSize`: the node, when its request was made, was a 3D draw node or a
// downgrade's replacement (TerrainNode::atRungSize), so its Brick is meshed.
NodeMeshes meshTerrainNode(const cartographer::NodeData& d, bool atRungSize, const NodeMeshInputs& in);
