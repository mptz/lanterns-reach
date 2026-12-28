#pragma once
// The Surveyor's builder (attic/surveyor-overhaul.md stage 4b): what
// the plan and the signals want made, as goal actors (versions.md v0.2.21;
// engine/goal-source), registered, ranked, run within budgets by the inline
// executor and installed; the wants' policy (caps, expiry, resolution
// after the plan's shape changes) and the made-by counts. The trees keep
// the state it reads and writes through their operations: the in-flight
// marks (opaque handles), the want slots, the install transition.
//
// Each request is a goal actor, the builder GoalSource's client: registered
// with the goal actor making its parent as its dependency, so a chain
// toward a leaf runs coarse to fine by the dependencies; its target marked
// in flight; its result installed, or dropped if the target changed or
// went (the surface extremes it found kept: they are still true).

#include <array>
#include <chrono>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "cartographer/cartographer.h"
#include "goal_source.h"
#include "node_meshes.h"
#include "slab.h"
#include "terrain_node_mesh.h"
#include "terrain_tree.h"

class TerrainSource;
class SurveyorDraw;
namespace occupancy {
struct Grid;
}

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
    double droppedMs = 0;       // the time their turns took: wasted work (v0.2.25 b)
    // Goal actors withdrawn before they ran (v0.2.22 b): by the plan (what
    // they lead to no longer wanted, or their target gone); and their
    // Pending dependents the cascade abandoned with them.
    int withdrawn = 0, abandoned = 0;
    // Results installed or dropped (v0.2.22 d), each one's time (the tree's
    // transition and the draw's install of its meshes), in microseconds.
    std::vector<std::uint32_t> installUs;
    double milliseconds = 0;    // in requests
    // Goal actors handed back by their cleanups and freed at the build's
    // start, and the time that took (v0.2.31 g: the hand-back's cost).
    int handedBack = 0;
    std::uint32_t handBackUs = 0;
    bool idle = false;          // nothing marked out is left to make
};

class TerrainBuilder;

// A Cartographer request as a goal actor (versions.md v0.2.21 b): a root by
// itself, a classified node meshed again, or `mask` of a node's children.
// Its turn generates and meshes (the pure half), reading nothing of the
// tree; the builder installs the result from its in-flight list.
struct TerrainRequest final : GoalActor {
    enum class Kind : std::uint8_t { Root, Mesh, Children };
    Kind kind = Kind::Root;
    NodeRef target;  // the root, the re-meshed node, or the children's parent
    std::uint32_t mask = 0;  // Children: which of the set's nodes (0: all)
    // Children: each node it makes, in order, by reference (v0.2.22 b): each
    // carries this goal actor's mark while it is out, and its result installs
    // only where every one is still alive and marked so.
    std::vector<NodeRef> made;
    cartographer::Request q;
    std::vector<bool> atRung;  // per node made, in order: meshed as a draw node (TerrainNode::atRungSize)
    bool sweep = false;        // made toward only the sweep's wanted
    int sweepChain = 0;        // which of the sweep's chains (0: none), so chains out are counted
    // Ranked when pulled by its distance from the focus (v0.2.22 a): the box
    // of the nearest wanted node it leads to (the 2D's in plan).
    cartographer::NodeBox rankBox;
    // Its data, readable once Completed.
    std::vector<cartographer::NodeData> data;
    std::vector<NodeMeshes> meshes;
    std::vector<std::shared_ptr<const occupancy::Grid>> occupancy;
    double ms = 0.0;  // the turn's time (or the fixed clock's cost)
    bool ran = false;  // its turn ran (readable once it is terminal)
    // What its turn meshes with, copied when it was made (stage 4c: nothing
    // its turn reads changes while it is out); none, not meshed.
    std::optional<NodeMeshInputs> meshInputs;
    TerrainBuilder* builder = nullptr;
    SlabHandle self;
    std::string describe() const override;

private:
    void runTurn(GoalTurn&) override;
};

class TerrainBuilder {
public:
    friend struct SurveyorTestAccess;  // tests: a pass and runs without the step (tests/)
    TerrainBuilder(Terrain& trees, TerrainSource& source) : t_(trees), source_(source) {
        // Ranked within a class by the distance to the focus, as it is when pulled.
        goals_.setRanking([this](const GoalActor& x) { return rankCost(static_cast<const TerrainRequest&>(x)); });
    }
    ~TerrainBuilder();  // withdraws and frees the goal actors still out
    TerrainBuilder(const TerrainBuilder&) = delete;
    TerrainBuilder& operator=(const TerrainBuilder&) = delete;

