#pragma once
// The terrain trees (world/surveyor; versions.md v0.2.12, "Two trees"; owner,
// 2026-12-04): the Surveyor marks out, the tree builds.
//   - Two trees in one store. The quadtree: column nodes (2D) from roots on
//     the fixed 2¹⁷ grid, covering the whole view. The octree: cube nodes
//     (3D) from cube roots of 2^cubeRootLog2 on a fixed grid around the
//     viewpoint. No column converts to cubes.
//   - Structure is the Surveyor's (surveyor.h): it adds roots and children
//     as boxes only (unmade) and merges nodes away, from the viewpoint and
//     this metadata alone, with no noise.
//   - Building is the tree's (build): it makes what is marked out, coarse to
//     fine, within a time budget, nearest first. Every Cartographer
//     request is here.
//       - 2D: every column node marked out, a node's unmade children
//         together by one request once it is made.
//       - 3D: the drawable leaves of any rung (chunks, and the coarse
//         rungs' leaves; v0.2.14) that are eager, guessed or wanted by a
//         signal, eager first, then nearest; one request at a time, no
//         separate share for coarse ones. Guesses (owner, 2026-12-04): each
//         chunk column's top chunk (the finest chunkTops estimate, an upper
//         bound, from any made node over it) is kept, off. A wanted leaf's
//         unmade ancestors are made first, each sibling set's request
//         masked to the children leading to wanted leaves. The rest of the
//         octree stays boxes.
//   - A node is metadata only (box, kind, certainty, surface bounds, links).
//     Its data is handed to a visitor and dropped, except a root's fields
//     (kept while it is loaded) and, while building, a made node's data
//     until its children are made from it (up to a memory cap; all dropped
//     when the tree is idle).
//   - Nodes and sibling sets (a node's children) live in slabs. A node is
//     never evicted while it has children: merging evicts the deepest first.
//
// Stand-ins (versions.md, Stand-ins in v0.2): built on the frame thread
// within a budget until the Dispenser's workers; the tree derives the keys
// the Cartographer asks for, as the server would.

#include <array>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "cartographer/cartographer.h"
#include "coords.h"

using TerrainNodeId = std::uint32_t;
inline constexpr TerrainNodeId kNoTerrainNode = std::numeric_limits<TerrainNodeId>::max();
using SiblingSetId = std::uint32_t;
inline constexpr SiblingSetId kNoSiblingSet = std::numeric_limits<SiblingSetId>::max();

// The detail the Surveyor intends for a node (owner, 2026-12-04: the
// intended level of detail is part of a node's state). A cube node: Full,
// real blocks (and every node above the drawn ones); Coarse2/4/8, a coarse
// rung's leaf (v0.2.14); None, nothing 3D (a made node with None is
// retiring: the tree releases it). A column node: Full, or None inside a 3D
// tile (not made, not drawn; v0.2.14).
enum class Detail : std::uint8_t { None, Full, Coarse2, Coarse4, Coarse8 };
// A rung's cell size (log2): Full 0, Coarse2 1, Coarse4 2, Coarse8 3.
inline int detailCellLog2(Detail d) { return d == Detail::Coarse2 ? 1 : d == Detail::Coarse4 ? 2 : d == Detail::Coarse8 ? 3 : 0; }
inline bool isCoarse(Detail d) { return d == Detail::Coarse2 || d == Detail::Coarse4 || d == Detail::Coarse8; }

struct TerrainNode {
    cartographer::NodeBox box;
    cartographer::Certainty certainty = cartographer::Certainty::Mixed;
    cartographer::SurfaceBounds surface;  // the surface's reach over the footprint, at full detail (made nodes)
    bool made = false;                    // has had its request: certainty and bounds are known
    // Made as a drawable leaf: its data went to the visitor as one, so the
    // view may hold meshes for it (v0.2.14 step d). A node made as an inner
    // node that becomes a drawable leaf is unmade, to be made as one.
    bool leafData = false;
    // The Surveyor's intent (cube nodes): its detail, and whether it is
    // eager (wanted as soon as possible, released last: the chunks around
    // the viewpoint's).
    Detail detail = Detail::Full;
    bool eager = false;
    TerrainNodeId parent = kNoTerrainNode;
    SiblingSetId children = kNoSiblingSet;  // half-size nodes of its kind
    bool live = false;                      // in the slab's use

