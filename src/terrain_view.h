#pragma once
// The terrain as the game shows it (versions.md v0.2.12): the tree and the
// Surveyor for one viewpoint, every node meshed as it is made (the tree's
// visitor), and the meshes as render items for the app to upload. The
// renderer isn't seen here: the app moves the items into it.
//   - Replanned as the viewpoint moves (more than kReplanDistance since the
//     last complete plan), within a time budget a frame; an unfinished pass
//     carries on next frame.
//   - Evicted nodes' items are retired (an empty mesh, a newer version) and
//     their ids reused.
//   - What is drawn follows what is on the GPU: a leaf is drawn once its
//     meshes are installed; a parent stays drawn until all its children's
//     are, then the swap happens in one frame, so splitting never shows a
//     gap. Merging is immediate: the parent kept its mesh (world/surveyor:
//     every node keeps its mesh).
//
// Stand-ins (versions.md): 2D everywhere, column nodes drawn as blocks at
// their spacing (until v0.2.13 and the 3D layer); no hysteresis between
// levels yet (v0.2.14).

#include <cstdint>
#include <functional>
#include <limits>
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
    // Replan when the viewpoint has moved this far since the last complete
    // plan (a placeholder).
    static constexpr double kReplanDistance = 16.0;

    // Render items from `firstItem` up (the chunk world's are below it).
    TerrainView(const std::string& seed, StateTable& states, std::uint32_t firstItem);

    // A mesh to upload: a node's slab, or an empty mesh retiring an item.
    struct Upload {
        std::uint32_t item;
        std::uint64_t version;
        WorldMesh mesh;
    };
    struct Stats {
        PlanStats plan;
        double meshMs = 0;
        std::size_t nodes = 0, leaves = 0, items = 0, retired = 0;
        std::size_t quads = 0, translucentQuads = 0, meshBytes = 0;  // made this pass (8 bytes a quad)
        std::size_t residentQuads = 0;                                // every live item's
    };

    // Plans (or carries on planning) for the viewpoint if it moved, or the
    // last pass was unfinished; returns the uploads this made. `force`
    // plans whatever the distance.
    std::vector<Upload> update(const WorldPos& viewpoint, double budgetMs = std::numeric_limits<double>::infinity(),
                               bool force = false);
    // Whether each live item is drawn now, given what is installed.
    using Installed = std::function<std::uint64_t(std::uint32_t item)>;
    std::vector<std::pair<std::uint32_t, bool>> drawFlags(const Installed& installed) const;

    const Stats& stats() const { return stats_; }
    const Terrain& terrain() const { return terrain_; }
    bool settled() const { return complete_; }
    std::uint64_t passes() const { return passes_; }  // planning passes so far
    // For tests: a live node's render items, and each item's latest version.
    std::vector<std::uint32_t> itemsOf(TerrainNodeId id) const {
        const auto it = items_.find(id);
        return it == items_.end() ? std::vector<std::uint32_t>{} : it->second.items;
    }
    std::uint64_t latestVersion(std::uint32_t item) const {
        const auto it = versions_.find(item);
        return it == versions_.end() ? 0 : it->second;
    }

private:
    struct NodeItems {
        std::vector<std::uint32_t> items;
        std::size_t quads = 0;
    };
    std::uint32_t takeItem();

    StateTable& states_;
    WorldgenTranslation translation_;
    Terrain terrain_;
    Surveyor surveyor_;
    std::uint32_t nextItem_;
    std::vector<std::uint32_t> freeItems_;
    std::map<std::uint32_t, std::uint64_t> versions_;  // each item's latest version
    std::map<TerrainNodeId, NodeItems> items_;          // a live node's render items (its slabs)
    std::vector<Upload> made_;
    Stats stats_;
    std::optional<WorldPos> plannedAt_;
    bool complete_ = false;
    std::uint64_t passes_ = 0;
};