    // Nearest first, to here.
    void setFocus(const WorldPos& p) {
        focus_ = p;
        ClientTurn turn;  // the ranking's copy, read by pulls under GoalSource's mutex (v0.2.31)
        goals_.update(turn, [&] { rankFocus_ = p; });
    }
    // The output side (stage 4c): what meshing reads, the meshes to install,
    // and (octree step 5) whether held meshes can be installed again before
    // a classified node is meshed again (merged back, a downgrade's
    // replacement), so it is meshed without a request.
    void setDraw(SurveyorDraw* draw) { draw_ = draw; }  // the Surveyor's draw (stage 5a), if any
    // A fixed cost for every request, in place of the time it takes (--fixed-clock:
    // the build's budget then counts requests, so a run
    // makes the same nodes in the same frames whatever the machine's load);
    // with free-running workers each install costs kFixedInstallMs against
    // the install budget too, so it counts installs.
    void setFixedRequestMs(std::optional<double> ms) { fixedRequestMs_ = ms; }
    // Runnable goal actors pulled in a random order from `seed`, in place
    // of by class and distance (v0.2.22 acceptance 3: what the tree ends
    // with mustn't depend on the order; the 3D's share still applies).
    void setRandomOrder(std::uint64_t seed) {
        randomOrder_.emplace(seed);
        goals_.setRandomOrder(&*randomOrder_);
    }
    // Its goal actors pulled through the Dispenser (v0.2.23 b; started:
    // dispenser_lifecycle.h), its source registered under `parent`; until
    // then, the inline executor (tests).
    void useDispenser(DispenserNode parent = dispenser::kSystem);
    // Its goal source's counts (v0.2.25: telemetry, the goals tab).
    const GoalSource& goals() const { return goals_; }
    // Recording the world (v0.2.23 a): each node's data digest kept on it as
    // it is installed, and a box installed again with other data noted
    // (`dataConflicts`: a conflict inside the run). Before anything is made.
    void setRecording(bool on) { recording_ = on; }
    const std::vector<std::string>& dataConflicts() const { return dataConflicts_; }
    // Makes what is marked out: the 2D first (within `budgetMs` of
    // requests), then the 3D (within what is left, and `budget3DMs`). A
    // request is never cut short, so a call may overrun by one.
    // With free-running workers (v0.2.31 d) the build drives no pulls: it
    // registers what is wanted, and workers pull it on their own, the 2D
    // first by its class (the 3D's share has nothing left to do); with an
    // unlimited `budgetMs` it waits for the 2D to be made in full (startup),
    // as the call made it inline. Their results are installed by
    // installCompleted within the install budget.
    BuildStats build(double budgetMs = std::numeric_limits<double>::infinity(),
                     double budget3DMs = std::numeric_limits<double>::infinity());
    // Nothing in flight and nothing left to make (exact: stage 3f).
    bool idle() const;
    // Makes a drawable leaf of any rung (and the chain above it), now, with
    // no budget: tests and timing tools (v0.2.14 step b). False if a
    // certain ancestor leaves nothing to make.
    bool makeLeaf(TerrainNodeId leaf, BuildStats& stats);
    // Wants the node the plan means at that point made, for `why`, as of
    // `now` (seconds): added to the wanted set, or its time renewed (a
    // sweep's request another source names becomes that source's: the first
    // reason tags it otherwise). False, and nothing wanted, unless it is
    // Pending, or if the set is full (or the sweep's share of it).
    bool request(std::int64_t x, std::int64_t y, std::int64_t z, Why why, double now);
    // Drops what no signal has named for kRequestExpiry.
    void expireRequests(double now);
    static constexpr double kRequestExpiry = 3.0;      // seconds (a placeholder)
    static constexpr std::size_t kMaxMadeWaits = 4096;  // left undrained (tests), the oldest stay
    static constexpr std::size_t kMaxRequests = 256;    // a placeholder
    // At most maxSweepRequests of them the sweep's, so it can't crowd out
    // the signals' when the build is busy: kMaxSweepRequests (a placeholder),
    // or twice the chains it may have out if more (v0.2.36: a request for
    // every chain, with more workers).
    static constexpr std::size_t kMaxSweepRequests = 32;
    std::size_t maxSweepRequests() const { return std::max(kMaxSweepRequests, 2 * static_cast<std::size_t>(sweepLimit())); }
    // (v0.2.35) The sweep's requests fill spare workers: registered only
    // while nothing else is wanted, at most sweepLimit chains out (the pool's
    // workers less one, at least one; inline and lockstep one).
    int sweepLimit() const;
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

