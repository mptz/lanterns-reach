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
//         rungs' leaves; v0.2.14) that are eager or requested
//         (Terrain::request) or a swap's, eager first, then nearest; one request at a time, no separate
//         share for coarse ones. A wanted leaf's
//         unmade ancestors are made first, each sibling set's request
//         masked to the children leading to wanted leaves. The rest of the
//         octree stays boxes.
//   - A node is metadata only (box, kind, certainty, surface bounds, links).
//     Its data is handed to a visitor and dropped (a draw node keeps its
//     occupancy, for the sweep), a root's too (v0.2.16;
//     owner, 2026-12-11: nothing read a root's kept fields since each
//     request samples its own, v0.2.15 step f). No request needs another
//     node's data.
//   - Nodes live in a slab, each holding its children's ids (overhaul stage
//     2c: no sibling-set object). A node is never evicted while it has
//     children: merging evicts the deepest first.
//
//   - Each request is a goal actor (versions.md v0.2.21; engine/goal-source),
//     the tree GoalSource's client: registered by the build with the goal
//     actor making its parent as its dependency, so a chain toward a leaf
//     runs coarse to fine by its dependencies; meshed in its turn (the pure
//     half, terrain_node_mesh.h); installed from the in-flight list at the
//     start of the next update, its target checked by generation, or
//     dropped. One chain at a time: a target is chosen only when nothing is
//     runnable.
//
// Stand-ins (versions.md, Stand-ins in v0.2): goal actors run inline on the
// frame thread within a budget until the Dispenser (v0.2.23); the tree
// derives the keys the Cartographer asks for, as the server would.

#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "chunk_walk.h"
#include "cartographer/cartographer.h"
#include "coords.h"
#include "fatal.h"
#include "goal_source.h"
#include "node_meshes.h"
#include "occupancy.h"
#include "slab.h"

namespace occupancy {
struct Grid;
}

using TerrainNodeId = std::uint32_t;
inline constexpr TerrainNodeId kNoTerrainNode = std::numeric_limits<TerrainNodeId>::max();

// A stored id with its slot's generation (design/world-trees.md,
// "Decisions"; versions.md v0.2.21 e). Ids are reused at once, so an id kept
// across updates (a goal actor's target, an in-flight mark) is kept as a
// reference and checked with Terrain::alive before use.
struct NodeRef {
    TerrainNodeId id = kNoTerrainNode;
    std::uint32_t generation = 0;
    friend bool operator==(const NodeRef&, const NodeRef&) = default;
};

// The detail the Surveyor intends for a node (owner, 2026-12-04: the
// intended level of detail is part of a node's state). A cube node: Full, a
// chunk's 1-unit cells (and every node above the drawn ones); Coarse2/4/8, a coarse
// rung's leaf (v0.2.14); None, nothing 3D (a made node with None is
// retiring: the tree releases it). A column node: Full, or None when no
// longer wanted.
// Coarse16 (octree, unified nodes): a cube root (1,024) drawn whole, from the
// Brick it is sampled at (16-unit cells), until its children's detail is wanted.
enum class Detail : std::uint8_t { None, Full, Coarse2, Coarse4, Coarse8, Coarse16 };
inline bool isCoarse(Detail d) { return d == Detail::Coarse2 || d == Detail::Coarse4 || d == Detail::Coarse8 || d == Detail::Coarse16; }

// A node's children's ids: up to eight, in place (a cube node's octants, a
// column node's four), in the Cartographer's outputBoxes order (a cube's:
// octant order, x + 2y + 4z).
class ChildIds {
public:
    using value_type = TerrainNodeId;
    std::size_t size() const { return n_; }
    bool empty() const { return n_ == 0; }
    TerrainNodeId operator[](std::size_t k) const { return ids_[k]; }
    const TerrainNodeId* begin() const { return ids_.data(); }
    const TerrainNodeId* end() const { return ids_.data() + n_; }
    TerrainNodeId front() const { return ids_[0]; }
    TerrainNodeId back() const { return ids_[n_ - 1]; }
    void push_back(TerrainNodeId id) {
        FATAL_UNLESS(n_ < ids_.size(), "more than eight children");
        ids_[n_++] = id;
    }
    void clear() { n_ = 0; }
    const std::array<TerrainNodeId, 8>& octants() const {
        FATAL_UNLESS(n_ == 8, "octants of a set not of eight");
        return ids_;
    }
    operator std::vector<TerrainNodeId>() const { return {begin(), end()}; }

private:
    std::array<TerrainNodeId, 8> ids_{};
    std::uint8_t n_ = 0;
};

// The Surveyor's intent for a node (proposals/surveyor-overhaul.md stage
// 2a): wanted at a detail, perhaps eager and always fine, or retiring. Built
// only as one of the two, so a retiring node can't be eager or always fine
// (invariant 5: unrepresentable).
class Intent {
public:
    static Intent retiring() { return Intent(Detail::None, false, false); }
    static Intent wanted(Detail d, bool eager = false, bool alwaysFine = false) {
        FATAL_UNLESS(d != Detail::None, "invariant 5: wanted at detail None");
        return Intent(d, eager, alwaysFine);
    }
    Detail detail() const { return detail_; }
    bool eager() const { return eager_; }
    bool alwaysFine() const { return alwaysFine_; }

private:
    Intent(Detail d, bool eager, bool alwaysFine) : detail_(d), eager_(eager), alwaysFine_(alwaysFine) {}
    Detail detail_;
    bool eager_, alwaysFine_;
};

class Terrain;