    bool isRoot() const { return parent == kNoTerrainNode; }
    bool isLeaf() const { return children == kNoSiblingSet; }
    // Made and certainly air, water or solid: nothing below it to make.
    bool certain() const { return made && certainty != cartographer::Certainty::Mixed; }
    // A cube leaf at a drawn rung (v0.2.14): a chunk at Full, or a coarse
    // rung's leaf.
    bool atLeafRung() const {
        return box.kind == cartographer::NodeKind::Cube && isLeaf() &&
               ((detail == Detail::Full && box.log2Size == cartographer::kChunkLog2) || isCoarse(detail));
    }
    // One the 3D makes and signals: not a certain one (a certain solid leaf's
    // mesh, if it has a Brick, is still drawn: a cave's wall beside it).
    bool drawable() const { return atLeafRung() && !certain(); }
    // Open sea at full detail (v0.2.14 step f; owner, 2026-12-05): a cube
    // node certain to be water, drawn as a box of water so a ray through
    // deep sea absorbs down to the floor. (Nothing under a certain node is
    // made; its children, if any, go at the next plan.)
    bool waterBox() const {
        return box.kind == cartographer::NodeKind::Cube && certain() && certainty == cartographer::Certainty::Water &&
               detail == Detail::Full;
    }
};

// A node's children, made by one request (or by several, masked, in 3D).
struct SiblingSet {
    TerrainNodeId parent = kNoTerrainNode;
    std::vector<TerrainNodeId> nodes;  // in the Cartographer's outputBoxes order
    bool live = false;
};

// Which chunks the tree makes before anything is seen, beyond the
// Surveyor's eager ones (owner, 2026-12-04: a set of heuristics, each
// switched on or off; visibility signals add the rest, v0.2.13).
struct Guesses {
    bool topChunks = false;  // each chunk column's top chunk (chunkTops), kept for later use
};

// What the 3D is at a point (versions.md v0.2.13 step d; v0.2.14 step c:
// the drawable leaf there, of any rung): not in the octree (beyond the
// outermost rung, retiring, or not marked out); a drawable leaf marked out
// and unmade; made; or under a certain node (air or water; or solid).
enum class ChunkState : std::uint8_t { Outside, Unmade, Made, Air, Solid };
// The state at a point, and the node it comes from (a drawable leaf, a
// certain node, or none when Outside).
struct LeafAt {
    ChunkState state = ChunkState::Outside;
    cartographer::NodeBox box{};
};

// What wanted a drawable leaf made (versions.md v0.2.13): the Surveyor's eager
// marking (the 3×3×3 seed), a guess (the top chunks), a gap pick, a
// boundary-face pick, the growth guess (step e); Untagged, none (the claim
// check counts these: there should be none).
enum class Why : std::uint8_t { Eager, Guess, Gap, Face, Growth, Untagged };
inline constexpr std::size_t kWhyCount = 6;

// What a build call did.
struct BuildStats {
    struct BySize {
        int requests = 0;
        double milliseconds = 0;
    };
    std::map<int, BySize> bySize;  // requests by log2 of the (parent) node's size
    int requests = 0, columnRequests = 0, cubeRequests = 0;
    int nodesMade = 0, chunksMade = 0;
    double milliseconds = 0;    // in requests
    bool idle = false;          // nothing marked out is left to make
};

class Terrain {
public:
    // `seed` is the world seed's string (ASCII); the tree holds the server's
    // key provider for it.
    explicit Terrain(const std::string& seed);
    Terrain(const Terrain&) = delete;
    Terrain& operator=(const Terrain&) = delete;

