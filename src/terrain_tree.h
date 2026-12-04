#pragma once
// The terrain tree (world/surveyor; versions.md v0.2.12 step a): a store of
// the terrain nodes that exist, and nothing that decides. Roots sit on the
// fixed 2¹⁷ grid. Two operations change the tree, kept apart so any node
// can become 3D by itself (owner, 2026-11-29):
//   - split: a column node (2D) into four column nodes of half its size, a
//     cube node (3D) into eight cube nodes of half its size;
//   - convert: a column node into cube nodes of its own size, stacked over
//     a height range (where its terrain is), with no halving.
// So 2D and 3D mix freely at every level, down to a single chunk-sized 3D
// node among 2D ones. Which, where and when is the Surveyor's (surveyor.h).
//
// A node is metadata only (box, kind, certainty, surface bounds, flags,
// links): its composed fields and Brick exist while it is made, are handed
// to a visitor (step c's mesher), and are dropped. Splitting is one
// Cartographer request for all the node's children, regenerating the chain
// from the root; certainly air, water or solid children carry their flag
// and can't be split. Nodes and sibling sets (a node's children) live in
// slabs. A node is never evicted while it has children: merging evicts the
// deepest first, so the tree stays connected to its roots.
//
// Stand-ins (versions.md, Stand-ins in v0.2): splits are made directly by
// the planner until goals (v0.2.21), and the tree derives the keys the
// Cartographer asks for, as the server would.

#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "cartographer/cartographer.h"
#include "coords.h"

using TerrainNodeId = std::uint32_t;
inline constexpr TerrainNodeId kNoTerrainNode = std::numeric_limits<TerrainNodeId>::max();
using SiblingSetId = std::uint32_t;
inline constexpr SiblingSetId kNoSiblingSet = std::numeric_limits<SiblingSetId>::max();

struct TerrainNode {
    cartographer::NodeBox box;
    cartographer::Certainty certainty = cartographer::Certainty::Mixed;
    cartographer::SurfaceBounds surface;  // the surface's reach over the footprint, at full detail
    bool edited = false;                  // the edited leaf, or a node over it (world/surveyor rule 3)
    // False for a child its request's mask left out: its box only, no
    // certainty or bounds yet, until makeNode (owner, 2026-12-03: make only
    // what the plan needs).
    bool made = true;
    TerrainNodeId parent = kNoTerrainNode;
    SiblingSetId children = kNoSiblingSet;  // half-size nodes, or (a converted column) same-size cubes
    bool live = false;  // in the slab's use

    bool isRoot() const { return parent == kNoTerrainNode; }
    bool isLeaf() const { return children == kNoSiblingSet; }
    // Above chunk size and not certain: it can be split.
    bool splittable() const {
        return made && box.log2Size > cartographer::kChunkLog2 && certainty == cartographer::Certainty::Mixed;
    }
};

// A node's children, made together by one request.
struct SiblingSet {
    TerrainNodeId parent = kNoTerrainNode;
    std::vector<TerrainNodeId> nodes;  // in the Cartographer's outputBoxes order
    bool live = false;
};


class Terrain {
public:
    // `seed` is the world seed's string (ASCII); the tree holds the server's
    // key provider for it.
    explicit Terrain(const std::string& seed);
    Terrain(const Terrain&) = delete;
    Terrain& operator=(const Terrain&) = delete;

    // The root whose footprint starts at (x, y) (multiples of 2¹⁷): loads it
    // (generating its fields, kept while it is loaded) unless it is loaded.
    TerrainNodeId loadRoot(std::int64_t x, std::int64_t y);
    // Merges the root's tree and evicts it.
    void evictRoot(TerrainNodeId root);
    const std::vector<TerrainNodeId>& roots() const { return roots_; }

