#pragma once
// The Surveyor (world/surveyor; versions.md v0.2.12, "Two trees"; owner,
// 2026-12-04): the World's planner, the only part that knows where the
// viewpoint is. It marks out what the trees (terrain_tree.h) should hold,
// as structure only: roots and children added as boxes, nodes merged away,
// from the viewpoint and the tree's metadata alone, with no noise. The tree
// builds what it marks out; the Cartographer knows nothing of viewpoints.
//
// The rules (placeholders where marked):
//   - Distance, for column nodes: from the viewpoint to the node's square
//     at z = 0 (owner, 2026-11-29 and 2026-12-04), so the quadtree depends
//     on the viewpoint alone, never on generated heights. Ground far above
//     z = 0 gets coarser 2D than its true distance asks (accepted).
//   - Column roots: those nearer than the view radius (2¹⁷): at most 3×3,
//     none at all from more than 2¹⁷ up. Column nodes beyond the radius
//     are not drawn (RenderItems), so the far edge is round.
//   - The quadtree, 2D everywhere: a column node splits while its spacing
//     (its size / 64) is more than the spacing allowed at its nearest
//     point, but never finer than the 2D's cap. Within the rungs
//     (render/terrain): 1 unit within the 1-unit band, 2 within the 2-unit
//     band, 4 within the handover; beyond it, the level rule d / K. The cap, with 3D on:
//     the spacing allowed at the handover (about 8: 512-unit nodes), the
//     edge of the 3D region once coarse 3D reaches it. Until then, the 2D
//     between the 1-unit band and the handover is coarser than its rungs
//     (owner, 2026-12-04).
//   - Neighbouring column nodes differ by at most one level (2:1 balance).
//   - Distance, for column nodes' detail (v0.2.14; owner, 2026-12-04): to
//     the node's square at the ground's height at its centre (a probe,
//     TerrainSource::heightAt). The view radius (inView2D) stays at z = 0.
//   - The octree, geometric, by node centres (owner, 2026-12-04): cube
//     roots of 2^cubeRootLog2 whose centres are within reach3D; a cube node
//     splits while its centre is within its children's fine reach in the band
//     of its own cell size (SurveyorRules::rungBand, splitLead; octree, unified
//     nodes stage 4); a leaf's detail is its size's rung (64 Full, 128 Coarse2,
//     256 Coarse4, 512 Coarse8, a root drawn whole Coarse16). Every cube
//     node is planned by distance alike; its leaves are made only where
//     something asks (the eager chunks, the seen samples, the probes, the sweep).
//     Where the 2D and the 3D both draw, the stencil keeps the 2D off the
//     3D's pixels (octree step 6a), so nothing here divides the ground
//     between them.
//   - A made node that is certain (air, water, solid) gets no children.
//   - Intent, not teardown (owner, 2026-12-04): each cube node's intended
//     detail (TerrainNode::detail) is its size's rung (Full, Coarse2 ... Coarse16)
//     while it meets the sphere (kept to its radius × (1 + hysteresis)), else None; a node no longer wanted is
//     merged at once only if no chunk under it is made, else marked None
//     (retiring) for the tree to release once nothing under it is drawn.
//     Coming back into range restores the rung with nothing remade.
//   - Eager (owner, 2026-12-04: what must be loaded as soon as possible is
//     the Surveyor's to say): the 3×3×3 chunks around the viewpoint's,
//     recomputed each plan; the tree makes them first and never releases
//     them.
//
// Stand-ins (versions.md): one viewpoint until v0.2.14.

#include <array>
#include <cstdint>
#include <limits>
#include <numbers>
#include <optional>

#include <glm/vec3.hpp>
#include <string>
#include <utility>
#include <vector>

#include "coords.h"
#include "far_tolerance.h"
#include "terrain_build.h"
#include "terrain_source.h"
#include "terrain_tree.h"

