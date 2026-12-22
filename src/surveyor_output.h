#pragma once
// What the Surveyor tells the output side, until stage 5 publishes deltas
// (proposals/surveyor-overhaul.md stages 3b and 4c): that it planned
// (before it builds: RenderItems drops fine meshes the plan no longer keeps
// fine); what meshing reads (copied into each request as it is made, so a
// goal actor's turn reads nothing that changes while it is out); a node's
// meshes to install; whether held meshes can be installed again; a node
// evicted (before its id is free for reuse); and its own invariants.

#include <optional>
#include <string>
#include <vector>

#include "cartographer/grid.h"
#include "node_meshes.h"
#include "terrain_node_mesh.h"
#include "terrain_tree.h"

class SurveyorOutput {
public:
    virtual void planned() = 0;
    virtual std::optional<NodeMeshInputs> meshInputs() const = 0;
    virtual void installMeshes(TerrainNodeId id, const cartographer::NodeData& d, NodeMeshes&& m) = 0;
    virtual bool reinstall(TerrainNodeId id) = 0;
    virtual void evicted(TerrainNodeId id) = 0;
    virtual std::vector<std::string> validate() const = 0;

protected:
    ~SurveyorOutput() = default;
};