// The trees' secondary indexes (proposals/surveyor-overhaul.md stage 2d):
// for each state the build acts on, the nodes in it now, kept by the tree's
// operations, so nothing walks the trees to find work. Each is a predicate
// over the node's own state (Terrain::inIndex); conditions on ancestors are
// checked by the reader. Unordered: the reader ranks.
//   Make3D: a cube leaf at its rung's size, wanted, not uniform, not made
//     and meshed (the build's 3D candidates: eager, requested or a swap's).
//   Replace3D: a split cube node at its rung's size, wanted, classified,
//     unmeshed, not uniform (a downgrade's replacement candidates).
//   Make2D: a column node, not a root, wanted, not classified (made by its
//     parent's children request).
//   OwesProbe (stage 2e): a cube leaf at its draw size, wanted, not eager,
//     not classified, underground (Terrain::stratumOf), and open to see-
//     through space through any part of a face (a neighbour across it, made
//     and not solid, or known empty: Terrain::exposed). Its inputs are its
//     neighbours' and the 2D's too, so an operation also notes the regions
//     it changed, re-evaluated when the outermost operation returns. The
//     viewer's part (within reach, nothing drawn over it) is the reader's.
//   Wanted (stage 3c): a node holding a want from a signal or the sweep
//     (whatever its detail: a want on a node retired since is dropped when
//     the wants are next resolved).
enum class TreeIndex : std::uint8_t { Make3D, Replace3D, Make2D, OwesProbe, Wanted };
inline constexpr std::size_t kTreeIndexes = 5;

enum class Why : std::uint8_t;
// A want (Terrain::request): why, when a signal last named it, the point it
// was asked for (the plan may split or merge the node that held it, so it
// is resolved again to the node the plan has there), when first asked.
struct TerrainWant {
    Why why;
    double seen;  // seconds
    std::array<std::int64_t, 3> point{};
    std::chrono::steady_clock::time_point first = std::chrono::steady_clock::now();
};

struct TerrainNode {
    cartographer::NodeBox box;
    // Its classification (design/terrain-states.md), held only once made
    // (stage 2a: what a node knows of its content exists only while it is
    // classified): its content, uniform by its own samples, relative to its
    // level (cube nodes, v0.2.15 step i), and proven where that holds at full
    // detail (the Cartographer's exact cases, or Terrain's exact surface
    // extremes under it), as one value, so a proven mixed node can't be
    // stored (invariant 2); the surface's range over its footprint as
    // sampled; a draw node's occupancy (octree step 6d: one bit per 2x2x2
    // block of its Brick, the sweep's line-of-sight; none for a node with no
    // Brick); and how far it has gone towards the screen: meshed (its data
    // went to the view at its draw size, so the view may hold meshes for
    // it), installed (the view's report: its meshes all installed at their
    // latest version), drawn. One ordered stage, held inside the made state,
    // so drawn => installed => meshed => classified can't be broken
    // (invariant 1). Unmade, the readers give the defaults (Mixed, unproven,
    // an empty surface, no occupancy).
    enum class Stage : std::uint8_t { Classified, Meshed, Installed, Drawn };
    bool classified() const { return made_.has_value(); }
    bool meshed() const { return made_ && made_->stage >= Stage::Meshed; }
    bool installed() const { return made_ && made_->stage >= Stage::Installed; }
    bool drawn() const { return made_ && made_->stage >= Stage::Drawn; }
    cartographer::Content content() const { return made_ ? contentOf(made_->cls) : cartographer::Content::Mixed; }
    bool proven() const { return made_ && made_->cls >= Cls::ProvenAir; }
    const cartographer::SurfaceBounds& surface() const { return made_ ? made_->surface : kNoSurface; }
    const std::shared_ptr<const occupancy::Grid>& occupancy() const { return made_ ? made_->occupancy : kNoOccupancy; }
    // The Surveyor's intent (cube nodes; a column node is Full, or None when
    // no longer wanted): its detail, whether it is eager (a priority: make it
    // first; today the chunks around the viewpoint's) and always fine
    // (octree; owner, 2026-12-12: its sub-cubes drawn fine at once, never
    // coarse first nor waiting to be seen; today the eager chunks).
    const Intent& intent() const { return intent_; }
    Detail detail() const { return intent_.detail(); }
    bool eager() const { return intent_.eager(); }
    bool alwaysFine() const { return intent_.alwaysFine(); }

private:
    friend class Terrain;
    friend struct TerrainNodeTestAccess;  // tests that set up a valid state the API reaches only live (tests/)
    enum class Cls : std::uint8_t { Mixed, Air, Water, Solid, ProvenAir, ProvenWater, ProvenSolid };
    static cartographer::Content contentOf(Cls c) {
        switch (c) {
            case Cls::Mixed: return cartographer::Content::Mixed;
            case Cls::Air: case Cls::ProvenAir: return cartographer::Content::Air;
            case Cls::Water: case Cls::ProvenWater: return cartographer::Content::Water;
            case Cls::Solid: case Cls::ProvenSolid: return cartographer::Content::Solid;
        }
        return cartographer::Content::Mixed;
    }
    // The one place content and proof meet (the Cartographer's result or
    // certify): a proven mixed node is refused here, where the data enters.
    static Cls clsOf(cartographer::Content c, bool proven) {
        FATAL_UNLESS(!proven || c != cartographer::Content::Mixed, "invariant 2: a proven node that isn't uniform");
        const auto base = static_cast<std::uint8_t>(c);  // Air 1, Water 2, Solid 3
        return proven ? static_cast<Cls>(base + 3) : static_cast<Cls>(base);
    }
    struct Made {
        Cls cls = Cls::Mixed;
        cartographer::SurfaceBounds surface;
        std::shared_ptr<const occupancy::Grid> occupancy;
        Stage stage = Stage::Classified;
    };
    inline static const cartographer::SurfaceBounds kNoSurface{};
    inline static const std::shared_ptr<const occupancy::Grid> kNoOccupancy{};
    // Transitions, the tree's (Terrain) only.
    void classify(cartographer::Content c, bool proven, const cartographer::SurfaceBounds& s) {
        const Stage keep = made_ ? made_->stage : Stage::Classified;  // made again (a re-mesh): what it reached stays
        std::shared_ptr<const occupancy::Grid> occ = made_ ? std::move(made_->occupancy) : nullptr;
        made_ = Made{clsOf(c, proven), s, std::move(occ), keep};
    }
    void certifyAs(cartographer::Content c) { made_->cls = clsOf(c, true); }
    void setOccupancy(std::shared_ptr<const occupancy::Grid> o) { made_->occupancy = std::move(o); }
    void setMeshed(bool meshed) {
        if (!meshed && !made_) return;  // not made: not meshed already
        FATAL_UNLESS(made_, "invariant 1: meshing a node not classified");
        if (meshed) made_->stage = std::max(made_->stage, Stage::Meshed);
        else {
            FATAL_UNLESS(made_->stage < Stage::Installed, "invariant 1: unmeshing a node still installed");
            made_->stage = Stage::Classified;
        }
    }
    void report(bool installed, bool drawn) {
        // Invariant 1 (v0.2.16 b8): drawn => installed => meshed => classified.
        FATAL_UNLESS(!drawn || installed, "invariant 1: drawn but not installed");
        FATAL_UNLESS(!installed || meshed(), "invariant 1: installed but not meshed");
        if (!made_ || made_->stage < Stage::Meshed) return;  // nothing installed or drawn: nothing to record
        made_->stage = drawn ? Stage::Drawn : installed ? Stage::Installed : Stage::Meshed;
    }
    void unclassify() {
        FATAL_UNLESS(!installed() && !drawn(), "invariant 1: a discarded node still reported installed or drawn (the view's evict visitor reports neither)");
        made_.reset();
    }
    std::optional<Made> made_;
    Intent intent_ = Intent::wanted(Detail::Full);
    // Its children, held whether or not it is split (stage 2c: in the node,
    // no sibling-set object): planned while `split_`; octants (carrying
    // sub-cube state: it was meshed) while `octants_`, live while it is
    // unsplit too. `splitGen_` moves on at each split and merge, so a request
    // out for one split's children is dropped after another.
    ChildIds kids_;
    // Its place in each secondary index (kNotIndexed: not in it).
    static constexpr std::uint32_t kNotIndexed = std::numeric_limits<std::uint32_t>::max();
    std::array<std::uint32_t, kTreeIndexes> indexPos_{kNotIndexed, kNotIndexed, kNotIndexed, kNotIndexed, kNotIndexed};
    // Its want, if a signal or the sweep wants it made (stage 3c: on the node).
    std::optional<TerrainWant> want_;
    bool split_ = false;
    bool octants_ = false;
    std::uint32_t splitGen_ = 0;
    inline static const ChildIds kNoChildren{};

public:
    // Made for no sighting (octree step 6e): only the sweep asked for it, so
    // no pixel has shown it. Its sub-cubes stand at probes until a seen sample
    // lands on them; a node made for a sample, a probe or a swap, or meshed
    // again as a replacement, installs at once. Not the opposite of `seen`,
    // which is about an octant node.
    bool unseen = false;
    // `seen` (on an octant node only): a seen sample landed on its sub-cube
    // since its parent was meshed (Terrain::reportSeen). Not the opposite of
    // `unseen`, which is about how a node was made.
    bool seen = false;
    TerrainNodeId parent = kNoTerrainNode;
    bool live = false;  // in the slab's use

