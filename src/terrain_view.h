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
//   - 3D placeholders (owner, 2026-11-29: to judge the 3D decision and the
//     far field on their own before the 3D layer): the 2D plan stops where
//     3D would start (SurveyorRules::stopWhere3D), and each leaf the 3D
//     rules would convert is drawn as one flat bright square over its
//     footprint, at its surface's low point (so the viewpoint is above
//     it), lamp and brick in a checkerboard by node position so neighbours
//     show apart; its 2D mesh is kept but not drawn. Placeholders are
//     settled after each complete pass.
//
// Stand-ins (versions.md): column nodes drawn as blocks at their spacing
// (until v0.2.13), 3D as placeholders (until the 3D layer); no hysteresis
// between levels yet (v0.2.14).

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
        std::size_t placeholders = 0;                                 // nodes drawn as 3D placeholders after the pass
        std::map<std::int64_t, int> placeholderSizes;                 // of them, by node size
    };

    // Plans (or carries on planning) for the viewpoint if it moved, or the
    // last pass was unfinished; returns the uploads this made. `force`
    // plans whatever the distance.
    std::vector<Upload> update(const WorldPos& viewpoint, double budgetMs = std::numeric_limits<double>::infinity(),
                               bool force = false);
    // Whether each live item is drawn now, given what is installed; and,
    // if asked, the nodes drawn (the mosaic as shown).
    using Installed = std::function<std::uint64_t(std::uint32_t item)>;
    std::vector<std::pair<std::uint32_t, bool>> drawFlags(const Installed& installed,
                                                          std::vector<TerrainNodeId>* drawnNodes = nullptr) const;

    const Stats& stats() const { return stats_; }
    const Terrain& terrain() const { return terrain_; }
    bool settled() const { return complete_; }
    std::uint64_t passes() const { return passes_; }  // planning passes so far
    // For tests: a live node's render items, and each item's latest version.
    std::vector<std::uint32_t> itemsOf(TerrainNodeId id) const {
        const auto it = items_.find(id);
        return it == items_.end() ? std::vector<std::uint32_t>{} : it->second.items;
    }
    // The node's 3D placeholder item, if it is drawn as one.
    std::optional<std::uint32_t> placeholderOf(TerrainNodeId id) const {
        const auto it = placeholders_.find(id);
        return it == placeholders_.end() ? std::nullopt : std::optional<std::uint32_t>(it->second);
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
    void retire(std::uint32_t item);
    void settlePlaceholders();
    // The items drawn for a node (its placeholder if a leaf with one, else
    // its slabs), and those that never are while it is live.
    void nodeItems(TerrainNodeId id, std::vector<std::uint32_t>& drawn, std::vector<std::uint32_t>& hidden) const;

    StateTable& states_;
    WorldgenTranslation translation_;
    Terrain terrain_;
    Surveyor surveyor_;
    std::uint32_t nextItem_;
    std::vector<std::uint32_t> freeItems_;
    std::map<std::uint32_t, std::uint64_t> versions_;  // each item's latest version
    std::map<TerrainNodeId, NodeItems> items_;          // a live node's render items (its slabs)
    std::map<TerrainNodeId, std::uint32_t> placeholders_;  // leaves drawn as 3D placeholders: their items
    StateId placeholderStates_[2];                     // lamp, brick
    std::vector<Upload> made_;
    Stats stats_;
    std::optional<WorldPos> plannedAt_;
    bool complete_ = false;
    std::uint64_t passes_ = 0;
};