struct SurveyorRules {
    double levelK = 128.0;      // the level rule's d / K (owner, 2026-12-05: 128, a power of two, from world/octave-pyramid's 125 λ)
    // From the handover on, d / levelKFar (octree step 6b; owner,
    // 2026-12-12: the 2D's 8-to-16 step aligned with the 3D's, at the
    // Coarse8 band's fine reach, 1,448 (√2 × 1,024), then the same angular
    // density on out: 16 to 2,896, 32 to 5,793, ...; so 1,448 / 16 = 64√2.
    // Within the handover the cap is kept at handover / levelK; scenarios'
    // terrain.levelKFar).
    double levelKFar = 64.0 * std::numbers::sqrt2;
    far_tolerance::LevelRule levelRule() const { return {levelK, levelKFar, handover}; }
    // The rungs (octree, unified nodes stage 4b; owner, 2026-12-17: one input,
    // exact): the band of cell size c (1, 2, 4, 8, 16 units) reaches
    // rungRadius × c, so 256, 512, 1,024, 2,048, 4,096 at the default, and a
    // node splits within its children's band's fine reach (splitLead). The 3D's
    // own reach is reach3D: cube roots whose centres are within it are wanted.
    // The handover is the 2D's: where its level rule changes, its cap spacing,
    // and the sweep's and frontier probes' reach (1,024, the 4-unit band's edge
    // at the defaults, but set on its own).
    double rungRadius = 256.0;
    double handover = 1024.0;
    double reach3D = 2048.0;
    // The band of cell size 2^cellLog2 (0 to 4): its outer radius.
    double rungBand(int cellLog2) const { return rungRadius * static_cast<double>(std::int64_t{1} << cellLog2); }
    bool threeD = true;         // false: the quadtree alone, uncapped
    // The octree's roots: 1,024 (placeholder). A constant: the plan's radii and
    // leaf details are written for roots of this size (a root of 2^11 or more
    // would get no radius and no detail).
    static constexpr int cubeRootLog2 = 10;
    static_assert(cubeRootLog2 == cartographer::kChunkLog2 + 4, "the rungs and Coarse16 assume roots of 1,024");
    // Hysteresis (v0.2.16 step a): a node that split stays split until the
    // viewpoint is (1 + hysteresis) times the distance it split at: cube
    // nodes at each rung's radius, cube roots at reach3D, column nodes under
    // the level rule (and its early stop). So
    // a viewer moving back and forth across a boundary doesn't swap meshes
    // each time. The plan then depends on what is split, not on the
    // viewpoint alone.
    double hysteresis = 0.125;  // a placeholder, to tune by eye on walk.json
    // Far surfaces' tolerance (far_tolerance.h; v0.2.15 step d), in pixels
    // at the reference screen: where the 2D beyond the 8-unit rung stops
    // splitting, and how far its triangles may stray. Read as nodes are
    // made, so set before the terrain is built (terrain.farPixels).
    double farPixels = 4.0;  // owner, 2026-12-05: as good as 2 to the eye, fullscreen, in half the memory
    // Column nodes with a spacing above this are far surfaces, the rest
    // blocks (far_tolerance.h; terrain.blockSpacingMax): 4, triangles from
    // the handover (owner, 2026-12-05); 8, blocks to the 8-unit rung. Read
    // as nodes are made.
    std::int64_t blockSpacingMax = kBlockSpacingMax;
    // Coarsening (octree step 5b; design/terrain-states.md, "Sub-cubes"). A
    // 3D leaf's band runs from half its rung's radius r to r; beyond
    // fineReach × r/2 from the viewpoint its sub-cubes are coarse, seen or
    // not (owner, 2026-12-12: √2, the band's midpoint in on-screen size;
    // terrain.fineReach). And a fine sub-cube unseen for its timeout goes
    // coarse: coarsenAfter seconds, doubled (to coarsenAfterMax) each time
    // it is seen again within twice its timeout of coarsening.
    double fineReach = std::numbers::sqrt2;
    // Splitting (octree, unified nodes stage 4): a draw-size node (128 to 512)
    // splits when its children's fine meshes are wanted. Its children's coarse
    // meshes equal its own fine ones, so that is within the children's fine reach,
    // fineReach / 2 of its size's radius, plus a lead as a fraction of that
    // (splitLead: the distance the viewer moves while the children are made, so
    // their detail arrives as it is wanted; 12.5% is a placeholder (owner, 2026-12-17), to become the
    // distance moved in a fixed time at the movement mode's top speed). The roots (1,024) aren't
    // drawn, so they keep the whole radius. Never past the node's own radius (a
    // child's detail beyond its band isn't wanted). terrain.splitLead.
    double splitLead = 0.125;
    double coarsenAfter = 4.0, coarsenAfterMax = 60.0;
    // The background sweep (octree step 6d; owner, 2026-12-12): rays a frame
    // from the viewpoint, out to the handover (terrain.sweepRays; 0: none).
    int sweepRays = 4;
    // The share of the main thread's time the sweep's requests may use (a
    // request's time is charged to a credit that accrues at this share of
    // each frame; octree step 6d: a node is 20 to 180 ms of the Cartographer
    // on the frame thread until it works off it; terrain.sweepBuildShare).
    double sweepBuildShare = 0.1;
};