    bool isRoot() const { return parent == kNoTerrainNode; }
    // Its children (half-size nodes of its kind), held in the node whether
    // or not the plan has split it (proposals/surveyor-overhaul.md stages 2b
    // and 2c, finishing the octree's unified nodes): a cube node's eight
    // octant nodes are made when it is meshed (Terrain::octantsOf) and are
    // its children when it splits; a column node's four exist only split.
    // "Split" is the plan's state of the node: the plan's walks see its
    // children only then.
    bool isLeaf() const { return !split_; }
    const ChildIds& children() const { return split_ ? kids_ : kNoChildren; }
    // The goal actor making some of its children, if one is in flight (v0.2.21).
    SlabHandle childrenInFlight;
    // Classified and uniform (air, water or solid) at its level: nothing to
    // draw there, but it still splits by distance.
    bool uniform() const { return classified() && content() != cartographer::Content::Mixed; }
    // Uniform at full detail too: nothing below it to make.
    bool certain() const { return uniform() && proven(); }
    // At its rung's size: a cube node whose size is the one its detail draws
    // as one mesh, a chunk at Full or a coarse node at its coarse detail
    // (the Surveyor sets a coarse detail only on a node of that size). A
    // draw node (design/terrain-states.md) is one not split further; one
    // still split is a downgrade's replacement, meshed while its children
    // retire (v0.2.16 b4).
    bool atRungSize() const {
        return box.kind == cartographer::NodeKind::Cube &&
               ((detail() == Detail::Full && box.log2Size == cartographer::kChunkLog2) || isCoarse(detail()));
    }
    bool atDrawSize() const { return isLeaf() && atRungSize(); }
    // Open sea at full detail (v0.2.14 step f; owner, 2026-12-05): an
    // unsplit cube node of water, drawn as a box of water so a ray through
    // deep sea absorbs down to the floor.
    bool waterBox() const {
        return box.kind == cartographer::NodeKind::Cube && uniform() && isLeaf() && content() == cartographer::Content::Water &&
               detail() == Detail::Full;
    }
    std::uint32_t generation = 0;  // its slot's: kept across reuse, moved on at each
    // The goal actor making it, if one is in flight (a root's, or a re-mesh's;
    // a child's is its set's): the tree's index to it, not its owner (v0.2.21).
    SlabHandle inFlight;
};

// A node's children, made by one request (or by several, masked, in 3D).

// What the plan wants at a point (v0.2.16 b7, design/terrain-states.md):
// the node the current plan means to draw there and its state, by intent
// and classification alone (nodes below it, retiring or made ahead, never
// change it): Drawn (meshed: drawn, or installing), Pending (not made, or
// classified without meshes), Empty (air or water at its level),
// NotRepresented (the plan stops above draw size there, nothing uniform
// above), NotPlanned (no wanted node holds it). (A certain solid chunk is
// Drawn: meshed like any node, its sub-cubes at probes until seen, octree
// step 6e.)
enum class PlannedAnswer : std::uint8_t { Drawn, Pending, Empty, NotRepresented, NotPlanned };
struct PlannedAt {
    PlannedAnswer answer = PlannedAnswer::NotPlanned;
    cartographer::NodeBox box{};              // the node that answers (none: NotPlanned outside every root)
    TerrainNodeId node = kNoTerrainNode;
};

