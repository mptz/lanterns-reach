#pragma once
// The terrain as the game shows it (versions.md v0.2.12, "Two trees"): the
// trees and the Surveyor for one viewpoint, every node meshed as it is made
// (the tree's visitor), and the meshes as render items for the app to
// upload. The renderer isn't seen here: the app moves the items into it.
//   - The Surveyor marks out again as the viewpoint moves (more than
//     kReplanDistance since it last did); the tree builds within a time
//     budget a frame.
//   - Evicted nodes' items are retired (an empty mesh, a newer version) and
//     their ids reused.
//   - The quadtree's mosaic follows what is on the GPU: a leaf is drawn once
//     its meshes are installed; a parent stays drawn until all its
//     children's are, then the swap happens in one frame. Merging is
//     immediate: the parent kept its mesh (world/surveyor).
//   - 3D: each made chunk's Brick meshed by the chunk mesher (cells outside
//     it read as air), drawn once installed.
//   - The 2D under the 3D (owner, 2026-12-04): column nodes at the 2D's cap
//     are meshed in pieces of one chunk column each, and a piece is hidden
//     while a chunk of its column is drawn. So the 2D shows wherever no 3D
//     covers the ground (a viewpoint high above it), per chunk column.
//
// Stand-ins (versions.md): column nodes drawn as blocks at their spacing
// (until v0.2.13); no hysteresis between levels yet (v0.2.14).

#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "blocks.h"
#include "coords.h"
#include "state_table.h"
#include "surveyor.h"
#include "terrain_mesh.h"
#include "terrain_tree.h"
#include "world_query.h"
#include "worldgen_translation.h"

class TerrainView {
public:
    // Mark out again when the viewpoint has moved this far since the last
    // plan (a placeholder).
    static constexpr double kReplanDistance = 16.0;

    // Render items from `firstItem` up (the chunk world's are below it).
    // `rules` replaces the view's (tests: a smaller 3D sphere).
    TerrainView(const std::string& seed, const BlockRegistry& registry, std::uint32_t firstItem,
                std::optional<SurveyorRules> rules = std::nullopt);
    static SurveyorRules defaultRules();

    // A mesh to upload: a node's slab, or an empty mesh retiring an item.
    struct Upload {
        std::uint32_t item;
        std::uint64_t version;
        WorldMesh mesh;
    };
    struct Stats {
        bool planned = false;  // the Surveyor marked out this call
        PlanStats plan;
        BuildStats build;
        double meshMs = 0;
        std::size_t items = 0, retired = 0;
        std::size_t quads = 0, translucentQuads = 0, meshBytes = 0;  // made this call (8 bytes a quad)
        std::size_t residentQuads = 0;                                // every live item's
        std::size_t chunks = 0, chunkQuads = 0;                       // 3D chunks meshed this call, and their quads
        double chunkMeshMs = 0;
    };

    // Marks out again if the viewpoint moved (or `force`), then builds
    // within `budgetMs` (the 3D within `budget3DMs` of it too); returns the
    // uploads this made.
    std::vector<Upload> update(const WorldPos& viewpoint, double budgetMs = std::numeric_limits<double>::infinity(),
                               double budget3DMs = std::numeric_limits<double>::infinity(), bool force = false);
    // Whether each live item is drawn now, given what is installed; and,
    // if asked, the nodes drawn.
    using Installed = std::function<std::uint64_t(std::uint32_t item)>;
    std::vector<std::pair<std::uint32_t, bool>> drawFlags(const Installed& installed,
                                                          std::vector<TerrainNodeId>* drawnNodes = nullptr) const;

    const Stats& stats() const { return stats_; }
    const Terrain& terrain() const { return terrain_; }
    const Surveyor& surveyor() const { return surveyor_; }
    // Nothing left to build for the last plan.
    bool settled() const { return terrain_.idle(); }
    std::uint64_t passes() const { return passes_; }  // plans so far
    // For tests: a live node's render items, and each item's latest version;
    // the chunk column a 2D piece shows (none for an uncut mesh).
    std::vector<std::uint32_t> itemsOf(TerrainNodeId id) const {
        const auto it = items_.find(id);
        return it == items_.end() ? std::vector<std::uint32_t>{} : it->second.items;
    }
    std::optional<std::pair<std::int64_t, std::int64_t>> pieceColumn(std::uint32_t item) const {
        const auto it = pieceColumn_.find(item);
        if (it == pieceColumn_.end()) return std::nullopt;
        return it->second;
    }
    std::uint64_t latestVersion(std::uint32_t item) const {
        const auto it = versions_.find(item);
        return it == versions_.end() ? 0 : it->second;
    }

private:
    using Column = std::pair<std::int64_t, std::int64_t>;
    struct NodeItems {
        std::vector<std::uint32_t> items;
        std::size_t quads = 0;
    };
    std::uint32_t takeItem();
    void retire(std::uint32_t item);
    void addItems(TerrainNodeId id, std::vector<WorldMesh>& meshes, bool pieces);

    const BlockRegistry& registry_;
    StateTable& states_;
    WorldgenTranslation translation_;
    Terrain terrain_;
    Surveyor surveyor_;
    std::uint32_t nextItem_;
    std::vector<std::uint32_t> freeItems_;
    std::map<std::uint32_t, std::uint64_t> versions_;  // each item's latest version
    std::map<TerrainNodeId, NodeItems> items_;          // a live node's render items
    std::map<std::uint32_t, Column> pieceColumn_;       // a 2D piece's chunk column
    std::map<Column, std::set<TerrainNodeId>> chunks_;  // chunks with items, by chunk column
    std::vector<Upload> made_;
    Stats stats_;
    std::optional<WorldPos> plannedAt_;
    std::uint64_t passes_ = 0;
};
