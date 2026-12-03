#pragma once
// The terrain tree (world/surveyor; versions.md v0.2.12 step a): one sparse
// tree of terrain nodes spanning the view, owned by the world. Roots sit on
// the fixed 2¹⁷ grid and are loaded where the view sphere touches them (at
// most 3×3); each keeps its fields. Below them nodes halve strictly down to
// chunk-sized leaves: column nodes (2D, four children) by default, cube nodes
// (3D, eight children, at most 2¹³) where world/surveyor's rules ask for 3D.
//
// A node is metadata only (box, kind, certainty, surface bounds, flags,
// links): its composed fields and Brick exist while it is made, are handed
// to a visitor (step c's mesher), and are dropped. Refining a node is one
// Cartographer request for all its children, regenerating the chain from
// the root; certainly air, water or solid children carry their flag and are
// never refined. Nodes and sibling sets live in slabs; a node is never
// evicted while it has descendants (coarsening evicts children first), so
// the tree stays connected to its roots.
//
// Stand-ins (versions.md, Stand-ins in v0.2): sibling sets are plain
// structs, made directly by the planner, until goals (v0.2.21); the
// Terrain derives the keys the Cartographer asks for, as the server would.

#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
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
    bool edited = false;                  // the edited leaf, or an ancestor of it (world/surveyor rule 3)
    TerrainNodeId parent = kNoTerrainNode;
    SiblingSetId children = kNoSiblingSet;
    bool live = false;  // in the slab's use

    bool isRoot() const { return parent == kNoTerrainNode; }
    bool isLeaf() const { return children == kNoSiblingSet; }
    // A chunk-sized leaf, a certain node, or a column at chunk size: nothing below.
    bool refinable() const {
        return box.log2Size > cartographer::kChunkLog2 && certainty == cartographer::Certainty::Mixed;
    }
};

// A node's children, made together by one request.
struct SiblingSet {
    TerrainNodeId parent = kNoTerrainNode;
    std::vector<TerrainNodeId> nodes;  // in the Cartographer's outputBoxes order
    bool live = false;
};

// The rules for when a node is 3D (world/surveyor, versions.md v0.2.12 step
// a), and what is placeholder about them.
struct TerrainRules {
    // Rule 1: a column node's children are cube nodes where its relief band
    // (its footprint × [surface low − crust reach, high + ramp]) lies within
    // this distance of the viewpoint. Placeholder: the handover, 1,024.
    double cubeRadius = 1024.0;
    // How far below the surface's lowest point cube children reach (the
    // crust and the caves near it); below it, nothing is made.
    double crustReach = 64.0;
};

class Terrain {
public:
    // `seed` is the world seed's string (ASCII); the Terrain holds the
    // server's key provider for it.
    Terrain(const std::string& seed, TerrainRules rules = {});
    Terrain(const Terrain&) = delete;
    Terrain& operator=(const Terrain&) = delete;

    // Loads the roots the view sphere (radius 2¹⁷, the view radius) around
    // `viewpoint` touches and evicts the others with their trees. Returns
    // the roots in order (y, then x).
    std::vector<TerrainNodeId> loadRoots(const WorldPos& viewpoint);

    // The viewpoint the 3D rule measures from.
    void setViewpoint(const WorldPos& p) { viewpoint_ = p; }
    // Rule 3: the edited leaf (a chunk), whose ancestors' footprints are 3D
    // down to it. None by default.
    // Marks the live nodes over it at once.
    void setEditedLeaf(std::optional<cartographer::NodeBox> chunk);

    // Makes the node's children with one request; fatal if it already has
    // children or can't be refined. The visitor, if set, sees each child's
    // data before it is dropped.
    SiblingSetId refine(TerrainNodeId id);
    // Evicts the node's descendants, deepest first.
    void coarsen(TerrainNodeId id);

    using Visitor = std::function<void(TerrainNodeId, const cartographer::NodeData&)>;
    void setVisitor(Visitor v) { visitor_ = std::move(v); }

    const TerrainNode& node(TerrainNodeId id) const { return nodes_[id]; }
    const SiblingSet& siblings(SiblingSetId id) const { return sets_[id]; }
    const std::vector<TerrainNodeId>& roots() const { return roots_; }
    // A loaded root's data (its fields, top and bounds).
    const cartographer::NodeData& rootData(TerrainNodeId root) const;
    const TerrainRules& rules() const { return rules_; }
    std::size_t liveNodes() const { return liveNodes_; }
    std::size_t liveSets() const { return liveSets_; }

    // The child kind world/surveyor's rules give a node (and, for a column's
    // cube children, their z range).
    struct ChildPlan {
        cartographer::NodeKind kind = cartographer::NodeKind::Column;
        std::int64_t zMin = 0, zMax = 0;
    };
    ChildPlan planChildren(TerrainNodeId id) const;

private:
    friend struct TerrainTestAccess;
    TerrainNodeId allocNode();
    SiblingSetId allocSet();
    void freeNode(TerrainNodeId id);
    bool over(const cartographer::NodeBox& b) const;  // the box holds the edited leaf
    cartographer::Result generate(const cartographer::Request& q, const cartographer::NodeData* root);

    cartographer::Cartographer cart_;
    cartographer::KeyDeriver deriver_;
    TerrainRules rules_;
    WorldPos viewpoint_;
    std::optional<cartographer::NodeBox> editedLeaf_;
    Visitor visitor_;

    std::vector<TerrainNode> nodes_;
    std::vector<SiblingSet> sets_;
    std::vector<TerrainNodeId> freeNodes_;
    std::vector<SiblingSetId> freeSets_;
    std::size_t liveNodes_ = 0, liveSets_ = 0;
    std::vector<TerrainNodeId> roots_;
    // Each loaded root's data, by root node id (the only data kept).
    std::vector<std::pair<TerrainNodeId, cartographer::Result>> rootData_;
};

// Test-only access (versions.md: called out in RELEASES.md): what each node
// holds besides metadata.
struct TerrainTestAccess {
    // Nodes holding composed fields or a Brick between requests: the roots.
    static std::vector<TerrainNodeId> nodesHoldingData(const Terrain& t);
};