// What wanted a drawable leaf made (versions.md v0.2.13): the Surveyor's eager
// marking (the 3×3×3 seed); Untagged, none (the claim check counts these:
// there should be none). A hole is found by a probe, a seen sample or the
// sweep.
// Swap: an upgrade's seen child (octree step 5);
// Probe: a seen probe's child (octree step 5).
// Sample2D, Sample3D (octree step 6a): a seen sample's point on the 2D in
// the 3D's reach; the first unmade cell on a seen 3D sample's ray, before
// its point.
// Sweep (octree step 6d): the first unmade cell on a background ray from the
// viewpoint, whatever the screen shows; built only when nothing else wants
// making (the lowest priority).
enum class Why : std::uint8_t { Eager, Swap, Probe, Sample2D, Sample3D, Sweep, Untagged };
inline constexpr std::size_t kWhyCount = 7;

// What a build call did.
struct BuildStats {
    struct BySize {
        int requests = 0;
        double milliseconds = 0;
    };
    std::map<int, BySize> bySize;  // requests by log2 of the (parent) node's size
    int requests = 0, columnRequests = 0, cubeRequests = 0;
    int nodesMade = 0, chunksMade = 0;
    int reinstalled = 0;        // meshed again from the view's held meshes (octree step 5), no request
    int dropped = 0;            // results whose target had changed or gone by their install (v0.2.21 d)
    double milliseconds = 0;    // in requests
    bool idle = false;          // nothing marked out is left to make
};

class Terrain;

// A Cartographer request as a goal actor (versions.md v0.2.21 b): a root by
// itself, a classified node meshed again, or `mask` of a node's children.
// Its turn generates and meshes (the pure half), reading nothing of the
// tree; the tree installs the result from its in-flight list.
struct TerrainRequest final : GoalActor {
    enum class Kind : std::uint8_t { Root, Mesh, Children };
    Kind kind = Kind::Root;
    NodeRef target;  // the root, the re-meshed node, or the children's parent
    std::uint32_t split = 0;  // Children: the parent's split they belong to (TerrainNode::splitGen_)
    std::uint32_t mask = 0;  // Children: which of the set's nodes (0: all)
    cartographer::Request q;
    std::vector<bool> atRung;  // per node made, in order: meshed as a draw node (TerrainNode::atRungSize)
    bool sweep = false;        // made toward only the sweep's wanted (charged to its credit)
    // Ranked when pulled by its distance from the focus (v0.2.22 a): the box
    // of the nearest wanted node it leads to (the 2D's in plan).
    cartographer::NodeBox rankBox;
    // Its data, readable once Completed.
    std::vector<cartographer::NodeData> data;
    std::vector<NodeMeshes> meshes;
    std::vector<std::shared_ptr<const occupancy::Grid>> occupancy;
    double ms = 0.0;  // the turn's time (or the fixed clock's cost)
    Terrain* terrain = nullptr;
    SlabHandle self;
    std::string describe() const override;

private:
    void runTurn(GoalTurn&) override;
};

class Terrain {
public:
    // `seed` is the world seed's string (ASCII); the tree holds the server's
    // key provider for it.
    explicit Terrain(const std::string& seed);
    ~Terrain();  // withdraws and frees the goal actors still out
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
    // children, is chunk-sized or is certain. The node's meshes stay held
    // (v0.2.16 b4); the view drops them later (reportUnmeshed).
    const ChildIds& addChildren(TerrainNodeId id);  // a meshed node's octant nodes become its children (octantsOf)
    // Evicts the node's descendants, deepest first. The node is a draw node
    // again, keeping its classification (v0.2.16 b4).
    void merge(TerrainNodeId id);
    // Proves a made, unproven uniform cube node air or water by the
    // surface's exact extremes, where they cover its footprint (the
    // Surveyor asks before deciding whether it splits).
    void certify(TerrainNodeId id);
    // The Surveyor's intent (TerrainNode::intent; overhaul stage 2c): a node
    // wanted at a detail, perhaps eager and always fine, its parent wanted
    // (invariant 4); or a cube node retired with its whole subtree (column
    // nodes don't retire: the Surveyor merges them at once).
    void want(TerrainNodeId id, Detail detail, bool eager = false, bool alwaysFine = false);
    void retire(TerrainNodeId id);
    // The view dropped a node's meshes (an upgrade done: its children
    // cover it; v0.2.16 b4): no longer meshed, still classified.
    void reportUnmeshed(TerrainNodeId id) {
        // Its seen octants stay: what was seen of it still was.
        if (id < nodes_.size() && nodes_[id].live) {
            const Op op(*this);
            nodes_[id].setMeshed(false);
            touch(id);
            dirty3D(id);
        }
    }
    // Whether a made drawable leaf (anything meshed) lies in the node's
    // subtree (the node included).
    bool anyLeafMade(TerrainNodeId id) const;