// What a plan changed.
struct PlanStats {
    int childrenAdded = 0;  // sibling sets added as boxes
    int merges = 0;
    int rootsAdded = 0, rootsRemoved = 0;  // column roots
    int heightLookups = 0, heightHits = 0;  // tile centres looked up, and found in the height cache
    // Of a refined node's new children, those the distance would split too,
    // left to a later plan (v0.2.16 b6: one rung at a time).
    int refinementLeft = 0;
    double milliseconds = 0;
};

// What the Surveyor's step tells the output side, until stage 5 publishes
// deltas (proposals/surveyor-overhaul.md stage 3b): that it planned, before
// it builds (RenderItems drops fine meshes the plan no longer keeps fine).
class SurveyorOutput {
public:
    virtual void planned() = 0;
    // Its own invariants (Surveyor::validate gathers them).
    virtual std::vector<std::string> validate() const = 0;

protected:
    ~SurveyorOutput() = default;
};

// What one step did.
struct StepStats {
    PlanStats plan;
    bool planned = false;
    int released = 0;
    BuildStats build;  // with what landed before it counted in
};

class Surveyor {
public:
    // The Surveyor owns the trees (proposals/surveyor-overhaul.md stage 3a):
    // `seed` is the world seed's string, for the terrain's key provider.
    explicit Surveyor(const std::string& seed, SurveyorRules rules = {}) : source_(seed), b_(t_, source_), rules_(rules) {}
    Surveyor(const Surveyor&) = delete;
    Surveyor& operator=(const Surveyor&) = delete;
    // The trees. Writable only for what stage 4 takes away: RenderItems'
    // callback registration, and tests that set up a tree shape direct
    // (marked "tree-level setup"); every other change is an input below.
    Terrain& trees() { return t_; }
    const Terrain& trees() const { return t_; }

    // The step (stage 3b; RenderItems::update until then): what no signal
    // renewed expires (given `now`, seconds), what has landed is installed,
    // what is retiring and no longer drawn is released, the Surveyor plans
    // when the replan score reaches 1 (movement and, with refinement held
    // back, time since the last plan; replanScore), the
    // sweep's credit accrues, and the trees build within `budgetMs` (the 3D
    // within `budget3DMs` of it too).
    StepStats advance(const WorldPos& viewpoint, double budgetMs, double budget3DMs, std::optional<double> now);
    void setOutput(SurveyorOutput* out) { output_ = out; }

