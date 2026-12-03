#pragma once
// The terrain as the game shows it (versions.md v0.2.12): the tree and the
// Surveyor for one viewpoint, every node meshed as it is made (the tree's
// visitor), and the meshes as render items for the app to upload. Leaves
// are drawn; their ancestors' meshes stay resident, undrawn
// (world/surveyor: every node keeps its mesh). The renderer isn't seen
// here: the app moves the items into it.
//
// Stand-ins (versions.md): 2D everywhere, column nodes drawn as blocks at
// their spacing (until v0.2.13 and the 3D layer); a fixed viewpoint, planned
// once (until v0.2.14).

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "coords.h"
#include "state_table.h"
#include "surveyor.h"
#include "terrain_mesh.h"
#include "terrain_tree.h"
#include "world_query.h"
#include "worldgen_translation.h"

class TerrainView {
public:
    // Render items from `firstItem` up (the chunk world's are below it).
    TerrainView(const std::string& seed, StateTable& states, std::uint32_t firstItem);

    struct Item {
        std::uint32_t item;
        WorldMesh mesh;
        bool drawn;
    };
    struct Stats {
        double planMs = 0, meshMs = 0;
        std::size_t nodes = 0, leaves = 0, items = 0, drawnItems = 0;
        std::size_t quads = 0, drawnQuads = 0, translucentQuads = 0;
        std::size_t meshBytes = 0, drawnMeshBytes = 0;  // 8 bytes a quad
        std::size_t treeBytes = 0;
    };

    // Plans and makes the terrain for the viewpoint; returns every render
    // item made (meshes to upload, with whether each is drawn).
    std::vector<Item> plan(const WorldPos& viewpoint);
    const Stats& stats() const { return stats_; }

private:
    StateTable& states_;
    WorldgenTranslation translation_;
    Terrain terrain_;
    Surveyor surveyor_;
    std::uint32_t nextItem_;
    std::map<TerrainNodeId, std::vector<std::uint32_t>> items_;  // a node's render items (its slabs)
    std::vector<Item> made_;
    Stats stats_;
};