    // ---- Building (the tree's).
    // Nearest first, to here.
    void setFocus(const WorldPos& p) { focus_ = p; }
    // An upgrade's seen child (octree step 5, design/terrain-states.md; in
    // place of b6's candidates and the guesses): an unmade child, at its
    // draw size, of a split node still holding its meshes whose octant that
    // node reports seen (child k is octant k). The build makes these
    // (Why::Swap), and the held node waits for them alone.
    bool seenChild(TerrainNodeId child) const;
    // What a held node's swap waits for: an unmade draw node under it that
    // is eager or seen.
    bool swapWants(TerrainNodeId child) const { return nodes_[child].eager() || seenChild(child); }
    // (Octree step 5) Meshes kept off the GPU: before meshing a classified
    // node again (merged back, a downgrade's replacement), the build asks
    // this whether the view can reinstall what it holds; if so the node is
    // meshed without a request.
    void setReinstall(std::function<bool(TerrainNodeId)> reinstall) { reinstall_ = std::move(reinstall); }
    // A fixed cost for every request, in place of the time it takes (--fixed-clock:
    // the build's budget and the sweep's credit then count requests, so a run
    // makes the same nodes in the same frames whatever the machine's load).
    void setFixedRequestMs(std::optional<double> ms) { fixedRequestMs_ = ms; }
    // Makes what is marked out: the 2D first (within `budgetMs` of
    // requests), then the 3D (within what is left, and `budget3DMs`). A
    // request is never cut short, so a call may overrun by one.
    BuildStats build(double budgetMs = std::numeric_limits<double>::infinity(),
                     double budget3DMs = std::numeric_limits<double>::infinity());
    // Whether the last build left nothing to make.
    // Nothing in flight and nothing left to make (exact: stage 3f).
    bool idle() const;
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
    // surface's octaves down to the finest the 2D draws (kHeightWavelength),
    // summed at the point (Cartographer::estimateSurface). Synchronous, not
    // memoized (owner, 2026-12-04: a placeholder; it runs inside the plan).
    double heightAt(double x, double y);
    static constexpr double kHeightWavelength = 16.0;  // 8-unit 2D blocks sample it twice
    // ---- Signals (versions.md v0.2.13 step d; v0.2.14 step c: leaves of
    // any rung).
    // The 3D at the point (x, y, z), two questions (v0.2.16 b7): what the
    // plan wants there; and the node drawn there now, if any (the view's
    // reports: the plan's, a held parent, a replacement, a retiring node).
    PlannedAt plannedAt(std::int64_t x, std::int64_t y, std::int64_t z) const;
    TerrainNodeId drawnAt(std::int64_t x, std::int64_t y, std::int64_t z) const;
    // Along a view ray within `reach`, 64-unit cell by cell (chunk_walk.h):
    // the first cell the plan wants made (Pending), or the first certain
    // solid, and whether the ray was clear up to it: a cell keeps it clear
    // if the plan's answer there is Empty or Drawn, or something is drawn
    // there (the ray saw nothing in it); NotPlanned and NotRepresented with
    // nothing drawn are passed, the ray no longer clear.
    std::optional<WalkEnd> firstAlong(const WorldPos& from, const glm::dvec3& dir, double reach) const;
    // The same walk for a ray no pixel has seen past (the sweep's; octree
    // step 6d), node by node: an unmade node on the ray ends it (Want, at
    // the cell the ray entered it by); a made node with something drawn is
    // passed only where the ray has line-of-sight to its exit through its
    // occupancy (occupancy.h), else the walk ends there (Blocked); air and
    // water nodes are passed; a certain solid node ends it (Blocked). A drawn
    // node with no occupancy blocks. `clear` is whether the ray crossed
    // nothing unknown.
    std::optional<WalkEnd> firstVisibleAlong(const WorldPos& from, const glm::dvec3& dir, double reach) const;
    // Wants the node the plan means at that point made, for `why`, as of
    // `now` (seconds): added to the wanted set, or its time renewed (a
    // sweep's request another source names becomes that source's: the first
    // reason tags it otherwise). False, and nothing wanted, unless it is
    // Pending, or if the set is full (or the sweep's share of it).
    bool request(std::int64_t x, std::int64_t y, std::int64_t z, Why why, double now);
    // The view's report on a live node (v0.2.16 step b3): its meshes
    // installed, and whether it is drawn (TerrainNode::installed, drawn).
    void reportDraw(TerrainNodeId id, bool installed, bool drawn) {
        if (id >= nodes_.size() || !nodes_[id].live) return;
        nodes_[id].report(installed, drawn);  // invariant 1, checked there
    }
    // (Octree, unified nodes stage 1) A meshed cube node's 8 octant nodes,
    // made on the first call (box and index set, the node's own box halved), in
    // the Cartographer's child order (x, then y, then z: index x + 2y + 4z). They
    // live until the node is freed; the view keys its sub-cube state by them.
    const std::array<TerrainNodeId, 8>& octantsOf(TerrainNodeId id);
    // The same, or null if none were made.
    const std::array<TerrainNodeId, 8>* octantsIfAny(TerrainNodeId id) const {
        return nodes_[id].octants_ ? &nodes_[id].kids_.octants() : nullptr;
    }
    // Whether a node is its parent's octant node (its parent's children carry
    // sub-cube state), and which (x + 2y + 4z, from its box).
    bool isOctant(TerrainNodeId id) const {
        const TerrainNode& n = nodes_[id];
        return !n.isRoot() && n.box.kind == cartographer::NodeKind::Cube && nodes_[n.parent].octants_;
    }
    int octantIndexOf(TerrainNodeId id) const {
        const cartographer::NodeBox& b = nodes_[id].box;
        const cartographer::NodeBox& p = nodes_[nodes_[id].parent].box;
        return (b.min.x != p.min.x ? 1 : 0) + (b.min.y != p.min.y ? 2 : 0) + (b.min.z != p.min.z ? 4 : 0);
    }
    // The node's seen octants as a mask (bit x + 2y + 4z).
    std::uint8_t seenOctants(TerrainNodeId id) const {
        std::uint8_t mask = 0;
        if (const auto* o = octantsIfAny(id))
            for (std::size_t k = 0; k < 8; ++k) mask = static_cast<std::uint8_t>(mask | (nodes_[(*o)[k]].seen ? 1u << k : 0u));
        return mask;
    }
    // The view's report that a seen sample landed on an octant's sub-cube
    // (invariant 15: only on a meshed cube node: at its rung's size, or held).
    void reportSeen(TerrainNodeId octant) {
        if (octant >= nodes_.size() || !nodes_[octant].live) return;
        FATAL_UNLESS(isOctant(octant) && nodes_[nodes_[octant].parent].meshed() &&
                         nodes_[nodes_[octant].parent].box.kind == cartographer::NodeKind::Cube,
                     "invariant 15: a seen octant on a node not a meshed cube node");
        nodes_[octant].seen = true;
    }
    // Nothing of the node seen (its data gone, or nothing of it to draw), or
    // only its octants in `keep` still seen (meshed anew: an octant with
    // nothing to draw can't have been seen; invariant 15).
    // An octant node seen if any of it was: before its own
    // octants go (its data discarded, or merged back into its parent), what was
    // seen of it counts for its parent's octant.
    void foldSeen(TerrainNodeId id) {
        if (isOctant(id) && seenOctants(id) != 0) nodes_[id].seen = true;
    }
    void clearSeen(TerrainNodeId id, std::uint8_t keep = 0) {
        if (const auto* o = octantsIfAny(id))
            for (std::size_t k = 0; k < 8; ++k)
                if ((keep >> k & 1u) == 0) nodes_[(*o)[k]].seen = false;
    }
    // The trees' invariants over every node (design/terrain-states.md; the
    // costly ones, and the cheap ones again): what is broken, each as a
    // line naming the invariant and the node. Tests and dev views call it.
    std::vector<std::string> validate() const;
    // Drops what no signal has named for kRequestExpiry (owner, 2026-12-04).
    void expireRequests(double now);
    std::size_t requestCount() const { return indexes_[static_cast<std::size_t>(TreeIndex::Wanted)].size() + orphanWants_.size(); }
    static constexpr double kRequestExpiry = 3.0;      // seconds (a placeholder)
    static constexpr std::size_t kMaxMadeWaits = 4096;  // left undrained (tests), the oldest stay
    static constexpr std::size_t kMaxRequests = 256;    // a placeholder
    // At most this many of them the sweep's (a placeholder), so it can't
    // crowd out the signals' when the build is busy.
    static constexpr std::size_t kMaxSweepRequests = 32;
    // The sweep's requests are built against a credit of milliseconds: each
    // one's time charged to it, it accrues from the caller (the view, at a
    // share of each frame), and a sweep node is made only while it isn't
    // owing. A request is 20 to 180 ms on the frame thread, so unthrottled
    // the sweep stutters the frames. Capped, so idle time doesn't bank a burst.
    static constexpr double kSweepCreditMax = 50.0;
    void accrueSweepCredit(double ms) { sweepCredit_ = std::min(sweepCredit_ + ms, kSweepCreditMax); }
    double sweepCredit() const { return sweepCredit_; }
    // Drawable leaves made so far, by what wanted them.
    const std::array<int, kWhyCount>& madeBy() const { return madeBy_; }
    // Drawable leaves made where the same leaf was made before (the claim
    // check: none while the viewpoint stays put).
    int remade() const { return remade_; }
    // The wait of each drawable leaf made for a request (signal or sweep), from
    // the request first made to the leaf made, in microseconds; handed over
    // and cleared (telemetry: terrain.request_to_made_us). Eager and swap
    // makes have no request. A request that expired and was asked again
    // counts from the later ask.
    std::vector<std::uint64_t> takeMadeWaits() { return std::exchange(madeWaits_, {}); }