    // ---- Inputs (stage 3c): the signals and the output side's feedback,
    // translated to nodes by RenderItems; the trees are changed only here.
    // A node wanted made at a point, for `why` (Terrain::request).
    bool want(std::int64_t x, std::int64_t y, std::int64_t z, Why why, double now) { return b_.request(x, y, z, why, now); }
    // A probe seen: the node it stands for wanted made (octree step 5).
    void probeSeen(TerrainNodeId node, double now) {
        const TerrainNode& c = t_.node(node);
        const std::int64_t h = (std::int64_t{1} << c.box.log2Size) / 2;
        if (c.live && !c.classified()) (void)b_.request(c.box.min.x + h, c.box.min.y + h, c.box.min.z + h, Why::Probe, now);
    }
    // A seen sample on an octant's sub-cube (Terrain::reportSeen).
    void octantSeen(TerrainNodeId octant) {
        if (!t_.node(octant).seen) t_.reportSeen(octant);
    }
    // What the output side did with a node's meshes: installed and drawn;
    // dropped (an upgrade done); its octants' seen marks cleared but `keep`.
    void reportDraw(TerrainNodeId id, bool installed, bool drawn) { t_.reportDraw(id, installed, drawn); }
    void reportUnmeshed(TerrainNodeId id) { t_.reportUnmeshed(id); }
    void clearSeen(TerrainNodeId id, std::uint8_t keep = 0) { t_.clearSeen(id, keep); }
    // A meshed cube node's octant nodes, made on first use (the output side
    // keys its sub-cube state by them).
    const std::array<TerrainNodeId, 8>& octantsOf(TerrainNodeId id) { return t_.octantsOf(id); }
    // A drawable leaf made now, with no budget (tests and timing tools).
    bool makeLeaf(TerrainNodeId leaf, BuildStats& stats) { return b_.makeLeaf(leaf, stats); }
    // The build's counts and state (tests, telemetry, the harness checks).
    const std::array<int, kWhyCount>& madeBy() const { return b_.madeBy(); }
    int remade() const { return b_.remade(); }
    std::size_t requestCount() const { return t_.requestCount(); }
    std::size_t requestsInFlight() const { return b_.requestsInFlight(); }
    bool beingMade(TerrainNodeId id) const { return b_.beingMade(id); }
    double sweepCredit() const { return b_.sweepCredit(); }
    bool idle() const { return b_.idle(); }  // nothing in flight or left to make (no plan needed)
    // The output side's hooks into the build (until stage 4c makes them
    // SurveyorOutput calls), and a plain visitor (tests).
    void setMesher(TerrainBuilder::Mesher m, TerrainBuilder::MeshVisitor v) { b_.setMesher(std::move(m), std::move(v)); }
    void setReinstall(std::function<bool(TerrainNodeId)> r) { b_.setReinstall(std::move(r)); }
    void setVisitor(TerrainBuilder::Visitor v) { b_.setVisitor(std::move(v)); }
    // A fixed cost for every request (--fixed-clock).
    void setFixedRequestMs(std::optional<double> ms) { b_.setFixedRequestMs(ms); }
    // Pieces of the step, for tests that drive one mechanism alone: the
    // wants' expiry, a build within budgets, the sweep's credit.
    void expire(double now) { b_.expireRequests(now); }
    BuildStats build(double budgetMs = std::numeric_limits<double>::infinity(),
                     double budget3DMs = std::numeric_limits<double>::infinity()) {
        return b_.build(budgetMs, budget3DMs);
    }
    void accrueSweepCredit(double ms) { b_.accrueSweepCredit(ms); }
    // Request-to-made waits, handed over (telemetry); a height estimate
    // (the Cartographer, synchronous: planning's and the player's ground).
    std::vector<std::uint64_t> takeMadeWaits() { return b_.takeMadeWaits(); }
    double heightAt(double x, double y) const { return source_.heightAt(x, y); }
    // The terrain's source (generation, keys; stage 4a).
    const TerrainSource& source() const { return source_; }
    // The background sweep (octree step 6d; owner, 2026-12-12; the
    // Surveyor's since stage 3c): each call
    // casts SurveyorRules::sweepRays rays from `camera`, walked by
    // Terrain::firstVisibleAlong out to the handover; the first unmade cell on
    // a ray is requested (Why::Sweep, the lowest priority: built only when
    // nothing else is wanted). Directions follow a seeded sequence (runs
    // reproduce): mostly spread over the sphere but weighted toward the
    // horizon, and with the player's speed increasingly toward where they
    // are going (placeholders; kSweepCone, kSweepSpeed). Not a detector of
    // detail: "seen" keeps meaning a pixel showed it.
    void sweep(const WorldPos& camera, double now);
    struct SweepStats {
        int rays = 0, found = 0;
        double milliseconds = 0;
    };
    const SweepStats& sweepStats() const { return sweepStats_; }
    // A sweep ray's direction for a viewpoint moving at `velocity` (units a
    // second), from the sequence `rng` (SplitMix64 state, advanced; public
    // for tests).
    static constexpr double kSweepCone = 0.5235987755982988;  // half-angle toward the motion, 30°
    static constexpr double kSweepSpeed = 8.0;                // units a second at which half the rays follow it
    static constexpr double kSweepMotionMax = 0.7;            // at most this share of the rays follow the motion
    static glm::dvec3 sweepDirection(std::uint64_t& rng, const glm::dvec3& velocity);

    // Plan at the next step, as a move does (new rules: the rung radii).
    void replanSoon() { planViewpoint_.reset(); }
    // The system's validity (stage 3d), the one call integration tests,
    // Debug runs and tools make: the trees' invariants and indexes, the
    // Surveyor's own state against them (wants only where the plan still
    // has a node, the step's cadence), and the output side's own checks.
    std::vector<std::string> validate() const;
    // Planned (since the last replanSoon), nothing left to make, and no
    // refinement held back (stage 3f: the trees' idle is exact, so it holds
    // before any plan too; a plan not yet made isn't settled).
    bool settled() const { return planViewpoint_.has_value() && b_.idle() && !refinementLeft_; }
    // The replan score's scales (stage 3e; placeholders): a plan when the
    // distance moved since the last over kReplanDistance, plus, while
    // refinement is held back (v0.2.16 b6: one rung at a time), the time
    // since it over kRefineWait, reaches 1.
    static constexpr double kReplanDistance = 16.0;
    static constexpr double kRefineWait = 0.5;  // seconds
    double replanScore(const WorldPos& viewpoint, std::optional<double> now) const;
    const SurveyorRules& rules() const { return rules_; }
    void setRules(const SurveyorRules& r) { rules_ = r; }  // applied at the next plan

    void setViewpoint(const WorldPos& p) { viewpoint_ = p; }