    // ---- Structure (the Surveyor's): boxes only, no requests.
    // The column root whose footprint starts at (x, y) (multiples of 2¹⁷),
    // added unmade unless present.
    TerrainNodeId addColumnRoot(std::int64_t x, std::int64_t y);
    // A cube root (aligned, at most the 2¹³ cube ceiling) over a column
    // root that is present; added unmade unless present.
    TerrainNodeId addCubeRoot(const cartographer::NodeBox& cube);
    // Merges a root's tree and evicts it. A column root only once no cube
    // root lies over it.
    void removeRoot(TerrainNodeId root);
    const std::vector<TerrainNodeId>& roots() const { return roots_; }          // column roots
    const std::vector<TerrainNodeId>& cubeRoots() const { return cubeRoots_; }
    // Adds all the node's children as boxes (unmade); fatal if it has
    // children, is chunk-sized or is certain. A drawable leaf's meshes go at
    // once (v0.2.14 step d: an upgrade releases the old leaf).
    SiblingSetId addChildren(TerrainNodeId id);
    // Evicts the node's descendants, deepest first. A cube node left a
    // drawable leaf that wasn't made as one is unmade (v0.2.14 step d).
    void merge(TerrainNodeId id);
    // The Surveyor's intent for a cube node (TerrainNode::detail, eager).
    void setIntent(TerrainNodeId id, Detail detail, bool eager);
    // Whether a made drawable leaf (anything meshed) lies in the node's
    // subtree (the node included).
    bool anyLeafMade(TerrainNodeId id) const;

    // ---- Building (the tree's).
    // Nearest first, to here.
    void setFocus(const WorldPos& p) { focus_ = p; }
    void setGuesses(Guesses g) { guesses_ = g; }
    const Guesses& guesses() const { return guesses_; }
    // Whether a chunk is one the enabled guesses want (made or not).
    bool guessed(const cartographer::NodeBox& chunk) const;
    // Makes what is marked out: the 2D first (within `budgetMs` of
    // requests), then the 3D (within what is left, and `budget3DMs`). A
    // request is never cut short, so a call may overrun by one.
    BuildStats build(double budgetMs = std::numeric_limits<double>::infinity(),
                     double budget3DMs = std::numeric_limits<double>::infinity());
    // Whether the last build left nothing to make.
    bool idle() const { return idle_; }
    // Makes a drawable leaf of any rung (and the chain above it), now, with
    // no budget: tests and timing tools (v0.2.14 step b). False if a
    // certain ancestor leaves nothing to make.
    bool makeLeaf(TerrainNodeId leaf, BuildStats& stats);
    // Releases what is retiring (detail None) with nothing `held` (drawn)
    // or eager under it: a retiring cube root removed, a node merged, a
    // made leaf unmade (its data and meshes evicted, its box kept). Returns the
    // nodes released; cheap when nothing is retiring.
    int release(const std::function<bool(TerrainNodeId)>& held);
    // ---- Planning (versions.md v0.2.14 step a).
    // An estimate of the ground's height at (x, y) for planning: the
    // surface's octaves down to the finest the 2D draws (kProbeWavelength),
    // summed at the point (Cartographer::estimateSurface). Synchronous, not
    // memoized (owner, 2026-12-04: a placeholder; it runs inside the plan).
    double heightAt(double x, double y);
    static constexpr double kProbeWavelength = 16.0;  // 8-unit 2D blocks sample it twice
    // ---- Signals (versions.md v0.2.13 step d; v0.2.14 step c: leaves of
    // any rung).
    // The 3D at the point (x, y, z): the drawable leaf holding it.
    LeafAt leafAt(std::int64_t x, std::int64_t y, std::int64_t z) const;
    // Wants the leaf at that point made, for `why`, as of `now` (seconds):
    // added to the wanted set, or its time renewed. False, and nothing
    // wanted, unless it is Unmade, or if the set is full.
    bool want(std::int64_t x, std::int64_t y, std::int64_t z, Why why, double now);
    // Drops what no signal has named for kWantedExpiry (owner, 2026-12-04).
    void expireWanted(double now);
    std::size_t wantedCount() const { return wanted_.size(); }
    static constexpr double kWantedExpiry = 3.0;      // seconds (a placeholder)
    static constexpr std::size_t kMaxWanted = 256;    // a placeholder
    // Drawable leaves made so far, by what wanted them.
    const std::array<int, kWhyCount>& madeBy() const { return madeBy_; }
    // Drawable leaves made where the same leaf was made before (the claim
    // check: none while the viewpoint stays put).
    int remade() const { return remade_; }
    // A chunk column's top chunk (in chunks: z / 64), the finest estimate
    // made so far, if any.
    std::optional<std::int32_t> topChunk(std::int64_t x, std::int64_t y) const;