    // Makes the node's children of half its size (four columns or eight
    // cubes) with one request; fatal if it has children or can't be split.
    // The children whose data `keep` accepts is kept until each is split or
    // converted in turn (or dropTransient), so the next level starts from it
    // instead of the root: a pass that plans its splits computes every level
    // once. A node's kept data is used, then dropped, when it is split or
    // converted.
    using Keep = std::function<bool(const cartographer::NodeBox&)>;
    // `mask` (bit k for the k-th child in outputBoxes' order; 0: all) makes
    // only those children; the rest are left unmade (TerrainNode::made).
    SiblingSetId split(TerrainNodeId id, const Keep& keep = {}, std::uint32_t mask = 0);
    // Replaces a column node's 2D with cube nodes of its own size over
    // [zMin, zMax) (aligned to its size), as its children, with one request.
    // Fatal for a cube node, one with children, or one above 2¹³.
    SiblingSetId convert(TerrainNodeId id, std::int64_t zMin, std::int64_t zMax, const Keep& keep = {}, std::uint32_t mask = 0);
    // Makes an unmade node by itself (its chain from the root), as a mask
    // left it; fatal if it is made.
    void makeNode(TerrainNodeId id);
    // The reverse for a made leaf below a root: back to its box only (the
    // unmade visitor is told first, so its mesh can go).
    void unmake(TerrainNodeId id);
    using UnmadeVisitor = std::function<void(TerrainNodeId)>;
    void setUnmadeVisitor(UnmadeVisitor v) { unmadeVisitor_ = std::move(v); }
    // A column node's top chunk per chunk column (cartographer::chunkTops),
    // or null (larger nodes, cube nodes).
    const std::vector<std::int32_t>* chunkTops(TerrainNodeId id) const {
        const auto it = chunkTops_.find(id);
        return it == chunkTops_.end() ? nullptr : &it->second;
    }
    // Drops all kept data (the end of a pass).
    void dropTransient();
    std::size_t transientBytes() const { return transientBytes_; }
    std::size_t peakTransientBytes() const { return peakTransientBytes_; }
    void resetPeakTransient() { peakTransientBytes_ = transientBytes_; }
    // Evicts the node's descendants, deepest first.
    void merge(TerrainNodeId id);

    // Rule 3's edited leaf (a chunk): nodes over it are flagged `edited`.
    void setEditedLeaf(std::optional<cartographer::NodeBox> chunk);
    const std::optional<cartographer::NodeBox>& editedLeaf() const { return editedLeaf_; }

    using Visitor = std::function<void(TerrainNodeId, const cartographer::NodeData&)>;
    void setVisitor(Visitor v) { visitor_ = std::move(v); }
    // Called for each node as it is evicted (merged away, or with its root),
    // before its id is freed for reuse.
    using EvictVisitor = std::function<void(TerrainNodeId)>;
    void setEvictVisitor(EvictVisitor v) { evicted_ = std::move(v); }

    const TerrainNode& node(TerrainNodeId id) const { return nodes_[id]; }
    const SiblingSet& siblings(SiblingSetId id) const { return sets_[id]; }
    // A loaded root's data (its fields, top and bounds).
    const cartographer::NodeData& rootData(TerrainNodeId root) const;
    std::size_t liveNodes() const { return liveNodes_; }
    std::size_t liveSets() const { return liveSets_; }
    // The tree's own memory: the slabs and the roots' data.
    std::size_t bytes() const;

private:
    friend struct TerrainTestAccess;
    TerrainNodeId allocNode();
    SiblingSetId allocSet();
    void freeNode(TerrainNodeId id);
    bool over(const cartographer::NodeBox& b) const;  // the box holds the edited leaf
    cartographer::Result generate(const cartographer::Request& q, const cartographer::NodeData* root,
                                  const cartographer::NodeData* self = nullptr);
    SiblingSetId make(TerrainNodeId id, const cartographer::Request& q, const Keep& keep);
    // A made node's data: its metadata, the visitor, and kept if `keep` takes it.
    void install(TerrainNodeId c, cartographer::NodeData& d, const Keep& keep);

    cartographer::Cartographer cart_;
    cartographer::KeyDeriver deriver_;
    std::optional<cartographer::NodeBox> editedLeaf_;
    Visitor visitor_;
    EvictVisitor evicted_;
    UnmadeVisitor unmadeVisitor_;
    std::unordered_map<TerrainNodeId, std::vector<std::int32_t>> chunkTops_;

    std::vector<TerrainNode> nodes_;
    std::vector<SiblingSet> sets_;
    std::vector<TerrainNodeId> freeNodes_;
    std::vector<SiblingSetId> freeSets_;
    std::size_t liveNodes_ = 0, liveSets_ = 0;
    std::vector<TerrainNodeId> roots_;
    // Each loaded root's data, by root node id (the only data kept between
    // passes).
    std::vector<std::pair<TerrainNodeId, cartographer::Result>> rootData_;
    // Data kept within a pass, until its node is split or converted.
    std::unordered_map<TerrainNodeId, cartographer::NodeData> transient_;
    std::size_t transientBytes_ = 0, peakTransientBytes_ = 0;
};

// Test-only access (versions.md: called out in RELEASES.md).
struct TerrainTestAccess {
    // Nodes holding composed fields or a Brick between requests: the roots.
    static std::vector<TerrainNodeId> nodesHoldingData(const Terrain& t);
};