    // ---- Visitors.
    using Visitor = std::function<void(TerrainNodeId, const cartographer::NodeData&)>;
    void setVisitor(Visitor v) { visitor_ = std::move(v); }
    // The view's pair (v0.2.21 c): the pure half, run in a goal actor's turn
    // for each node made (`atRung`: meshed as a draw node), and the install
    // half, given those meshes at install. With them set, `visitor_` isn't
    // called.
    using Mesher = std::function<NodeMeshes(const cartographer::NodeData&, bool atRung)>;
    using MeshVisitor = std::function<void(TerrainNodeId, const cartographer::NodeData&, NodeMeshes&&)>;
    void setMesher(Mesher m, MeshVisitor v) {
        mesher_ = std::move(m);
        meshVisitor_ = std::move(v);
    }
    // Installs the goal actors' results that have completed, in the order
    // they were registered (parents first), or drops those whose target has
    // changed or gone; then frees the goal actors nothing Pending depends on
    // (v0.2.21 d). The view calls it at the start of each update; the build
    // before each choice.
    void installCompleted(BuildStats& stats);
    std::size_t requestsInFlight() const { return inFlight_.size(); }
    // Whether a goal actor in flight is making the node (v0.2.22 a).
    bool beingMade(TerrainNodeId id) const { return makerOf(id).valid(); }
    // The mosaic's digest (versions.md v0.2.21 g; owner, 2026-12-20: a check
    // on demand, never computed in play): every live node of both trees in
    // box order (no ids, which depend on the order things were made), with
    // its kind, box, intent, classification, surface and whether it is a
    // leaf, an octant, meshed and drawn.
    std::uint64_t mosaicDigest() const;
    // Called for each node as it is evicted (merged away, or with its root),
    // before its id is freed for reuse.
    using EvictVisitor = std::function<void(TerrainNodeId)>;
    void setEvictVisitor(EvictVisitor v) { evicted_ = std::move(v); }