    // Marks out the trees for the viewpoint: roots added and removed,
    // children added as boxes where the rules ask, merged where they no
    // longer do. No requests; the tree builds (Terrain::build).
    PlanStats plan();

    // The 2D's finest spacing (0: none).
    double capSpacing() const;
    // Whether the last plan left refinement for a later one (one rung at a
    // time, v0.2.16 b6): the view plans again soon, not only on a move.
    bool refinementLeft() const { return refinementLeft_; }
    // Whether a column node is within the view radius (its square at z = 0
    // nearer than 2¹⁷): beyond it, nothing is drawn.
    bool inView2D(const cartographer::NodeBox& column) const;
    // For tests: the distance to a cube's box; whether a column node wants
    // to split by distance and the cap (before balance), `split` if it is
    // split now (the hysteresis keeps it to (1 + h) × the distance).
    double distanceTo(const cartographer::NodeBox& cube) const;
    // The radius of a cube leaf's rung (its band's outer edge, r: a leaf of
    // 2^log2 exists where its parent's centre is within it).
    double bandRadius(int leafLog2) const;
    bool wantsSplit2D(std::int64_t x, std::int64_t y, int log2, bool split = false) const;

    // (The frontier probes' rule is the trees' since overhaul stage 2e:
    // TreeIndex::OwesProbe, read by the view.)

private:
    // A column node by (x, y, log2).
    struct Tile {
        std::int64_t x, y;
        int log2;
        auto operator<=>(const Tile&) const = default;
    };
    double distanceTo2D(std::int64_t x, std::int64_t y, int log2) const;  // to the square at z = 0
    double distanceToGround(std::int64_t x, std::int64_t y, int log2) const;  // to the square at its centre's sampled height
    // The sampled height at a tile's centre (TerrainSource::heightAt), through the
    // height cache: per tile size, an N×N array wrapped around the
    // viewpoint's neighbourhood by the tile coordinates modulo N (a
    // clipmap), each slot tagged with its tile. A pure function's results,
    // so plans don't change; as the viewpoint moves, new tiles overwrite
    // old ones (owner, 2026-12-05: no hashing; easy to batch later).
    double groundAt(std::int64_t x, std::int64_t y, int log2) const;
    double centreDistance(const cartographer::NodeBox& cube) const;
    double allowedSpacing(double distance) const;
    // The 2D plan: every column node to split, from the column roots, by
    // distance and the cap, 2:1 balanced.
    std::vector<Tile> plan2D() const;
    std::vector<cartographer::NodeBox> cubeRootsWanted() const;  // the cube roots the sphere meets
    // The cube roots wanted (cubeRootsWanted, over wanted column roots).
    std::vector<cartographer::NodeBox> markRoots(PlanStats& stats);
    // The octree's intent: detail and eager on every node, children added
    // where wanted, merged or marked retiring where not.
    void markCubes(const std::vector<cartographer::NodeBox>& wantedRoots, PlanStats& stats);
    // Splits from `roots` down where `wanted`, merges where not (a certain
    // node is never wanted).
    template <class Wanted>
    void mark(const std::vector<TerrainNodeId>& roots, Wanted wanted, PlanStats& stats);

    static constexpr int kHeightLog2N = 6;  // N = 64 tiles a side, per tile size
    static constexpr int kHeightLevels = cartographer::kRootLog2 - cartographer::kChunkLog2;  // tile sizes 2^7 to 2^17
    struct HeightSlot {
        std::int64_t tx = std::numeric_limits<std::int64_t>::min(), ty = 0;  // the tile it holds (none yet)
        double z = 0.0;
    };
    mutable std::array<std::vector<HeightSlot>, kHeightLevels> heightSamples_;
    mutable int heightLookups_ = 0, heightHits_ = 0;

    // Mutable: a height estimate runs the Cartographer (its key cache) from
    // const planning queries.
    mutable TerrainSource source_;
    mutable Terrain t_;
    TerrainBuilder b_;  // the build (stage 4b): after the trees, so destroyed first
    bool refinementLeft_ = false;
    SurveyorRules rules_;
    WorldPos viewpoint_;
    SurveyorOutput* output_ = nullptr;
    std::optional<WorldPos> planViewpoint_;  // the viewpoint it last planned at
    std::optional<double> plannedTime_;      // when, if the step was given the time
    std::optional<double> lastStepAt_;       // the last step's `now`, for the sweep's credit
    // The sweep.
    SweepStats sweepStats_;
    std::uint64_t sweepRng_ = 0x5EEDF00D5EEDF00Dull;
    std::optional<WorldPos> sweepAt_;
    double sweepTime_ = 0.0;
    glm::dvec3 sweepVelocity_{0.0};
};
