#pragma once
// A terrain node's meshes as the pure half of meshing makes them
// (terrain_node_mesh.h; versions.md v0.2.21 c), on their own so the tree's
// goal actors can hold them.

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "chunk_mesh.h"
#include "sub_cubes.h"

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