    // A node's data as it is installed, for tests and tools with no output
    // side (with one, the output's installMeshes is called instead).
    using Visitor = std::function<void(TerrainNodeId, const cartographer::NodeData&)>;
    void setVisitor(Visitor v) { visitor_ = std::move(v); }
    // Installs the goal actors' results that have completed, in the order
    // they were registered (parents first), or drops those whose target has
    // changed or gone; then frees the goal actors nothing Pending depends on
    // (v0.2.21 d). The step calls it first; the build before each choice.
    // With free-running workers (v0.2.31 d), within installBudgetMs (at
    // least one install); inline and lockstep, all of them.
    void installCompleted(BuildStats& stats);
    // The install budget a frame for every two pool workers (at least one
    // share; v0.2.36: more workers land more results; a placeholder until
    // measured with workers, v0.2.31 g; an install is 60 to 125 us), and an
    // install's cost on the fixed clock (eight a share).
    static constexpr double kInstallBudgetMs = 1.0;
    static constexpr double kFixedInstallMs = 0.125;
    double installBudgetMs() const;
    // Goal actors registered and not yet installed or dropped.
    std::size_t requestsOutstanding() const { return outstanding_.size(); }
    // Results completed and not yet installed (v0.2.31 g: the backlog the
    // install budget leaves).
    std::size_t awaitingInstall() const;
    // Whether a goal actor in flight is making the node (v0.2.22 a).
    bool beingMade(TerrainNodeId id) const { return makerOf(id).valid(); }
    // The goal actors' marks and list against the trees (Surveyor::validate).
    std::vector<std::string> validate() const;

private:
    friend struct TerrainRequest;
    using Key = Terrain::Key;
    static Key key(const cartographer::NodeBox& b) { return Terrain::key(b); }
    // Registering a request's goal actor (v0.2.21 b), its target marked in
    // flight, its dependency (if any) the goal actor making the target's
    // parent: a root by itself; a classified node at its rung's size meshed
    // again (a Node request for its Brick; v0.2.16 b4: merged back to its
    // draw size, or a downgrade's replacement while its children retire);
    // `mask` of a node's children (the node made, or being made). Each with
    // its class (Rank) and the box it is ranked by.
    SlabHandle registerRoot(TerrainNodeId id, SlabHandle dep, GoalPriority rank, const cartographer::NodeBox& rankBox);
    SlabHandle registerMesh(TerrainNodeId id, GoalPriority rank);
    SlabHandle registerChildren(TerrainNodeId id, std::uint32_t mask, SlabHandle dep, GoalPriority rank,
                                const cartographer::NodeBox& rankBox);
    // `fill` sets the rest of what its turn reads, before it is registered.
    SlabHandle registerRequest(TerrainRequest::Kind kind, TerrainNodeId target, SlabHandle dep, GoalPriority rank,
                               const cartographer::NodeBox& rankBox, const std::function<void(TerrainRequest&)>& fill);
    // The classes goal actors are pulled by (v0.2.22 a),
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
    // Withdrawal (v0.2.22 b): before each registration pass, every Pending
    // goal actor that leads to nothing wanted any more is withdrawn (its
    // target gone or its split changed; for the 3D, no wanted leaf at or
    // under what it makes; the cascade takes its Pending dependents).
    // `withdraw` withdraws one and settles what that abandoned (unmarked,
    // so the pass can register again).
    void withdrawUnwanted(const Candidates3D& found, BuildStats& stats);
    bool stillWanted(const TerrainRequest& g, const std::set<TerrainNodeId>& leadsTo, const std::set<TerrainNodeId>& wanted) const;
    void withdraw(TerrainRequest& g, BuildStats& stats);
    std::vector<std::pair<TerrainNodeId, std::uint32_t>> candidates2D() const;  // (node, mask): mask 0, a root
    bool sweepOnlyWant(TerrainNodeId id, const std::set<Key>& swapping) const;
    // Whether every node a children request makes is still alive and marked
    // by it (none merged away, reset or made by another since).
    bool childrenCurrent(const TerrainRequest& g) const;
    // The goal actor making a node, if one is in flight.
    SlabHandle makerOf(TerrainNodeId id) const;
    // Runs the best runnable goal actor (the inline executor), a cube
    // request only if `cube` allows; false if none is runnable (or allowed).
    bool runOne(BuildStats& stats, bool cube = true);
    // Free-running workers (v0.2.31 d): whether the build's source is pulled
    // by them; the build's call (registration, and at startup the wait for
    // the 2D); the frame thread waiting a moment for their results
    // (offline); installs within a budget; whether a goal actor out is the
    // sweep's (one chain of it out at a time, its cost charged as it lands)
    // or the 2D's.
    bool freeRunning() const;
    BuildStats buildFree(double budgetMs);
    BuildStats buildInline(double budgetMs, double budget3DMs);  // inline and lockstep: the build drives the pulls
    void awaitWorkers();
    void installWithin(BuildStats& stats, double budgetMs);
    int sweepChainsOut() const;  // its chains with goal actors not yet run
    bool columnsOut() const;
    // A completed result installed, or dropped if its target changed or went.
    void installResult(TerrainRequest& g, BuildStats& stats);
    void dropResult(TerrainRequest& g, BuildStats& stats);
    void unmark(const TerrainRequest& g);
    void deliver(TerrainNodeId id, cartographer::NodeData& d, NodeMeshes&& m);  // to the view (or the visitor)
    void retireFinished();
    void install(TerrainNodeId c, cartographer::NodeData& d, NodeMeshes&& m, std::shared_ptr<const occupancy::Grid> occ,
                 BuildStats& stats);
    // The registration pass (v0.2.22 a): everything the plan and the
    // signals want that has no goal actor yet is registered, the 2D's and
    // then the 3D's. True if it registered (or reinstalled) anything.
    bool registerWanted(BuildStats& stats);
    bool plan2D();
    bool plan3D(BuildStats& stats, Candidates3D found);
    // The chain toward a leaf, registered at once: its topmost unmade
    // ancestor's request, then each sibling set down, masked to the children
    // leading to it or to `wanted`, attaching to the goal actors already
    // making a node on the way. Stops (for a later pass) at a set already
    // in flight without the child it needs. True if it registered anything.
    // Each child is marked by the goal actor making it (v0.2.22 b), so a
    // chain needing a sibling no one is making registers its own request
    // for it at once, beside one already out for others of the set.
    bool makeToward(TerrainNodeId leaf, const std::vector<TerrainNodeId>& wanted, GoalPriority rank);
    void resolveRequests();  // the wants placed at the nodes the plan now has