    // ---- Reading.
    const TerrainNode& node(TerrainNodeId id) const { return nodes_[id]; }
    // References for ids kept across updates, and whether they still name
    // the same live node or set (a freed, reused or reset slot fails).
    NodeRef ref(TerrainNodeId id) const { return {id, nodes_[id].generation}; }
    bool alive(NodeRef r) const {
        return r.id < nodes_.size() && nodes_[r.id].live && nodes_[r.id].generation == r.generation;
    }
    std::size_t liveNodes() const { return liveNodes_; }
    std::size_t nodeSlots() const { return nodes_.size(); }  // node ids are below this (tests' walks over every node)
    std::size_t splitNodes() const { return splitNodes_; }  // nodes split by the plan (each with its children)
    // A secondary index's members (TreeIndex; tests, the build and the view),
    // and whether a node is one.
    const std::vector<TerrainNodeId>& indexed(TreeIndex k) const { return indexes_[static_cast<std::size_t>(k)]; }
    bool isIndexed(TreeIndex k, TerrainNodeId id) const {
        return id < nodes_.size() && nodes_[id].indexPos_[static_cast<std::size_t>(k)] != TerrainNode::kNotIndexed;
    }
    // The cube leaves meeting a node's box widened by a unit (its face
    // neighbours, and the leaves under it), the node itself excepted.
    std::vector<TerrainNodeId> leavesAround(TerrainNodeId id) const;
    // The tree's own memory: its slabs.
    std::size_t bytes() const;
    // The Cartographer it asks (the F1 terrain tab: its key cache).
    const cartographer::Cartographer& cartographer() const { return cart_; }

private:
    // A cube node's place and size.
    using Key = std::tuple<std::int64_t, std::int64_t, std::int64_t, int>;
    static Key key(const cartographer::NodeBox& b) { return {b.min.x, b.min.y, b.min.z, b.log2Size}; }
    TerrainNodeId allocNode();
    void freeNode(TerrainNodeId id);
    void unadopt(TerrainNodeId id);  // a leaf octant node, evicted and reset, not freed (merge)
    void freeOctants(TerrainNodeId id);      // a leaf's octant nodes freed (freeNode, unadopt)
    void resetOctantNode(TerrainNodeId id);  // fresh but for its box, parent, octant identity and seen flag
    TerrainNodeId columnRootOver(const cartographer::NodeBox& b) const;  // the column root under a box
public:
    // The finest classified column node whose footprint holds the box (none: no
    // column root over it is classified yet), for the 2D's surface bounds over
    // the box's footprint, as sampled at that node's spacing (octree step 6e).
    TerrainNodeId columnOver(const cartographer::NodeBox& b) const;
    // Where a cube box lies against the 2D's surface (proposals/surveyor-
    // overhaul.md, owner 2026-12-21), from the finest classified column node
    // over its footprint, its sampled bounds widened by kStratumPadSpacings
    // of that node's sample spacing: Underground, wholly below the lowest
    // sample and so not intersecting the surface; Sky, wholly above the
    // highest and not intersecting it; Surface, otherwise, including when no
    // column node over it is classified yet (it may intersect).
    enum class Stratum : std::uint8_t { Underground, Surface, Sky };
    static constexpr double kStratumPadSpacings = 3.0;  // the skirt data's undersampling reached 2.6 (the probe rule's margin)
    Stratum stratumOf(const cartographer::NodeBox& b) const;
    // Whether a cube box is open to see-through space through any part of a
    // face: a point just outside each of its faces' 64-unit cells lies in a
    // node made and not solid, or known empty (plannedAt). Stage 1 found
    // the face centres alone miss most holes.
    bool exposed(const cartographer::NodeBox& b) const;
private:
    friend struct TerrainRequest;
    cartographer::Result generate(const cartographer::Request& q);
    // Registering a request's goal actor (v0.2.21 b), its target marked in
    // flight, its dependency (if any) the goal actor making the target's
    // parent: a root by itself; a classified node at its rung's size meshed
    // again (a Node request for its Brick; v0.2.16 b4: merged back to its
    // draw size, or a downgrade's replacement while its children retire);
    // `mask` of a node's children (the node made, or being made).
    // Each with its class (Rank) and the box it is ranked by.
    SlabHandle registerRoot(TerrainNodeId id, SlabHandle dep, GoalPriority rank, const cartographer::NodeBox& rankBox);
    SlabHandle registerMesh(TerrainNodeId id, GoalPriority rank);
    SlabHandle registerChildren(TerrainNodeId id, std::uint32_t mask, SlabHandle dep, GoalPriority rank,
                                const cartographer::NodeBox& rankBox);
    SlabHandle registerRequest(TerrainRequest::Kind kind, TerrainNodeId target, SlabHandle dep, GoalPriority rank,
                               const cartographer::NodeBox& rankBox);
    // The classes goal actors are pulled by (v0.2.22 a, owner 2026-12-20),
    // highest first; within one, the nearest. A dependency ranks as its
    // dependents (GoalSource: no inversion).
    struct Rank {
        static constexpr GoalPriority k2D = 3;      // every column request
        static constexpr GoalPriority kEager = 2;   // the Surveyor's must-load
        static constexpr GoalPriority kSignal = 1;  // samples, probes, swaps, a downgrade's replacement
        static constexpr GoalPriority kSweep = 0;
    };
    double rankCost(const TerrainRequest& g) const;
    // The build's candidates (stage 3f: one finder for the build and idle()).
    struct Candidates3D {
        std::vector<TerrainNodeId> wanted;
        std::set<Key> swapping;  // the swap's wants among them
    };
    Candidates3D candidates3D() const;
    std::vector<std::pair<TerrainNodeId, std::uint32_t>> candidates2D() const;  // (node, mask): mask 0, a root
    const TerrainWant* wantAt(TerrainNodeId id) const;  // its want, or an orphan's for its box
    bool sweepOnlyWant(TerrainNodeId id, const std::set<Key>& swapping) const;
    // Whether a children request's parent is still split by its split.
    bool splitAlive(const TerrainRequest& g) const;
    // The secondary indexes (TreeIndex): a node's predicate for each, and
    // `touch`, which brings its memberships up to date; every operation that
    // changes a predicate's inputs touches the nodes it changed. `unindex`
    // takes a node out of all (before its record is reset).
    bool inIndex(TreeIndex k, const TerrainNode& n) const;
    void touch(TerrainNodeId id);
    void unindex(TerrainNodeId id);
    std::array<std::vector<TerrainNodeId>, kTreeIndexes> indexes_;
    // The regions an operation changed, for the indexes that read a node's
    // surroundings (OwesProbe): a cube node's box widened by a unit (the
    // leaves whose face neighbours it is), a column node's footprint (the
    // cube leaves whose stratum it decides). Re-evaluated once, when the
    // outermost operation returns (`Op`): the indexes hold at every return.
    struct Region {
        std::int64_t min[3], max[3];  // half-open
    };
    std::vector<Region> dirty_;
    int opDepth_ = 0;
    struct Op {
        Terrain& t;
        explicit Op(Terrain& terrain) : t(terrain) { ++t.opDepth_; }
        ~Op() {
            if (--t.opDepth_ == 0) t.settle();
        }
        Op(const Op&) = delete;
        Op& operator=(const Op&) = delete;
    };
    void dirty3D(TerrainNodeId id);
    void dirtyColumn(TerrainNodeId id);
    void settle();
    template <typename F>
    void forLeavesIn(const Region& r, F&& f) const;
    // The goal actor making a node, if one is in flight.
    SlabHandle makerOf(TerrainNodeId id) const;
    // Runs the best runnable goal actor (the inline executor), a cube
    // request only if `cube` allows; false if none is runnable (or allowed).
    bool runOne(BuildStats& stats, bool cube = true);
    // A completed result installed, or dropped if its target changed or went.
    void installResult(TerrainRequest& g, BuildStats& stats);
    void dropResult(TerrainRequest& g, BuildStats& stats);
    void unmark(const TerrainRequest& g);
    void deliver(TerrainNodeId id, cartographer::NodeData& d, NodeMeshes&& m);  // to the view (or the visitor)
    bool lastRunSweep_ = false;  // the last goal actor run was the sweep's
    bool lastRunCube_ = false;   // and a cube request (the 3D's share)
    void retireSettled();
    void install(TerrainNodeId c, cartographer::NodeData& d, NodeMeshes&& m, std::shared_ptr<const occupancy::Grid> occ,
                 BuildStats& stats);
    void discard(TerrainNodeId chunk);  // a retiring chunk back to a box
    void meshAsWaterBox(TerrainNodeId id);  // a certain-water leaf counts as meshed (invariant 1)
    // The registration pass (v0.2.22 a): everything the plan and the
    // signals want that has no goal actor yet is registered, the 2D's and
    // then the 3D's. True if it registered (or reinstalled) anything.
    bool registerWanted(BuildStats& stats);
    bool plan2D();
    bool plan3D(BuildStats& stats);
    // The chain toward a leaf, registered at once: its topmost unmade
    // ancestor's request, then each sibling set down, masked to the children
    // leading to it or to `wanted`, attaching to the goal actors already
    // making a node on the way. Stops (for a later pass) at a set already
    // in flight without the child it needs. True if it registered anything.
    bool makeToward(TerrainNodeId leaf, const std::vector<TerrainNodeId>& wanted, GoalPriority rank);