    // ---- Visitors.
    using Visitor = std::function<void(TerrainNodeId, const cartographer::NodeData&)>;
    void setVisitor(Visitor v) { visitor_ = std::move(v); }
    // Called for each node as it is evicted (merged away, or with its root),
    // before its id is freed for reuse.
    using EvictVisitor = std::function<void(TerrainNodeId)>;
    void setEvictVisitor(EvictVisitor v) { evicted_ = std::move(v); }

    // ---- Reading.
    const TerrainNode& node(TerrainNodeId id) const { return nodes_[id]; }
    const SiblingSet& siblings(SiblingSetId id) const { return sets_[id]; }
    // A made column root's data (its fields, top and bounds).
    const cartographer::NodeData& rootData(TerrainNodeId root) const;
    std::size_t liveNodes() const { return liveNodes_; }
    std::size_t liveSets() const { return liveSets_; }
    // The tree's own memory: the slabs and the roots' data.
    std::size_t bytes() const;
    std::size_t transientBytes() const { return transientBytes_; }
    std::size_t peakTransientBytes() const { return peakTransientBytes_; }
    // Data kept while building at most (beyond it, children start from the root).
    static constexpr std::size_t kTransientCap = std::size_t{128} << 20;

private:
    friend struct TerrainTestAccess;
    // A cube node's place and size.
    using Key = std::tuple<std::int64_t, std::int64_t, std::int64_t, int>;
    static Key key(const cartographer::NodeBox& b) { return {b.min.x, b.min.y, b.min.z, b.log2Size}; }
    TerrainNodeId allocNode();
    SiblingSetId allocSet();
    void freeNode(TerrainNodeId id);
    TerrainNodeId columnRootOver(const cartographer::NodeBox& b) const;  // the column root under a box
    cartographer::Result generate(const cartographer::Request& q, const cartographer::NodeData* root,
                                  const cartographer::NodeData* self = nullptr);
    // One request: a root by itself, or `mask` of a made node's children.
    void makeRoot(TerrainNodeId id, BuildStats& stats);
    void makeChildren(TerrainNodeId id, std::uint32_t mask, BuildStats& stats);
    void install(TerrainNodeId c, cartographer::NodeData& d, BuildStats& stats);
    void dropKept(TerrainNodeId id);
    void unmake(TerrainNodeId chunk);  // a retiring chunk back to a box
    // One step of each kind; false if there was nothing to do.
    bool step2D(BuildStats& stats);
    bool step3D(BuildStats& stats);
    // One request toward a leaf: its topmost unmade ancestor, or the next
    // sibling set down, masked to the children leading to it or to `wanted`.
    void makeToward(TerrainNodeId leaf, const std::vector<TerrainNodeId>& wanted, BuildStats& stats);

    cartographer::Cartographer cart_;
    cartographer::KeyDeriver deriver_;
    Visitor visitor_;
    EvictVisitor evicted_;
    WorldPos focus_{};
    Guesses guesses_;
    bool idle_ = false;
    bool retiring_ = false;  // something may be retiring (release has work)
    struct Wanted {
        Why why;
        double seen;  // when a signal last named it (seconds)
    };
    std::map<Key, Wanted> wanted_;
    std::array<int, kWhyCount> madeBy_{};
    std::set<Key> madeEver_;
    int remade_ = 0;

    std::vector<TerrainNode> nodes_;
    std::vector<SiblingSet> sets_;
    std::vector<TerrainNodeId> freeNodes_;
    std::vector<SiblingSetId> freeSets_;
    std::size_t liveNodes_ = 0, liveSets_ = 0;
    std::vector<TerrainNodeId> roots_, cubeRoots_;
    // Each made column root's data, by root node id.
    std::vector<std::pair<TerrainNodeId, cartographer::Result>> rootData_;
    // Made nodes' data kept for their children while building.
    std::unordered_map<TerrainNodeId, cartographer::NodeData> transient_;
    std::size_t transientBytes_ = 0, peakTransientBytes_ = 0;
    // The finest top-chunk estimate per chunk column, and the size of the
    // node it came from.
    struct Top {
        std::int32_t chunk;
        int log2;
    };
    std::map<std::pair<std::int64_t, std::int64_t>, Top> tops_;
};

// Test-only access (versions.md: called out in releases.md).
struct TerrainTestAccess {
    // Nodes holding composed fields or a Brick between builds: made column
    // roots, and nodes whose data is kept while building.
    static std::vector<TerrainNodeId> nodesHoldingData(const Terrain& t);
};