    Terrain& t_;
    TerrainSource& source_;
    Visitor visitor_;
    SurveyorDraw* draw_ = nullptr;
    // The goal actors (v0.2.21): the source, their slab (the builder owns
    // them); those outstanding, registered and not yet installed or dropped
    // (Pending, Running, or Completed awaiting install), in registration
    // order (install scans it); and those finished, installed or dropped but
    // still a dependency of one not yet run.
    GoalSource goals_;
    Slab<TerrainRequest> requestGoals_;
    std::vector<SlabHandle> outstanding_;
    std::vector<SlabHandle> finished_;
    WorldPos focus_{};
    WorldPos rankFocus_{};  // focus_ as the ranking sees it: written only under GoalSource's mutex
    bool lastRunSweep_ = false;  // the last goal actor run was the sweep's
    bool lastRunCube_ = false;   // and a cube request (the 3D's share)
    std::vector<std::uint64_t> madeWaits_;  // takeMadeWaits
    std::optional<double> fixedRequestMs_;   // setFixedRequestMs
    std::optional<std::mt19937_64> randomOrder_;  // setRandomOrder
    bool dispenser_ = false;                      // useDispenser
    bool recording_ = false;
    std::vector<std::string> dataConflicts_;
    void recordData(TerrainNodeId id, const cartographer::NodeData& d);
    std::array<int, kWhyCount> madeBy_{};
    std::set<Key> swapping_;  // draw nodes wanted to complete a swap (Why::Swap)
    bool sweepStep_ = false;  // the last 3D step made toward only the sweep's wanted
    int sweepChain_ = 0;  // the last of the sweep's chains registered (TerrainRequest::sweepChain)
    std::set<Key> madeEver_;
    int remade_ = 0;
};