    // The surface's exact extremes (v0.2.15 step i): from chunk-sized nodes
    // sampled at full detail, per footprint, level ℓ holding 2^(6 + ℓ)
    // squares, a square's once its four quarters' are known. A cube box
    // wholly above the maximum over its footprint is certainly air (or
    // water, below sea level): nothing is solid above the surface
    // (terra::kNothingSolidAboveSurface). Kept as the viewpoint moves on
    // (two floats a square).
    struct Square {
        std::int64_t x, y;
        bool operator==(const Square&) const = default;
    };
    struct SquareHash {
        std::size_t operator()(const Square& s) const;
    };
    struct Extremes {
        double lo, hi;
    };
    static constexpr int kExtremeLevels = cartographer::kCubeCeilingLog2 - cartographer::kChunkLog2 + 1;
    std::array<std::unordered_map<Square, Extremes, SquareHash>, kExtremeLevels> extremes_;
    void recordExtremes(const cartographer::NodeBox& b, const cartographer::SurfaceBounds& s);

    cartographer::Cartographer cart_;
    cartographer::KeyDeriver deriver_;
    Visitor visitor_;
    Mesher mesher_;
    MeshVisitor meshVisitor_;
    EvictVisitor evicted_;
    // The goal actors (v0.2.21): the source, their slab (the tree owns
    // them), those in flight in registration order (install scans it), and
    // those installed or dropped but still a dependency of one not yet run.
    GoalSource goals_;
    Slab<TerrainRequest> requestGoals_;
    std::vector<SlabHandle> inFlight_;
    std::vector<SlabHandle> settled_;
    BuildStats landed_;  // installs between builds, counted into the next
    WorldPos focus_{};
    bool retiring_ = false;  // something may be retiring (release has work)
    // A want, by the node the plan had at its point when asked (the key) and
    // the point itself: the plan may split or merge that node, so the build
    // asks again which node holds the point (resolveRequests).
    // Wants whose node was freed or reset (a merge, a split), by its box,
    // until the next resolution places them (resolveRequests); a want for a
    // box is on the plan's node with that box or here, never both.
    std::map<Key, TerrainWant> orphanWants_;
    // The want for a node (adopting an orphan of its box), or none.
    TerrainWant* wantFor(TerrainNodeId id);
    void setWant(TerrainNodeId id, std::optional<TerrainWant> w);
    void orphanWant(TerrainNodeId id);  // before a node is freed or reset
    std::vector<std::uint64_t> madeWaits_;  // takeMadeWaits
    std::optional<double> fixedRequestMs_;   // setFixedRequestMs
    bool requestsStale_ = false;  // the plan's shape changed since they were resolved
    void resolveRequests();
    std::array<int, kWhyCount> madeBy_{};
    std::set<Key> swapping_;  // draw nodes wanted to complete a swap (Why::Swap)
    bool sweepStep_ = false;  // the last 3D step made toward only the sweep's wanted
    double sweepCredit_ = 0.0;  // milliseconds
    std::function<bool(TerrainNodeId)> reinstall_;
    std::set<Key> madeEver_;
    int remade_ = 0;

    // A deque: a node's address holds when others are made (an octant's, while
    // a build holds a reference to the node it is making).
    std::deque<TerrainNode> nodes_;
    std::vector<TerrainNodeId> freeNodes_;
    std::size_t liveNodes_ = 0, splitNodes_ = 0;
    std::vector<TerrainNodeId> roots_, cubeRoots_;
};

