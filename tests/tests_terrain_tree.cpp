// Tests: the terrain trees (terrain_tree.h) and the Surveyor (surveyor.h)
// (versions.md v0.2.12, "Two trees"): the store (roots, children as boxes,
// building, merges, what is kept), the Surveyor's quadtree (coverage, detail
// by distance and the cap, 2:1 balance), the octree (only what may show
// the surface is made: the eager seed), and the view (what is drawn, the 2D stencilled
// under 3D). Its own ctest entry (terrain_tree). Registered through
// beacon_tests.cpp.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <numbers>
#include <random>
#include <cstdlib>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <thread>

#include "cartographer/terra_toy.h"
#include "chunk_walk.h"
#include "far_tolerance.h"
#include "cartographer/terrain.h"
#include "packed_quad.h"
#include "staging.h"
#include "bitmask_mesh.h"
#include "occupancy.h"
#include "slope_normal.h"
#include "surface_mesh.h"
#include "surveyor.h"
#include "terrain_mesh.h"
#include "worldgen_translation.h"
#include "terrain_tree.h"
#include "sub_cubes.h"
#include "dispenser_lifecycle.h"
#include "dispenser_frame.h"
#include "dispenser_system.h"
#include "surveyor_actor.h"
#include "surveyor_draw.h"
#include "test_support.h"

namespace {

// A hand-made ColumnTop with its slopes (worldgen's columnTop fills them,
// v0.2.42 b): from its unrounded surface, or from its rounded top if it has
// none.
// Each sample's side one material all the way down.
std::vector<cartographer::SideRun> sidesOf(const std::vector<cartographer::WorldgenMaterial>& v);

// A hand-made column's side: one material all the way down.
void pushSide(std::vector<cartographer::SideRun>& beneath, cartographer::WorldgenMaterial m) {
    for (int r = 0; r < cartographer::kBeneathRuns; ++r) beneath.push_back({m, cartographer::kRunOpen});
}

std::vector<cartographer::SideRun> sidesOf(const std::vector<cartographer::WorldgenMaterial>& v) {
    std::vector<cartographer::SideRun> out;
    for (const auto m : v) pushSide(out, m);
    return out;
}

cartographer::ColumnTop sloped(cartographer::ColumnTop t) {
    if (!t.surface.empty()) {
        cartographer::fillSlope(t);
    } else {
        cartographer::gradient(t.top.values(), t.top.size()[0], t.top.size()[1], static_cast<double>(t.top.spacing()), t.slopeX, t.slopeY);
    }
    return t;
}

// The scenarios' places the tests use (scenarios/terrain, chosen on the
// worldwide field): their seeds and cameras.
constexpr const char* kGround3dSeed = "01M9N6XMC0MY4VZ3EWDP56B229";
const WorldPos kGround3dCamera{-508492483.8, -97106744.0, 533.8};
constexpr const char* kMountainsSeed = "01M9N6VRF00QFP59ZJ7EM5Q9WH";
const WorldPos kMountainsCamera{-119613561.9, 485084345.6, 6152.1};
constexpr const char* kFarFieldSeed = "01M9N8NPZVA756HVM63HKC42RN";
const WorldPos kFarFieldCamera{-934699316.2, 660644754.7, 3940.4};

using cartographer::Content;
using cartographer::NodeBox;
using cartographer::NodeKind;

constexpr std::int64_t kRoot = std::int64_t{1} << cartographer::kRootLog2;
constexpr std::int64_t kChunk = std::int64_t{1} << cartographer::kChunkLog2;

template <class F>
bool fires(F&& f) {
    const FatalHandler saved = fatalHandler();
    fatalHandler() = throwingFatalHandler;
    bool fired = false;
    try {
        f();
    } catch (const FatalError&) {
        fired = true;
    }
    fatalHandler() = saved;
    return fired;
}

double sizeOf(const TerrainNode& n) { return static_cast<double>(std::int64_t{1} << n.box.log2Size); }

// Not answered by a wanted node at its draw size (what leafAt called
// Outside, before v0.2.16 b7).
bool outsidePlan(PlannedAnswer a) { return a == PlannedAnswer::NotPlanned || a == PlannedAnswer::NotRepresented; }

// The trees' invariants (design/terrain-states.md; v0.2.16 b8; since the
// octree overhaul's step 3 the tree's own Terrain::validate): called after
// updates in tests only. Returns the violations, printing the first few.
int checkInvariants(const Terrain& t) {
    const std::vector<std::string> broken = t.validate();
    for (std::size_t i = 0; i < broken.size() && i < 3; ++i) std::printf("  invariant broken: %s\n", broken[i].c_str());
    return static_cast<int>(broken.size());
}

// The draw rule's coverage between the trees (design/terrain-states.md, v0.2.16
// b5), worked out here from the tree alone: a drawn cube node draws the
// surface over its footprint when its box's height range holds its surface's
// range, each node judged on its own; a chunk
// column under one that does is covered.
struct Coverage {
    std::set<std::pair<std::int64_t, std::int64_t>> columns;
    // Of a column node's chunk columns, how many are covered, of how many.
    std::pair<std::int64_t, std::int64_t> of(const TerrainNode& n) const {
        const std::int64_t s = std::int64_t{1} << n.box.log2Size, side = std::max<std::int64_t>(1, s / 64);
        std::int64_t c = 0;
        for (auto it = columns.lower_bound({n.box.min.x, n.box.min.y}); it != columns.end() && it->first < n.box.min.x + s; ++it)
            if (it->second >= n.box.min.y && it->second < n.box.min.y + s) ++c;
        return {c, side * side};
    }
    bool whole(const TerrainNode& n) const {
        const auto [c, total] = of(n);
        return c == total;
    }
};
Coverage coverageOf(const Terrain& t, const std::vector<TerrainNodeId>& drawn) {
    Coverage c;
    for (TerrainNodeId id : drawn) {
        const TerrainNode& n = t.node(id);
        if (n.box.kind != NodeKind::Cube || !n.classified()) continue;
        const std::int64_t s = std::int64_t{1} << n.box.log2Size;
        if (!(static_cast<double>(n.box.min.z) <= n.surface().low && n.surface().high < static_cast<double>(n.box.min.z + s))) continue;
        for (std::int64_t y = n.box.min.y; y < n.box.min.y + s; y += 64)
            for (std::int64_t x = n.box.min.x; x < n.box.min.x + s; x += 64) c.columns.insert({x, y});
    }
    return c;
}

// The column leaf over (x, y) in the quadtree, or none outside the roots.
TerrainNodeId columnLeafAt(const Terrain& t, double x, double y) {
    for (TerrainNodeId r : t.columns().roots()) {
        const auto& b = t.node(r).box;
        if (x < static_cast<double>(b.min.x) || x >= static_cast<double>(b.min.x + kRoot) || y < static_cast<double>(b.min.y) ||
            y >= static_cast<double>(b.min.y + kRoot))
            continue;
        TerrainNodeId n = r;
        while (!t.node(n).isLeaf()) {
            TerrainNodeId next = kNoTerrainNode;
            for (TerrainNodeId c : t.node(n).children()) {
                const auto& cb = t.node(c).box;
                const double cs = sizeOf(t.node(c));
                if (x >= static_cast<double>(cb.min.x) && x < static_cast<double>(cb.min.x) + cs && y >= static_cast<double>(cb.min.y) &&
                    y < static_cast<double>(cb.min.y) + cs)
                    next = c;
            }
            CHECK(next != kNoTerrainNode);
            if (next == kNoTerrainNode) return n;
            n = next;
        }
        return n;
    }
    return kNoTerrainNode;
}

// 2:1 balance in the quadtree: no column leaf has a neighbour two or more
// sizes finer. Samples just outside each edge, at the centres of the
// quarter-size cells along it.
bool unbalanced(const Terrain& t, const TerrainNode& leaf) {
    const double s = sizeOf(leaf), q = s / 4.0;
    const double x0 = static_cast<double>(leaf.box.min.x), y0 = static_cast<double>(leaf.box.min.y);
    for (int i = -1; i <= 4; ++i)
        for (int j = -1; j <= 4; ++j) {
            if (i >= 0 && i <= 3 && j >= 0 && j <= 3) continue;
            const TerrainNodeId n = columnLeafAt(t, x0 + (i + 0.5) * q, y0 + (j + 0.5) * q);
            if (n != kNoTerrainNode && sizeOf(t.node(n)) <= q) return true;
        }
    return false;
}

// A land column: in the root at the origin, else the nearest root out that
// has land (the roots made, if they aren't).
// The trees written direct, for tests that set up a shape on purpose (the
// Surveyor's trees are private: stage 4d). Its users are marked
// "tree-level setup".
}  // namespace
struct SurveyorTestAccess {
    static Terrain& trees(Surveyor& s) { return s.t_; }
    // The build's pieces, for interleavings the step never makes inline
    // (v0.2.22: a result completed while the plan changes, as with workers).
    static bool registerWanted(Surveyor& s, BuildStats& st) { return s.b_.registerWanted(st); }
    static bool runOne(Surveyor& s, BuildStats& st) { return s.b_.runOne(st); }
    static GoalState stateOf(Surveyor& s, SlabHandle h) { return s.b_.requestGoals_.get(h).state(); }
    static void installCompleted(Surveyor& s, BuildStats& st) { s.b_.installCompleted(st); }
    static void withdraw(Surveyor& s, SlabHandle h, BuildStats& st) { s.b_.withdraw(s.b_.requestGoals_.get(h), st); }
    // The count of nodes made twice started afresh (v0.2.26 b: a case on a
    // shared scene judges what is made twice in its own run).
    static void forgetMade(Surveyor& s) {
        s.b_.madeEver_.clear();
        s.b_.remade_ = 0;
    }
    // Every goal actor in flight withdrawn (each once; the cascade's settled).
    static void withdrawAll(Surveyor& s, BuildStats& st) {
        for (const SlabHandle h : std::vector<SlabHandle>(s.b_.outstanding_))
            if (s.b_.requestGoals_.alive(h) && !s.b_.requestGoals_.get(h).withdrawn()) s.b_.withdraw(s.b_.requestGoals_.get(h), st);
        s.b_.installCompleted(st);
    }
    // A plan alone, as the step makes it (the draw told, between the plan and the build).
    static void plan(Surveyor& s, const WorldPos& at) {
        s.setViewpoint(at);
        (void)s.plan();
        if (s.draw_) s.draw_->planned();
    }
};
namespace {

// A cube node's octant ids as plain ids, to compare and keep.
std::array<TerrainNodeId, 8> plainIds(const CubeIds& ids) {
    std::array<TerrainNodeId, 8> out{};
    for (std::size_t k = 0; k < 8 && k < ids.size(); ++k) out[k] = ids[k];
    return out;
}

// A made column root's samples, as the tree hands them to its visitor (it
// keeps none; v0.2.16).
struct RootSamples {
    cartographer::NodeBox box{};
    std::vector<cartographer::FieldGrid> fields;
    std::optional<cartographer::Grid> top;
};
// `samples`: each root this made, its samples (for the tests that read a
// root's fields).
WorldPos landViewpoint(Surveyor& s, std::map<TerrainNodeId, RootSamples>* samples = nullptr) {
    Terrain& t = SurveyorTestAccess::trees(s);  // tree-level setup
    std::map<TerrainNodeId, RootSamples> made;
    s.setVisitor([&](TerrainNodeId id, const cartographer::NodeData& d) {
        if (d.box().kind == NodeKind::Column && d.box().log2Size == cartographer::kRootLog2 && d.top())
            made[id] = RootSamples{d.box(), d.fields(), d.top()->top};
    });
    struct Restore {
        Surveyor& s;
        ~Restore() { s.setVisitor({}); }
    } restore{s};
    constexpr std::int64_t kRootEdge = std::int64_t{1} << cartographer::kRootLog2;
    for (int ring = 0; ring < 4; ++ring)
        for (int ry = -ring; ry <= ring; ++ry)
            for (int rx = -ring; rx <= ring; ++rx) {
                if (std::max(std::abs(rx), std::abs(ry)) != ring) continue;
                const TerrainNodeId r = t.columns().addRoot(rx * kRootEdge, ry * kRootEdge);
                if (!t.node(r).classified()) (void)s.build();
                CHECK(made.count(r) == 1);  // made here: a fresh tree's
                if (!made.count(r)) continue;
                if (samples) *samples = made;
                const cartographer::Grid& top = *made[r].top;
                // In the root's middle half (so all nine roots are in view,
                // and no step takes the next root into it): the sample
                // nearest its centre on land at least 100 up, else its
                // highest land; else the next root.
                int bi = -1, bj = -1;
                constexpr int a = cartographer::kApron2D, c = 64 + a;  // the root's centre in its grid
                auto off = [](int i, int j) { return (i - c) * (i - c) + (j - c) * (j - c); };
                for (int j = 32 + a; j < 96 + a; ++j)
                    for (int i = 32 + a; i < 96 + a; ++i)
                        if (top.at(i, j) > 100.0f && (bi < 0 || off(i, j) < off(bi, bj))) bi = i, bj = j;
                for (int j = 32 + a; j < 96 + a && bi < 0; ++j)
                    for (int i = 32 + a; i < 96 + a; ++i)
                        if (top.at(i, j) > 0.0f && (bi < 0 || top.at(i, j) > top.at(bi, bj))) bi = i, bj = j;
                if (bi < 0) continue;
                const auto p = top.position(bi, bj);
                return {static_cast<double>(p[0]) + 0.5, static_cast<double>(p[1]) + 0.5, static_cast<double>(top.at(bi, bj)) + 2.0};
            }
    CHECK(false);  // no land within three roots
    return {};
}

// Marks out and builds in full.
PlanStats planAndBuild(Surveyor& s, BuildStats* built = nullptr) {
    const PlanStats st = s.plan();
    const BuildStats b = s.build();
    if (built) *built = b;
    return st;
}

// Every node of the trees, by (kind, x, y, z, log2), for comparing shapes.
std::set<std::tuple<int, std::int64_t, std::int64_t, std::int64_t, int>> shapeOf(const Terrain& t) {
    std::set<std::tuple<int, std::int64_t, std::int64_t, std::int64_t, int>> out;
    std::vector<TerrainNodeId> stack(t.columns().roots().begin(), t.columns().roots().end());
    stack.insert(stack.end(), t.cubes().roots().begin(), t.cubes().roots().end());
    while (!stack.empty()) {
        const TerrainNodeId id = stack.back();
        stack.pop_back();
        const TerrainNode& n = t.node(id);
        out.insert({static_cast<int>(n.box.kind), n.box.min.x, n.box.min.y, n.box.min.z, n.box.log2Size});
        if (!n.isLeaf())
            for (TerrainNodeId c : n.children()) stack.push_back(c);
    }
    return out;
}

// The shape the Surveyor intends: as shapeOf, without retiring cube nodes
// (detail None) and what is under them.
std::set<std::tuple<int, std::int64_t, std::int64_t, std::int64_t, int>> intendedShapeOf(const Terrain& t) {
    std::set<std::tuple<int, std::int64_t, std::int64_t, std::int64_t, int>> out;
    std::vector<TerrainNodeId> stack(t.columns().roots().begin(), t.columns().roots().end());
    stack.insert(stack.end(), t.cubes().roots().begin(), t.cubes().roots().end());
    while (!stack.empty()) {
        const TerrainNodeId id = stack.back();
        stack.pop_back();
        const TerrainNode& n = t.node(id);
        if (n.box.kind == NodeKind::Cube && n.detail() == Detail::None) continue;
        out.insert({static_cast<int>(n.box.kind), n.box.min.x, n.box.min.y, n.box.min.z, n.box.log2Size});
        if (!n.isLeaf())
            for (TerrainNodeId c : n.children()) stack.push_back(c);
    }
    return out;
}

// The distance from a point to a cube node's centre (the rungs' rule).
double centreDistance(const NodeBox& b, const WorldPos& p) {
    const double h = static_cast<double>(std::int64_t{1} << b.log2Size) / 2;
    const double dx = static_cast<double>(b.min.x) + h - p.x, dy = static_cast<double>(b.min.y) + h - p.y,
                 dz = static_cast<double>(b.min.z) + h - p.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// How many nodes of a kind the trees hold.
int nodeCount(const Terrain& t, NodeKind kind) {
    int n = 0;
    for (const auto& node : shapeOf(t)) n += std::get<0>(node) == static_cast<int>(kind) ? 1 : 0;
    return n;
}

// The octree's chunk leaves, each with whether a certain node is over it.
std::vector<std::pair<TerrainNodeId, bool>> chunkLeaves(const Terrain& t) {
    std::vector<std::pair<TerrainNodeId, bool>> out;
    std::vector<std::pair<TerrainNodeId, bool>> stack;
    for (TerrainNodeId r : t.cubes().roots()) stack.push_back({r, false});
    while (!stack.empty()) {
        const auto [id, under] = stack.back();
        stack.pop_back();
        const TerrainNode& n = t.node(id);
        const bool certainHere = under || n.certain();
        if (!n.isLeaf()) {
            for (TerrainNodeId c : n.children()) stack.push_back({c, certainHere});
            continue;
        }
        if (n.box.log2Size == cartographer::kChunkLog2) out.push_back({id, under});
    }
    return out;
}

// The octree when the tree is idle: every eager chunk leaf is made, unless
// a certain node is over it; and every chunk made was eager, unless
// `walked`: chunks made around earlier viewpoints stay while in reach.
void checkOctree(const Terrain& t, int* madeOut = nullptr, bool walked = false) {
    int made = 0;
    bool wantedMade = true, onlyWanted = true;
    for (const auto& [id, under] : chunkLeaves(t)) {
        const TerrainNode& n = t.node(id);
        const bool wanted = n.detail() == Detail::Full && n.eager();
        if (!under && wanted) wantedMade = wantedMade && n.classified();
        if (n.classified()) {
            ++made;
            onlyWanted = onlyWanted && (walked || n.eager());
        }
    }
    CHECK(wantedMade && onlyWanted);
    if (madeOut) *madeOut = made;
}

void testTree() {
    Surveyor tSurveyor("tree test");
    Terrain& t = SurveyorTestAccess::trees(tSurveyor);  // tree-level setup
    const TerrainNodeId r = t.columns().addRoot(0, 0);
    CHECK(t.columns().addRoot(0, 0) == r && t.columns().roots().size() == 1 && !t.node(r).classified());  // added once, a box
    CHECK(fires([&] { (void)t.columns().addRoot(5, 0); }));                                   // off the grid
    CHECK(fires([&] { (void)t.cubes().addRoot({NodeKind::Cube, {kRoot, 0, 0}, 10}); }));     // no column root under it
    bool rootFields = false;
    tSurveyor.setVisitor([&](TerrainNodeId id, const cartographer::NodeData& d) { rootFields = rootFields || (id == r && !d.fields().empty()); });
    BuildStats b = tSurveyor.build();
    tSurveyor.setVisitor({});
    CHECK(t.node(r).classified() && tSurveyor.idle() && b.requests == 1 && b.columnRequests == 1);
    CHECK(rootFields && t.node(r).surface().high >= t.node(r).surface().low);
    // Children as boxes, then built by one request.
    const ChildIds& s = t.addChildren(r);
    CHECK(fires([&] { (void)t.addChildren(r); }));  // already has them
    CHECK(s.size() == 4 && !tSurveyor.idle());
    for (TerrainNodeId c : s) CHECK(!t.node(c).classified() && t.node(c).box.log2Size == cartographer::kRootLog2 - 1);
    b = tSurveyor.build();
    CHECK(b.requests == 1 && b.nodesMade == 4 && tSurveyor.idle());
    for (TerrainNodeId c : s) {
        const TerrainNode& n = t.node(c);
        CHECK(n.classified() && n.surface().low >= t.node(r).surface().low - 1e-6 && n.surface().high <= t.node(r).surface().high + 1e-6);
    }
    // Two levels marked out at once: built coarse to fine, a level per request.
    const TerrainNodeId c0 = s.front();
    const ChildIds& s1 = t.addChildren(c0);
    (void)t.addChildren(s1.front());
    b = tSurveyor.build();
    CHECK(b.requests == 2 && b.nodesMade == 8 && tSurveyor.idle());
    // A cube root over it: made only for chunks it may show (none wanted
    // here: no estimate reaches it, far above the ground).
    const TerrainNodeId cr = t.cubes().addRoot({NodeKind::Cube, {0, 0, 1 << 13}, 10});
    (void)t.addChildren(cr);
    b = tSurveyor.build();
    CHECK(b.requests == 0 && !t.node(cr).classified() && tSurveyor.idle());
    // No children for a chunk-sized leaf, nor for a node not wanted.
    {
        TerrainNodeId c = cr;
        while (t.node(c).box.log2Size > cartographer::kChunkLog2) {
            if (t.node(c).isLeaf()) (void)t.addChildren(c);
            c = t.node(c).children().front();
        }
        CHECK(fires([&] { (void)t.addChildren(c); }));  // a chunk
        // A sibling of the chunk's parent: a leaf of 128.
        const TerrainNodeId leaf = t.node(t.node(t.node(c).parent).parent).children().back();
        CHECK(t.node(leaf).isLeaf() && t.node(leaf).box.log2Size > cartographer::kChunkLog2);
        t.cubes().retire(t.cube(leaf));
        CHECK(fires([&] { (void)t.addChildren(leaf); }));  // not wanted (invariant 4)
    }
    CHECK(fires([&] { t.columns().removeRoot(t.column(r)); }));  // a cube root still over it
    t.cubes().removeRoot(t.cube(cr));
    t.merge(r);
    CHECK(t.liveNodes() == 1 && t.splitNodes() == 0 && t.node(r).isLeaf());
    t.columns().removeRoot(t.column(r));
    CHECK(t.columns().roots().empty() && t.liveNodes() == 0 && t.splitNodes() == 0);
}

// The secondary indexes (attic/surveyor-overhaul.md stage 2d), a tree
// unit test (the trees alone, no Surveyor, Cartographer or GPU): random sequences of the tree's operations (split, merge, want,
// retire) on a terrain tree and an octree, nothing made; after each, every
// index equals its predicate over every node (Terrain::validate's exact
// check) and the tree is valid.
void testIndexes() {
    std::mt19937_64 rng(20261221);
    int ops = 0, bad = 0;
    std::size_t most3D = 0, most2D = 0;
    for (int run = 0; run < 4; ++run) {
        Terrain t;  // a tree unit test: the trees alone (stage 4e)
        const TerrainNodeId col = t.columns().addRoot(0, 0);
        const TerrainNodeId cube = t.cubes().addRoot({NodeKind::Cube, {0, 0, 1 << 13}, 10});
        auto nodesOf = [&](TerrainNodeId root) {
            std::vector<TerrainNodeId> out, stack{root};
            while (!stack.empty()) {
                const TerrainNodeId id = stack.back();
                stack.pop_back();
                out.push_back(id);
                for (TerrainNodeId c : t.node(id).children()) stack.push_back(c);
            }
            return out;
        };
        for (int i = 0; i < 300; ++i) {
            const std::vector<TerrainNodeId> all = nodesOf(rng() % 2 ? cube : col);
            const TerrainNodeId id = all[rng() % all.size()];
            const TerrainNode& n = t.node(id);
            const bool parentWanted = n.isRoot() || t.node(n.parent).detail() != Detail::None;
            switch (rng() % 4) {
                case 0:
                    if (n.isLeaf() && n.box.log2Size > cartographer::kChunkLog2 + (n.box.kind == NodeKind::Column ? 9 : 0) &&
                        n.detail() != Detail::None)
                        (void)t.addChildren(id);
                    break;
                case 1:
                    if (!n.isLeaf()) t.merge(id);
                    break;
                case 2:
                    if (parentWanted) {
                        static constexpr Detail kDetails[] = {Detail::Full, Detail::Coarse2, Detail::Coarse4, Detail::Coarse8};
                        t.want(id, kDetails[rng() % 4], rng() % 4 == 0);
                    }
                    break;
                case 3:
                    if (n.box.kind == NodeKind::Cube) t.cubes().retire(t.cube(id));
                    break;
            }
            ++ops;
            bad += t.validate().empty() ? 0 : 1;
            most3D = std::max(most3D, t.indexed(TreeIndex::Make3D).size());
            most2D = std::max(most2D, t.indexed(TreeIndex::Make2D).size());
        }
    }
    CHECK(bad == 0 && most3D > 0 && most2D > 0);
    std::printf("  indexes: %d random operations, the tree valid and every index its predicate after each (Make3D up to %zu, Make2D up to %zu)\n",
                ops, most3D, most2D);
}

// The fatal checks at the transitions (the transition audit, v0.2.16 j): each
// one reachable through the tree's public calls fires on the state it guards
// against, so removing one fails this. (Invariants 2 and 7, at install, need a
// Cartographer result that breaks them; discard's is private.)
void testFatalChecks() {
    Terrain t;  // a tree unit test: the trees alone (stage 4e)
    const TerrainNodeId col = t.columns().addRoot(0, 0);
    t.columns().installRoot(t.column(col), {});  // made (its surface isn't read here)
    const TerrainNodeId cr = t.cubes().addRoot({NodeKind::Cube, {0, 0, 1 << 13}, 10});
    const ChildIds& kids = t.addChildren(cr);
    const TerrainNodeId c = kids.front();
    // 1, at reportDraw: drawn but not installed; installed but not meshed.
    CHECK(fires([&] { t.reportDraw(c, false, true); }));
    CHECK(fires([&] { t.reportDraw(c, true, false); }));
    // (5, eager or always fine but not wanted, can't be expressed: Intent;
    // overhaul stage 2c.)
    // 4, at want: a wanted node under one not wanted.
    t.cubes().retire(t.cube(cr));
    CHECK(fires([&] { t.want(c, Detail::Full); }));
    // A column node retired (release walks only the cube trees).
    CHECK(fires([&] { t.cubes().retire(t.cube(col)); }));
    // 15, at reportSeen: a seen octant on a node not meshed.
    const std::array<TerrainNodeId, 8> octants = plainIds(t.cubes().octantsOf(t.cube(c)));
    CHECK(fires([&] { t.cubes().reportSeen(t.cube(octants[0])); }));
    std::printf("  fatal checks: invariants 1, 4 and 15 and a column node retired, each fired on its bad state\n");
}

// The quadtree: every root covered exactly once by column leaves, none
// coarser than its distance and the cap ask, none split at or below the cap,
// neighbours within one level.
void checkQuadtree(const Terrain& t, const Surveyor& s) {
    std::vector<TerrainNodeId> leaves, stack(t.columns().roots().begin(), t.columns().roots().end());
    bool kinds = true, links = true, fine = true;
    while (!stack.empty()) {
        const TerrainNodeId id = stack.back();
        stack.pop_back();
        const TerrainNode& n = t.node(id);
        // Made, or inside a 3D tile (None: never made; v0.2.14).
        kinds = kinds && n.box.kind == NodeKind::Column && (n.classified() || n.detail() == Detail::None);
        if (!n.isRoot()) links = links && t.node(n.parent).live && n.box.log2Size == t.node(n.parent).box.log2Size - 1;
        fine = fine && (n.isLeaf() || static_cast<double>(sizeOf(n)) / cartographer::kGridSamples > s.capSpacing());
        if (n.isLeaf()) leaves.push_back(id);
        else
            for (TerrainNodeId c : n.children()) stack.push_back(c);
    }
    CHECK(kinds && links && fine);
    double area = 0;
    std::set<std::tuple<std::int64_t, std::int64_t, int>> seen;
    bool distinct = true, balanced = true, detailed = true;
    for (TerrainNodeId id : leaves) {
        const TerrainNode& n = t.node(id);
        area += sizeOf(n) * sizeOf(n);
        distinct = distinct && seen.insert({n.box.min.x, n.box.min.y, n.box.log2Size}).second;
        balanced = balanced && !unbalanced(t, n);
        detailed = detailed && !s.wantsSplit2D(n.box.min.x, n.box.min.y, n.box.log2Size);
    }
    CHECK(distinct && balanced && detailed);
    CHECK(area == static_cast<double>(t.columns().roots().size()) * static_cast<double>(kRoot) * static_cast<double>(kRoot));
}

void testQuadtree() {
    SurveyorRules flat;
    flat.threeD = false;
    {
        Surveyor s("far field test");
        const Terrain& t = s.trees();
        WorldPos vp = landViewpoint(s);
        s.setRules(flat);
        s.setViewpoint(vp);
        BuildStats b;
        (void)planAndBuild(s, &b);
        CHECK(t.columns().roots().size() == 9 && t.cubes().roots().empty() && nodeCount(t, NodeKind::Cube) == 0);
        checkQuadtree(t, s);
        const int columns = nodeCount(t, NodeKind::Column);
        std::printf("  quadtree: %d nodes, %d requests, %.0f ms\n", columns, b.requests, b.milliseconds);
        // Marking out again changes nothing; nothing to build.
        const PlanStats again = s.plan();
        CHECK(again.childrenAdded == 0 && again.merges == 0 && nodeCount(t, NodeKind::Column) == columns);
        CHECK(s.build().requests == 0);
        // Moving by a root keeps the six shared roots and refits the rest.
        vp.x += static_cast<double>(kRoot);
        s.setViewpoint(vp);
        const PlanStats moved = planAndBuild(s);
        CHECK(t.columns().roots().size() == 9 && moved.rootsAdded == 3 && moved.rootsRemoved == 3);
        checkQuadtree(t, s);
    }
    // At a root corner: the roots meeting there.
    {
        Surveyor s("far field test");
        const Terrain& t = s.trees();
        s.setRules(flat);
        s.setViewpoint({0.5, 0.5, 0.0});
        (void)planAndBuild(s);
        checkQuadtree(t, s);
        CHECK(t.columns().roots().size() == 8);  // the diagonal root beyond the far corner is just past 2¹⁷
    }
    // With 3D: capped at the detail at the handover (8-unit blocks: 1,024 /
    // levelK 128), so no column node is under 512 units.
    {
        Surveyor s("far field test");
        const Terrain& t = s.trees();
        const WorldPos vp = landViewpoint(s);

        s.setViewpoint(vp);
        s.plan();
        CHECK(s.capSpacing() >= 8.0 && s.capSpacing() < 16.0 && !t.cubes().roots().empty());
        (void)s.build(std::numeric_limits<double>::infinity(), 0.0);  // the 2D only
        checkQuadtree(t, s);
        CHECK(t.node(columnLeafAt(t, vp.x, vp.y)).box.log2Size == 9);
    }
    // More than 2¹⁷ up: nothing in view, no roots.
    {
        Surveyor s("far field test");
        const Terrain& t = s.trees();

        s.setViewpoint({1000.0, 1000.0, static_cast<double>(kRoot) + 1.0});
        (void)planAndBuild(s);
        CHECK(t.columns().roots().empty() && t.cubes().roots().empty());
    }
}

// A column node's block mesh (terrain_mesh.h) on a made-up tile: heights in
// cells of 8 units, a step, a cliff taller than a slab, and a sea (v0.2.14
// step f: its top opaque water at sea level, nothing translucent).
void testColumnMesh() {
    using cartographer::Grid;
    namespace terra = cartographer::terra;
    constexpr int n = cartographer::kNodeGrid2DSamples, a = cartographer::kApron2D;
    constexpr std::int64_t s = 8;
    const NodeBox box{NodeKind::Column, {1024, 2048, 0}, 9};
    auto heightCells = [](int i, int j) -> std::int64_t {
        if (i < 20) return 0;                // the sea: its top at sea level
        if (i < 40) return 5 + (j % 3);      // rolling land
        return 90;                           // a cliff top, more than a slab above the land
    };
    std::vector<float> top;
    std::vector<cartographer::WorldgenMaterial> mat;
    std::vector<cartographer::SideRun> beneath;
    for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i) {
            const std::int64_t hc = heightCells(i - a, j - a);
            top.push_back(static_cast<float>(hc * s));
            mat.push_back(i - a < 20 ? terra::kWater : terra::kGrass);
            pushSide(beneath, i - a < 20 ? terra::kWater : terra::kDirt);
        }
    const std::array<std::int64_t, 3> origin{box.min.x - a * s, box.min.y - a * s, 0};
    const cartographer::ColumnTop ct = sloped({Grid(origin, s, {n, n, 1}, top), mat, beneath});
    const WorldgenTranslation tr(terra::palette(), testStates());
    const std::vector<WorldMesh> meshes = meshColumnNode(box, ct, tr, testStates());
    // Faces as absolute unit faces (cell, face).
    std::set<std::tuple<int, int, std::int64_t, int>> tops, sides;
    bool inRange = true, translucent = false, coded = true, seaUp = true;
    const StateId water = tr.state(terra::kWater);
    std::uint32_t waterTops = 0;
    for (const WorldMesh& m : meshes) {
        CHECK(m.cellLog2 == 3 && m.origin.x == 1024.0 && m.origin.y == 2048.0);
        const std::int64_t z0 = static_cast<std::int64_t>(m.origin.z) / s;
        CHECK(static_cast<std::int64_t>(m.origin.z) % (64 * s) == 0);
        translucent = translucent || !m.translucentQuads.empty();
        for (std::uint64_t raw : m.quads) {
                const quad::Quad q = quad::unpack(raw);
                if (q.face == orient::PosZ && q.appearance == testStates().appearance(water, orient::PosZ))
                    waterTops += static_cast<std::uint32_t>(q.w * q.h);
                // A coarse mesh (spacing 8): every quad a slope normal (v0.2.15
                // d2); the sea's, away from the coast, straight up.
                coded = coded && quad::normalCode(q) != slope::kNone;
                if (q.face == orient::PosZ && q.cell.x + q.w <= 18) seaUp = seaUp && quad::normalCode(q) == 0x88u;
                inRange = inRange && q.cell.x >= 0 && q.cell.x < 64 && q.cell.y >= 0 && q.cell.y < 64 && q.cell.z >= 0 && q.cell.z < 64;
                for (int u = 0; u < q.w; ++u)
                    for (int v = 0; v < q.h; ++v) {
                        glm::ivec3 c = q.cell;
                        c[quad::kBitAxis[q.face]] += u;
                        c[quad::kRowAxis[q.face]] += v;
                        const auto key = std::make_tuple(c.x, c.y, z0 + c.z, static_cast<int>(q.face));
                        if (q.face == orient::PosZ) CHECK(tops.insert(key).second);  // once each
                        else sides.insert(key);
                    }
            }
    }
    CHECK(inRange && meshes.size() >= 2 && !translucent && coded && seaUp);  // the cliff needs a second slab; the sea is opaque
    // Every column's top, at its height (the sea's at sea level, water).
    for (int j = 0; j < 64; ++j)
        for (int i = 0; i < 64; ++i) {
            const std::int64_t hc = heightCells(i, j);
            CHECK(tops.count({i, j, hc - 1, static_cast<int>(orient::PosZ)}) == 1);
        }
    CHECK(tops.size() == 64 * 64 && waterTops == 20 * 64);
    // The cliff's face down to the land at x = 40, every cell; the land's
    // face down to the sea's top at x = 20.
    for (int j = 0; j < 64; ++j) {
        for (std::int64_t z = heightCells(39, j); z < 90; ++z) CHECK(sides.count({40, j, z, static_cast<int>(orient::NegX)}) == 1);
        for (std::int64_t z = 0; z < heightCells(20, j); ++z) CHECK(sides.count({20, j, z, static_cast<int>(orient::NegX)}) == 1);
    }
    // At the tile's edge, a skirt: a side reaches two cells below the
    // neighbour's top (the apron's: the same heights here), even where the
    // neighbour is as high.
    CHECK(sides.count({63, 10, 90 - 2, static_cast<int>(orient::PosX)}) == 1);
    CHECK(sides.count({63, 10, 90 - 3, static_cast<int>(orient::PosX)}) == 0);
    std::vector<float> lower = top;
    // The far edge (column 64) and the apron beyond it, lower.
    for (int j = 0; j < n; ++j)
        for (int i = a + 64; i < n; ++i) lower[static_cast<std::size_t>(i + n * j)] = 80.0f * s;
    const cartographer::ColumnTop stepped = sloped({Grid(origin, s, {n, n, 1}, lower), mat, beneath});
    std::set<std::int64_t> edge;
    for (const WorldMesh& m : meshColumnNode(box, stepped, tr, testStates())) {
        const std::int64_t z0 = static_cast<std::int64_t>(m.origin.z) / s;
        for (std::uint64_t raw : m.quads) {
            const quad::Quad q = quad::unpack(raw);
            if (q.face != orient::PosX || q.cell.x != 63 || q.cell.y != 10) continue;
            for (int v = 0; v < q.h; ++v) edge.insert(z0 + q.cell.z + v);
        }
    }
    CHECK(!edge.empty() && *edge.begin() == 80 - 2);
}

// A column node's whole-grid far surface (surface_mesh.h; versions.md
// v0.2.15 step c) on a made-up tile of spacing 16: a sloping, rippled land
// and a sea. Every grid sample is a vertex at its height (within half the
// height step), the triangles tile the square counter-clockwise from above,
// each vertex's material is its sample's, and its normal the grid's slope.
void testColumnSurface() {
    using cartographer::Grid;
    namespace terra = cartographer::terra;
    constexpr int n = cartographer::kNodeGrid2DSamples, a = cartographer::kApron2D;
    constexpr std::int64_t s = 16;
    const NodeBox box{NodeKind::Column, {4096, -2048, 0}, 10};
    auto height = [](int i, int j) { return i < 10 ? 0.0 : -3.3 + 2.5 * i + 0.7 * j + 9.0 * std::sin(0.3 * i + 0.2 * j); };
    std::vector<float> rounded, unrounded;
    std::vector<cartographer::WorldgenMaterial> mat;
    std::vector<cartographer::SideRun> beneath;
    for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i) {
            const double h = height(i - a, j - a);
            unrounded.push_back(static_cast<float>(h));
            rounded.push_back(static_cast<float>(s * std::floor(h / s + 0.5)));
            mat.push_back(i - a < 10 ? terra::kWater : terra::kGrass);
            pushSide(beneath, i - a < 10 ? terra::kWater : terra::kDirt);
        }
    const std::array<std::int64_t, 3> origin{box.min.x - a * s, box.min.y - a * s, 0};
    const cartographer::ColumnTop ct = sloped({Grid(origin, s, {n, n, 1}, rounded), mat, beneath, unrounded});
    const WorldgenTranslation tr(terra::palette(), testStates());
    const WorldMesh m = meshColumnSurface(box, ct, tr, testStates(), -1.0);
    CHECK(m.quads.empty() && m.translucentQuads.empty() && m.cutoutQuads.empty());
    CHECK(m.cellLog2 == 4 && m.origin.x == 4096.0 && m.origin.y == -2048.0);
    double lo = 1e30, hi = -1e30;
    for (int j = 0; j <= 64; ++j)
        for (int i = 0; i <= 64; ++i) lo = std::min(lo, height(i, j)), hi = std::max(hi, height(i, j));
    // Its bounds: the grid's footprint, and its heights above the origin.
    const MeshBounds bounds = meshBounds(m);
    CHECK(m.origin.z == std::floor(lo) && bounds.lo.x == 0.0f && bounds.lo.y == 0.0f && bounds.hi.x == 64.0f * 16.0f && bounds.hi.y == 64.0f * 16.0f);
    CHECK(std::abs(bounds.lo.z - (lo - m.origin.z)) <= surface::kHeightStep && std::abs(bounds.hi.z - (hi - m.origin.z)) <= surface::kHeightStep);
    CHECK(m.surfaceVertices.size() == 65 * 65 && m.surfaceIndices.size() == 3 * 2 * 64 * 64);
    bool heights = true, places = true, materials = true, normals = true;
    for (int j = 0; j <= 64; ++j)
        for (int i = 0; i <= 64; ++i) {
            const surface::Vertex v = surface::unpack(m.surfaceVertices[static_cast<std::size_t>(i + 65 * j)]);
            places = places && v.x == i && v.y == j;
            const double z = m.origin.z + v.height * surface::kHeightStep;
            heights = heights && std::abs(z - static_cast<double>(static_cast<float>(height(i, j)))) <= surface::kHeightStep / 2 + 1e-9;
            const StateId want = tr.state(i < 10 ? terra::kWater : terra::kGrass);
            materials = materials && v.material < m.surfaceAppearances.size() &&
                        m.surfaceAppearances[v.material] == testStates().appearance(want, orient::PosZ);
            auto hf = [&](int x, int y) { return static_cast<double>(static_cast<float>(height(x, y))); };
            const glm::dvec3 slope(-(hf(i + 1, j) - hf(i - 1, j)) / (2.0 * s), -(hf(i, j + 1) - hf(i, j - 1)) / (2.0 * s), 1.0);
            const glm::dvec3 got = surface::decodeNormal(v.nx, v.ny);
            normals = normals && glm::dot(got, slope / std::sqrt(glm::dot(slope, slope))) > 0.9995;
        }
    CHECK(places && heights && materials && normals);
    // The triangles: counter-clockwise from above, covering the square once
    // (their areas add up to it; none outside it).
    double area = 0.0;
    bool ccw = true;
    for (std::size_t t = 0; t < m.surfaceIndices.size(); t += 3) {
        glm::dvec2 p[3];
        for (int k = 0; k < 3; ++k) {
            const surface::Vertex v = surface::unpack(m.surfaceVertices[m.surfaceIndices[t + static_cast<std::size_t>(k)]]);
            p[k] = {v.x, v.y};
        }
        const double cross = (p[1].x - p[0].x) * (p[2].y - p[0].y) - (p[1].y - p[0].y) * (p[2].x - p[0].x);
        ccw = ccw && cross > 0.0;
        area += cross / 2.0;
    }
    CHECK(ccw && area == 64.0 * 64.0);
    // The normal's encoding round trip, over the upper hemisphere and below.
    bool trip = true;
    for (const glm::dvec3 nrm : {glm::dvec3(0, 0, 1), glm::dvec3(0.6, -0.8, 0), glm::dvec3(-0.3, 0.2, 0.93), glm::dvec3(0.5, 0.5, -0.7)}) {
        std::uint32_t x = 0, y = 0;
        surface::encodeNormal(nrm, x, y);
        trip = trip && glm::dot(surface::decodeNormal(x, y), nrm / std::sqrt(glm::dot(nrm, nrm))) > 0.999;
    }
    CHECK(trip && surface::unpack(surface::pack({64, 63, 255, 0xFFFF, 7, 250})) == surface::Vertex{64, 63, 255, 0xFFFF, 7, 250});

    // Bisected (step d), at tolerances from tight to loose: the grid within
    // the tolerance of the mesh at every sample (plus half a height step,
    // its rounding), the square tiled counter-clockwise, no vertex inside
    // another triangle's edge (no cracks within the node), fewer triangles
    // as the tolerance grows, and the sea's flat part in few.
    std::size_t last = m.surfaceIndices.size() / 3;
    for (const double tol : {0.25, 2.0, 8.0, 40.0}) {
        const WorldMesh b = meshColumnSurface(box, ct, tr, testStates(), tol);
        std::vector<glm::dvec3> p;  // (x, y, z) per vertex, in samples and units
        std::set<std::pair<int, int>> at;
        for (std::uint64_t raw : b.surfaceVertices) {
            const surface::Vertex v = surface::unpack(raw);
            p.push_back({v.x, v.y, b.origin.z + v.height * surface::kHeightStep});
            at.insert({v.x, v.y});
        }
        double worst = 0.0, covered = 0.0;
        bool ccwB = true, conforming = true, inRange = true;
        for (std::size_t k = 0; k < b.surfaceIndices.size(); k += 3) {
            const glm::dvec3 q0 = p[b.surfaceIndices[k]], q1 = p[b.surfaceIndices[k + 1]], q2 = p[b.surfaceIndices[k + 2]];
            const double twice = (q1.x - q0.x) * (q2.y - q0.y) - (q1.y - q0.y) * (q2.x - q0.x);
            ccwB = ccwB && twice > 0.0;
            covered += twice / 2.0;
            for (int y = 0; y <= 64; ++y)
                for (int x = 0; x <= 64; ++x) {
                    const double wa = ((q1.x - x) * (q2.y - y) - (q1.y - y) * (q2.x - x)) / twice;
                    const double wb = ((q2.x - x) * (q0.y - y) - (q2.y - y) * (q0.x - x)) / twice;
                    const double wc = 1.0 - wa - wb;
                    if (wa < -1e-9 || wb < -1e-9 || wc < -1e-9) continue;
                    const double grid = static_cast<double>(static_cast<float>(height(x, y)));
                    worst = std::max(worst, std::abs(grid - (wa * q0.z + wb * q1.z + wc * q2.z)));
                }
            // Each edge's lattice points between its ends: none a vertex.
            const glm::dvec3 corners[3] = {q0, q1, q2};
            for (int e = 0; e < 3; ++e) {
                const glm::dvec3 u = corners[e], w = corners[(e + 1) % 3];
                const int steps = static_cast<int>(std::max(std::abs(w.x - u.x), std::abs(w.y - u.y)));
                for (int q = 1; q < steps; ++q) {
                    const int x = static_cast<int>(u.x + (w.x - u.x) * q / steps), y = static_cast<int>(u.y + (w.y - u.y) * q / steps);
                    conforming = conforming && !at.count({x, y});
                }
            }
            inRange = inRange && std::min({q0.x, q0.y, q1.x, q1.y, q2.x, q2.y}) >= 0 && std::max({q0.x, q0.y, q1.x, q1.y, q2.x, q2.y}) <= 64;
        }
        const std::size_t tris = b.surfaceIndices.size() / 3;
        CHECK(worst <= tol + surface::kHeightStep / 2 + 1e-6 && ccwB && conforming && inRange && covered == 64.0 * 64.0);
        CHECK(tris <= last && b.surfaceVertices.size() < 65 * 65);
        last = tris;
    }
    CHECK(last < 2 * 64 * 64 / 10);  // the loosest: a tenth of the whole grid at most
    // A flat tile (open sea): two triangles, four vertices.
    std::vector<float> flat(static_cast<std::size_t>(n * n), 0.0f);
    std::vector<cartographer::WorldgenMaterial> sea(static_cast<std::size_t>(n * n), terra::kWater);
    const cartographer::ColumnTop open = sloped({Grid(origin, s, {n, n, 1}, flat), sea, sidesOf(sea), flat});
    const WorldMesh f = meshColumnSurface(box, open, tr, testStates(), 0.0);
    CHECK(f.surfaceIndices.size() == 6 && f.surfaceVertices.size() == 4 && f.origin.z == 0.0);
    // A tile spanning more than 16 bits of eighths (the sea at 0 and a peak
    // at the 8,192 ceiling): no failure; the top kept, the lowest clamped up.
    std::vector<float> tall(static_cast<std::size_t>(n * n), 0.0f);
    for (int j = 0; j < n; ++j)
        for (int i = n / 2; i < n; ++i) tall[static_cast<std::size_t>(i + n * j)] = static_cast<float>(terra::kSurfaceCeiling);
    const cartographer::ColumnTop peak = sloped({Grid(origin, s, {n, n, 1}, tall), sea, sidesOf(sea), tall});
    const WorldMesh c = meshColumnSurface(box, peak, tr, testStates(), 0.0);
    std::uint32_t top = 0, bottom = surface::kMaxHeight;
    for (const std::uint64_t w : c.surfaceVertices) {
        top = std::max(top, surface::unpack(w).height);
        bottom = std::min(bottom, surface::unpack(w).height);
    }
    CHECK(c.origin.z + top * surface::kHeightStep == terra::kSurfaceCeiling && bottom == 0 && c.origin.z > 0.0);
}

// Far surfaces' skirts (surface_mesh.h; octree tuning, the 2D's gaps). On a
// made-up tile: the mesh without them is as before; with them the same
// triangles plus a flap along each border, each border vertex copied lowered
// by at least the minimum, the flaps facing out (counter-clockwise from
// outside the node), the tile's own triangles unchanged and its vertices'
// heights too. Then at far-field.json's camera and mountains', no shared
// border between two drawn far surfaces left open: wherever one stands above
// its neighbour, its skirt reaches the difference.
void testFarSurfaceSkirts() {
    using cartographer::Grid;
    namespace terra = cartographer::terra;
    constexpr int n = cartographer::kNodeGrid2DSamples, a = cartographer::kApron2D;
    constexpr std::int64_t s = 16;
    const NodeBox box{NodeKind::Column, {4096, -2048, 0}, 10};
    auto height = [](int i, int j) { return 50.0 + 6.0 * std::sin(0.4 * i) + 4.0 * std::cos(0.3 * j) + (i == 64 ? 20.0 : 0.0); };
    std::vector<float> rounded, unrounded;
    std::vector<cartographer::WorldgenMaterial> mat;
    for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i) {
            const double h = height(i - a, j - a);
            unrounded.push_back(static_cast<float>(h));
            rounded.push_back(static_cast<float>(s * std::floor(h / s + 0.5)));
            mat.push_back(terra::kGrass);
        }
    const std::array<std::int64_t, 3> origin{box.min.x - a * s, box.min.y - a * s, 0};
    const cartographer::ColumnTop ct = sloped({Grid(origin, s, {n, n, 1}, rounded), mat, sidesOf(mat), unrounded});
    const WorldgenTranslation tr(terra::palette(), testStates());
    const double tol = 3.0;
    const WorldMesh plain = meshColumnSurface(box, ct, tr, testStates(), tol);
    const WorldMesh skirted = meshColumnSurface(box, ct, tr, testStates(), tol, true);
    // Its own triangles come first, unchanged; the vertices after the plain
    // ones are the skirts' (heights relative to each mesh's own origin).
    CHECK(skirted.surfaceVertices.size() > plain.surfaceVertices.size() && skirted.surfaceIndices.size() > plain.surfaceIndices.size());
    CHECK(std::equal(plain.surfaceIndices.begin(), plain.surfaceIndices.end(), skirted.surfaceIndices.begin()));
    bool same = true;
    for (std::size_t k = 0; k < plain.surfaceVertices.size(); ++k) {
        const surface::Vertex p = surface::unpack(plain.surfaceVertices[k]), q = surface::unpack(skirted.surfaceVertices[k]);
        same = same && p.x == q.x && p.y == q.y && p.material == q.material && p.nx == q.nx && p.ny == q.ny &&
               std::abs((plain.origin.z + p.height * surface::kHeightStep) - (skirted.origin.z + q.height * surface::kHeightStep)) < 1e-9;
    }
    CHECK(same);
    // Each skirt vertex a copy of a border vertex, at least kMinSkirt lower;
    // each flap's triangles face outward (counter-clockwise from outside) and
    // hang from the border.
    bool copies = true, lowered = true, outward = true, hangs = true;
    for (std::size_t k = plain.surfaceVertices.size(); k < skirted.surfaceVertices.size(); ++k) {
        const surface::Vertex v = surface::unpack(skirted.surfaceVertices[k]);
        copies = copies && (v.x == 0 || v.x == 64 || v.y == 0 || v.y == 64);
        bool found = false;
        for (std::size_t t = 0; t < plain.surfaceVertices.size(); ++t) {
            const surface::Vertex p = surface::unpack(plain.surfaceVertices[t]);
            if (p.x != v.x || p.y != v.y) continue;
            found = true;
            lowered = lowered && (plain.origin.z + p.height * surface::kHeightStep) - (skirted.origin.z + v.height * surface::kHeightStep) >=
                                     kMinSkirt - 1e-9;
        }
        copies = copies && found;
    }
    for (std::size_t t = plain.surfaceIndices.size(); t < skirted.surfaceIndices.size(); t += 3) {
        glm::dvec3 p[3];
        for (int k = 0; k < 3; ++k) {
            const surface::Vertex v = surface::unpack(skirted.surfaceVertices[skirted.surfaceIndices[t + static_cast<std::size_t>(k)]]);
            p[k] = {v.x * 16.0, v.y * 16.0, skirted.origin.z + v.height * surface::kHeightStep};
        }
        const glm::dvec3 nrm = glm::cross(p[1] - p[0], p[2] - p[0]);
        // On the border: all three at x = 0 or 1,024, or at y = 0 or 1,024; outward there
        // (the west and south: toward lower x or y).
        const bool west = p[0].x == 0 && p[1].x == 0 && p[2].x == 0, east = p[0].x == 1024 && p[1].x == 1024 && p[2].x == 1024;
        const bool south = p[0].y == 0 && p[1].y == 0 && p[2].y == 0, north = p[0].y == 1024 && p[1].y == 1024 && p[2].y == 1024;
        hangs = hangs && (west || east || south || north);
        outward = outward && ((west && nrm.x < 0) || (east && nrm.x > 0) || (south && nrm.y < 0) || (north && nrm.y > 0));
    }
    CHECK(copies && lowered && outward && hangs);
    // A flat tile (open sea): the minimum skirt, four flaps of a segment each.
    std::vector<float> flat(static_cast<std::size_t>(n * n), 0.0f);
    std::vector<cartographer::WorldgenMaterial> sea(static_cast<std::size_t>(n * n), terra::kWater);
    const cartographer::ColumnTop open = sloped({Grid(origin, s, {n, n, 1}, flat), sea, sidesOf(sea), flat});
    const WorldMesh f = meshColumnSurface(box, open, tr, testStates(), 0.0, true);
    CHECK(f.surfaceIndices.size() == 6 + 4 * 6 && f.surfaceVertices.size() == 4 + 4 * 2);
    // No border left open, at two places.
    const CrackReport far = assessCracks("", WorldPos{}, false);
    CHECK(far.borders > 100 && far.uncovered == 0);
    const CrackReport mountains = assessCracks("01M9N6VRF00QFP59ZJ7EM5Q9WH", WorldPos{-119613561.9, 485084345.6, 6152.1}, false);
    CHECK(mountains.borders > 100 && mountains.uncovered == 0);
}

// Slope normals for coarse blocks (slope_normal.h; v0.2.15 step d2): the
// code's round trip (straight up exact, any direction within its
// resolution, 0 none); a coarse Brick's normals from its smoothed cells (a
// flat ground straight up, a ramp tilted down its slope); the bitmask
// mesher carrying them in bits 33–40 and merging only where they match;
// the 2D block mesher's coarse quads carrying their columns'.
void testSlopeNormals() {
    namespace terra = cartographer::terra;
    CHECK(slope::encode({0, 0, 1}) == 0x88u && slope::decode(0x88u) == glm::dvec3(0, 0, 1) && slope::encode({0, 0, 0}) == slope::kNone);
    bool trip = true;
    for (const glm::dvec3 n : {glm::dvec3(1, 0, 1), glm::dvec3(-0.3, 0.5, 0.8), glm::dvec3(0, -1, 0.1), glm::dvec3(0.2, 0.1, -1)}) {
        const std::uint32_t c = slope::encode(n);
        trip = trip && c != slope::kNone && glm::dot(slope::decode(c), glm::normalize(n)) > std::cos(0.25);
    }
    CHECK(trip);
    // A Brick: stone below z = 20 + x / 2 (a ramp rising along +x), air above.
    const WorldgenTranslation tr(terra::palette(), testStates());
    const StateId stone = tr.state(terra::kStone);
    auto brick = makePaletteBrick<StateId>(1);
    brick->append(kAirState);
    brick->append(stone);
    auto ground = [](int x, int y) { return y < 32 ? 20 : 20 + x / 2; };  // flat for y < 32, the ramp beyond
    for (int z = 0; z < 64; ++z)
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x) brick->setIndex(static_cast<std::uint32_t>(brickCellIndex(x, y, z)), z < ground(x, y) ? 1u : 0u);
    const std::vector<std::uint8_t> normals = slope::ofBrick(*brick, testStates());
    auto normalAt = [&](int x, int y) { return normals[brickCellIndex(x, y, ground(x, y) - 1)]; };
    const glm::dvec3 rampN = glm::normalize(glm::dvec3(-0.5, 0, 1));
    CHECK(normalAt(30, 10) == 0x88u && normals[brickCellIndex(30, 10, 5)] == slope::kNone);  // flat; buried
    bool ramp = true;
    for (int x = 8; x < 56; ++x) ramp = ramp && glm::dot(slope::decode(normalAt(x, 48)), rampN) > std::cos(0.3);
    CHECK(ramp);
    // Meshed with them: normals never split a merge, so
    // the quads are those meshed without, each carrying its cells' average;
    // the flat part's top is straight up.
    WorldMesh m;
    const MeshContext ctx{registry(), testStates()};
    bitmaskMeshPalette(*brick, ctx, true, m, normals.data());
    WorldMesh plain;
    bitmaskMeshPalette(*brick, ctx, true, plain);
    bool same = m.quads.size() == plain.quads.size(), carried = true, flatTop = false, none = true;
    for (std::size_t i = 0; i < m.quads.size() && same; ++i) {
        quad::Quad q = quad::unpack(m.quads[i]);
        const std::uint32_t code = quad::normalCode(q);
        slope::Average mean;
        for (int r = 0; r < q.h; ++r)
            for (int b = 0; b < q.w; ++b) {
                glm::ivec3 c = q.cell;
                c[quad::kBitAxis[static_cast<int>(q.face)]] += b;
                c[quad::kRowAxis[static_cast<int>(q.face)]] += r;
                mean.add(normals[brickCellIndex(c.x, c.y, c.z)]);
            }
        carried = carried && q.appearance == testStates().appearance(stone, q.face) && code == mean.code();
        flatTop = flatTop || (q.face == orient::PosZ && code == 0x88u && q.w * q.h >= 32 * 16);
        // Without normals, none (full detail: the bits stay frame bits).
        none = none && quad::normalCode(quad::unpack(plain.quads[i])) == 0;
        quad::setNormalCode(q, 0);
        same = quad::pack(q) == plain.quads[i];
    }
    CHECK(same && carried && flatTop && none);
    CHECK(!quad::slopeNormals(0) && quad::slopeNormals(1));
}

// Seam normals (octree step 5b: the seams were the
// slope normals'): on rolling, steep and rugged made-up ground, each coarse
// top's normal against the mean of the fine ones on its block's four
// columns' tops, in degrees: the coarse Brick's own (before) and the fine
// Brick's field's (slope::ofCoarse, after), under 0.6 of before. And caps
// carry the field's codes, not none.
void testSeamNormals() {
    namespace terra = cartographer::terra;
    const WorldgenTranslation tr(terra::palette(), testStates());
    const StateId stone = tr.state(terra::kStone);
    struct Ground {
        const char* name;
        double (*z)(int x, int y);
    };
    const Ground grounds[] = {
        {"rolling", [](int x, int y) { return 30.0 + 8.0 * std::sin(x / 9.0) + 6.0 * std::cos(y / 7.0); }},
        {"steep", [](int x, int y) { return 30.0 + 14.0 * std::sin(x / 6.0) + 10.0 * std::cos(y / 5.0); }},
        {"rugged", [](int x, int y) { return 30.0 + 20.0 * std::sin(x / 5.0) * std::cos(y / 4.0); }},
    };
    for (const Ground& g : grounds) {
    auto ground = g.z;
    auto fine = makePaletteBrick<StateId>(1);
    fine->append(kAirState);
    fine->append(stone);
    std::vector<cartographer::WorldgenMaterial> fineCells(kBrickCells, cartographer::kWorldgenAir);
    for (int z = 0; z < 64; ++z)
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x)
                if (z < ground(x, y)) {
                    fine->setIndex(static_cast<std::uint32_t>(brickCellIndex(x, y, z)), 1u);
                    fineCells[brickCellIndex(x, y, z)] = terra::kStone;
                }
    auto coarse = makePaletteBrick<StateId>(1);
    coarse->append(kAirState);
    coarse->append(stone);
    const auto fineBrick = cartographer::buildBrick(fineCells);
    const std::vector<cartographer::WorldgenMaterial> coarseCells = sub_cubes::downsample(*fineBrick);
    for (std::uint32_t i = 0; i < kBrickCells; ++i)
        if (coarseCells[i] != cartographer::kWorldgenAir) coarse->setIndex(i, 1u);
    const slope::Field field(*fine, testStates());
    const std::vector<std::uint8_t> fineN = slope::ofBrick(field), before = slope::ofBrick(*coarse, testStates()),
                                     after = slope::ofCoarse(field, *coarse, testStates());
    auto top = [](auto at, int x, int y, int zMax) {
        for (int z = zMax - 1; z >= 0; --z)
            if (at(x, y, z)) return z;
        return -1;
    };
    double sumBefore = 0.0, sumAfter = 0.0, worstAfter = 0.0;
    int n = 0;
    for (int y = 2; y < 30; ++y)  // clear of the Bricks' edges, where the box is clamped
        for (int x = 2; x < 30; ++x) {
            const int cz = top([&](int a, int b, int c) { return coarseCells[brickCellIndex(a, b, c)] != cartographer::kWorldgenAir; }, x, y, 32);
            // The fine reference: the mean of the block's four columns' top normals.
            slope::Average mean;
            bool tops = true;
            for (int dy = 0; dy < 2; ++dy)
                for (int dx = 0; dx < 2; ++dx) {
                    const int fz = top([&](int a, int b, int c) { return fineCells[brickCellIndex(a, b, c)] != cartographer::kWorldgenAir; },
                                       2 * x + dx, 2 * y + dy, 64);
                    tops = tops && fz >= 0;
                    if (fz >= 0) mean.add(fineN[brickCellIndex(2 * x + dx, 2 * y + dy, fz)]);
                }
            if (cz < 0 || !tops) continue;
            const std::uint32_t f = mean.code();
            const std::uint8_t b = before[brickCellIndex(x, y, cz)], a = after[brickCellIndex(x, y, cz)];
            if (f == slope::kNone || b == slope::kNone || a == slope::kNone) continue;
            auto deg = [](std::uint32_t p, std::uint32_t q) {
                return std::acos(std::clamp(glm::dot(slope::decode(p), slope::decode(q)), -1.0, 1.0)) * 180.0 / 3.14159265358979;
            };
            sumBefore += deg(b, f);
            sumAfter += deg(a, f);
            worstAfter = std::max(worstAfter, deg(a, f));
            ++n;
        }
    const double meanBefore = sumBefore / std::max(n, 1), meanAfter = sumAfter / std::max(n, 1);
    // ofCoarse's fast block sums against the field's block code, cell by cell
    // (the same gradient up to the order of a floating-point sum).
    int exposedCoarse = 0, codeDiffers = 0;
    for (int z = 0; z < 32; ++z)
        for (int y = 0; y < 32; ++y)
            for (int x = 0; x < 32; ++x) {
                const std::uint8_t got = after[brickCellIndex(x, y, z)];
                if (got == slope::kNone) continue;
                ++exposedCoarse;
                codeDiffers += got != field.blockCode({x, y, z}) ? 1 : 0;
            }
    CHECK(exposedCoarse > 500 && codeDiffers * 200 <= exposedCoarse);  // a rounding flips one now and then
    // Caps with the field's codes.
    WorldMesh fc, cc;
    auto appearance = [](cartographer::WorldgenMaterial, int face) { return static_cast<std::uint32_t>(face); };
    sub_cubes::addFineCaps(fc, *fineBrick, coarseCells, appearance, [&](glm::ivec3 c) { return field.code(c); });
    sub_cubes::addCaps(cc, *fineBrick, coarseCells, appearance, [&](glm::ivec3 c) { return field.blockCode(c); });
    int caps = 0, coded = 0;
    for (const WorldMesh* m : {&fc, &cc})
        for (std::uint64_t raw : m->quads) ++caps, coded += quad::normalCode(quad::unpack(raw)) != slope::kNone ? 1 : 0;
    CHECK(n > 500 && meanAfter < 0.6 * meanBefore && caps > 0 && coded == caps);
    std::printf("  seam normals, %s: %d coarse tops, mean angle to the fine normals %.1f deg from the coarse Brick, %.1f from the fine field (worst %.1f); %d caps, %d with a slope normal; "
                "block sums against the block code: %d of %d codes differ\n",
                g.name, n, meanBefore, meanAfter, worstAfter, caps, coded, codeDiffers, exposedCoarse);
    }
}

// Far surfaces' tolerance (far_tolerance.h; v0.2.15 steps d and i): growing
// with distance and node size; a node drawn no nearer than the level rule or
// the early stop allows; the early stop by density and distance alone (the level
// rule's spacing over the contrast), never for nodes whose children
// are blocks; the contrast 1 at the eye, at its floor from the view radius.
void testFarTolerance() {
    namespace ft = far_tolerance;
    const double k = SurveyorRules{}.levelK, px = SurveyorRules{}.farPixels;
    const ft::LevelRule one{k, k, 0.0};  // one rule throughout (as before octree step 6b)
    CHECK(ft::at(1000.0, px) < ft::at(2000.0, px));
    CHECK(ft::at(1000.0, 2.0 * px) == 2.0 * ft::at(1000.0, px));
    CHECK(ft::contrast(0.0) == 1.0 && ft::contrast(1e9) == ft::kMinContrast && ft::contrast(131072.0) == ft::kMinContrast);
    CHECK(std::abs(ft::contrast(65536.0) - 0.25) < 1e-12 && ft::contrast(32768.0) > ft::contrast(65536.0));
    double prev = 0.0;
    bool grows = true, bounded = true;
    for (int log2 = 9; log2 < cartographer::kRootLog2; ++log2) {  // far surfaces from 512 units (spacing 8)
        const double spacing = static_cast<double>(std::int64_t{1} << log2) / 64.0, level = k * spacing;
        const double near = ft::nearestDrawn(log2, one);
        bounded = bounded && near <= level && near > 0.0;
        // At its nearest it either stops or is the level rule's, and there
        // the spacing is the level rule's over the contrast.
        bounded = bounded && (near == level || (ft::stops(log2, near * 1.0001, one) && !ft::stops(log2, near * 0.999, one)));
        if (near < level) bounded = bounded && std::abs(spacing - near / (k * ft::contrast(near))) < 1e-6 * spacing;
        if (log2 > 10) grows = grows && ft::forNode(log2, one, px) > prev;
        prev = ft::forNode(log2, one, px);
    }
    CHECK(grows && bounded);
    // Triangles from the handover (the default, blockSpacingMax 4):
    // 1,024-unit nodes' children are surfaces, so they may stop; 512-unit
    // ones split into blocks, so never.
    CHECK(ft::stops(10, 1e9, one) && !ft::stops(9, 1e9, one) && ft::nearestDrawn(9, one) == k * 8.0);
    // Without haze (near), only the level rule: a 2¹⁵ node (spacing 512)
    // not at half the level rule's distance.
    CHECK(!ft::stops(15, 0.5 * k * 512.0, one));
    // Blocks to the 8-unit rung (8): 1,024-unit nodes split into blocks.
    CHECK(!ft::stops(10, 1e9, one, 8) && ft::nearestDrawn(10, one, 8) == k * 16.0);
    // The far rule (octree step 6b, the defaults: d / 64√2 from the
    // handover): 512-unit nodes (spacing 8, the cap) first drawn at the
    // handover as before; 1,024-unit ones (16) at 1,448, with the 3D's
    // 16-unit cells, not at 2,048; 2,048-unit ones at 2,896, not 4,096; each
    // later node a doubling on, the early stop no later than the rule.
    const ft::LevelRule far = SurveyorRules{}.levelRule();
    CHECK(far.k == 128.0 && std::abs(far.kFar - 64.0 * std::numbers::sqrt2) < 1e-9 && far.from == 1024.0);
    CHECK(ft::nearestDrawn(9, far) == 1024.0 && std::abs(far.distanceFor(16.0) - 1024.0 * std::numbers::sqrt2) < 1e-6 &&
          std::abs(far.distanceFor(32.0) - 2048.0 * std::numbers::sqrt2) < 1e-6);
    bool farBounded = true;
    for (int log2 = 10; log2 < cartographer::kRootLog2; ++log2) {
        const double spacing = static_cast<double>(std::int64_t{1} << log2) / 64.0;
        farBounded = farBounded && ft::nearestDrawn(log2, far) <= far.distanceFor(spacing) && ft::nearestDrawn(log2, far) <= ft::nearestDrawn(log2, one);
    }
    CHECK(farBounded);
}


}  // namespace

// 2 units over the ground at landViewpoint's column: the surface there, from
// the fields of the smallest 2D node made over it, planned from there (the
// root's tops are rounded to 1,024 units, too coarse; a node's bounds are
// loose on steep ground).
WorldPos groundViewpoint(const std::string& seed) {
    SurveyorRules flat;
    flat.threeD = false;
    Surveyor ps(seed);
    ps.setRules(flat);
    const WorldPos land = landViewpoint(ps);
    const auto cx = static_cast<std::int64_t>(std::floor(land.x)), cy = static_cast<std::int64_t>(std::floor(land.y));
    std::optional<double> ground;
    int groundLog2 = 99;
    ps.setVisitor([&](TerrainNodeId, const cartographer::NodeData& d) {
        const cartographer::NodeBox& b = d.box();
        const std::int64_t size = std::int64_t{1} << b.log2Size;
        if (b.kind != NodeKind::Column || b.log2Size >= groundLog2 || cx < b.min.x || cy < b.min.y || cx >= b.min.x + size ||
            cy >= b.min.y + size)
            return;
        const std::int64_t step = size / kChunkSize;
        const cartographer::TerrainInputs in{b, d.fields()};
        ground = cartographer::surfaceAt(in, static_cast<int>((cx - b.min.x) / step) + cartographer::kApron2D,
                                         static_cast<int>((cy - b.min.y) / step) + cartographer::kApron2D);
        groundLog2 = b.log2Size;
    });
    ps.setViewpoint(land);
    (void)planAndBuild(ps);
    CHECK(ground.has_value());
    return {land.x, land.y, ground.value_or(0.0) + 2.0};
}

// The octree: around a viewpoint on the ground, the
// chunks made are the eager ones (checkOctree): the 3×3×3 seed; building again makes
// nothing; far above the ground no chunk is made; and moving a root away
// removes the octree.
void testOctree() {
    SurveyorRules rules;
    rules.rungRadius = 96.0;  // a small sphere: the test's cost
    Surveyor s("3d test");
    Terrain& t = SurveyorTestAccess::trees(s);  // tree-level setup
    const WorldPos vp = groundViewpoint("3d test");
    s.setRules(rules);
    s.setViewpoint(vp);
    BuildStats b;
    (void)planAndBuild(s, &b);
    CHECK(b.idle && !t.cubes().roots().empty() && nodeCount(t, NodeKind::Cube) > 0);
    int made = 0;
    checkOctree(t, &made);
    CHECK(made > 0 && made <= 27 && b.chunksMade > 0);
    // Marking out again settles it: a node split toward the eager chunks
    // and made certain (air above the ground) has its unmade children
    // merged, adding none and making nothing; after that, marking out and
    // building change nothing.
    const PlanStats settle = s.plan();
    CHECK(settle.childrenAdded == 0 && s.build().requests == 0);
    const PlanStats again = s.plan();
    CHECK(again.childrenAdded == 0 && again.merges == 0 && s.build().requests == 0);
    std::printf("  octree: %d cube nodes, %d chunks made, %d requests, %.0f ms\n", nodeCount(t, NodeKind::Cube), made, b.cubeRequests,
                b.milliseconds);
    // 2,000 units up: the octree is there, but no chunk is made (the seed's
    // are in air).
    {
        Surveyor hs("3d test");
        const Terrain& high = hs.trees();
        hs.setRules(rules);
        hs.setViewpoint({vp.x, vp.y, vp.z + 2000.0});
        BuildStats hb;
        (void)planAndBuild(hs, &hb);
        CHECK(!high.cubes().roots().empty() && hb.chunksMade == 0 && hb.idle);
    }
    // Far away (a root over), the octree moves with the viewpoint.
    s.setViewpoint({vp.x + static_cast<double>(kRoot), vp.y, vp.z});
    (void)s.plan();
    // The old roots held made chunks: retiring, until released (nothing drawn here).
    CHECK(t.release([](TerrainNodeId) { return false; }) > 0);
    CHECK(!t.cubes().roots().empty());  // all near the new viewpoint (below), so the old ones went
    for (TerrainNodeId r : t.cubes().roots()) CHECK(centreDistance(t.node(r).box, {vp.x + static_cast<double>(kRoot), vp.y, vp.z}) < rules.reach3D);
}

// Hysteresis (v0.2.16 step a; acceptance 2): a viewpoint moved back and
// forth across a split boundary by less than the margin changes nothing.
// The spot: the first chunk centre along x (from the ground's) where the
// same motion with no hysteresis does change the plan (a boundary is
// crossed), so the test can't pass vacuously; the motion stays inside one
// chunk, so the eager chunks don't move. Planning alone (nothing built).
void testHysteresis() {
    constexpr double kSwing = 12.0;  // under every margin at h = 1/8 (the nearest boundary, 256, keeps 32)
    const WorldPos ground = groundViewpoint("hysteresis test");
    const auto churn = [&](double h, const WorldPos& at) {
        SurveyorRules rules;
        rules.hysteresis = h;
        Surveyor s("hysteresis test");
        s.setRules(rules);
        s.setViewpoint(at);
        (void)s.plan();
        for (double dx : {kSwing, -kSwing}) {  // the first swing to each end may split what wasn't (then it is kept)
            s.setViewpoint({at.x + dx, at.y, at.z});
            (void)s.plan();
        }
        int changes = 0;
        for (int i = 0; i < 4; ++i)
            for (double dx : {-kSwing, kSwing}) {
                s.setViewpoint({at.x + dx, at.y, at.z});
                const PlanStats p = s.plan();
                changes += p.merges + p.childrenAdded + p.rootsAdded + p.rootsRemoved;
            }
        return changes;
    };
    const double x0 = std::floor(ground.x / 64.0) * 64.0 + 32.0;
    WorldPos at{x0, ground.y, ground.z};
    int without = 0;
    for (int k = 0; k < 64 && without == 0; ++k) {
        at = {x0 + 64.0 * k, ground.y, ground.z};
        without = churn(0.0, at);
    }
    CHECK(without > 0);
    const int with = churn(SurveyorRules{}.hysteresis, at);
    CHECK(SurveyorRules{}.hysteresis > 0.0 && with == 0);
    std::printf("  hysteresis: swinging ±%.0f at (%.0f, %.0f): %d plan changes without, %d with h = %.3f\n", kSwing, at.x, at.y,
                without, with, SurveyorRules{}.hysteresis);
}

// The view as the viewpoint moves (v0.2.12): walked in steps, built within
// a small budget a frame, with uploads installed late. Every frame: no
// drawn column node has a drawn ancestor, each root is covered once by
// drawn column nodes, and no column node is drawn with a drawn chunk over
// it. Settled, the trees' shape is the one marked out fresh at the end, the
// octree holds what it should (checkOctree), and only live nodes' items are
// drawn, at their latest version.
void testView() {
    const std::string seed = "replan test";
    SurveyorRules rules;
    rules.rungRadius = 96.0;  // a small sphere: the test's cost
    // No hysteresis: the shape at the end is compared with a fresh plan's,
    // which only a plan that is a pure function of the viewpoint matches
    // (the hysteresis's own test is testHysteresis).
    rules.hysteresis = 0.0;
    Surveyor viewSurveyor(seed, rules);
    SurveyorDraw& view = viewSurveyor.enableDrawing(registry(), 1);
    std::map<std::uint32_t, std::uint64_t> installed;  // the renderer's side
    std::map<std::uint32_t, bool> drawn;
    std::vector<TerrainNodeId> drawnNodes;
    std::vector<SurveyorDraw::Upload> queue;
    auto installSome = [&](std::size_t n) {
        std::size_t k = 0;
        for (; k < queue.size() && k < n; ++k) {
            std::uint64_t& v = installed[queue[k].item];
            v = std::max(v, queue[k].version);
        }
        queue.erase(queue.begin(), queue.begin() + static_cast<std::ptrdiff_t>(k));
    };
    int keptChecks = 0, keptWrong = 0;
    auto applyFlags = [&] {
        const SurveyorDraw::Installed inst = [&](std::uint32_t item) {
            const auto it = installed.find(item);
            return it == installed.end() ? std::uint64_t{0} : it->second;
        };
        for (const auto& [item, d] : view.drawFlags(inst, &drawnNodes)) drawn[item] = d;
        // The kept state (v0.2.16 step b3) equals the state worked out in
        // full: every item's, and the nodes drawn.
        std::vector<TerrainNodeId> fullNodes;
        std::map<std::uint32_t, bool> full;
        for (const auto& [item, d] : view.drawFlagsFull(inst, &fullNodes)) full[item] = d;
        ++keptChecks;
        for (const auto& [item, d] : full) {
            const auto it = drawn.find(item);
            if (it == drawn.end() || it->second != d) ++keptWrong;
        }
        std::vector<TerrainNodeId> a = drawnNodes, b2 = fullNodes;
        std::sort(a.begin(), a.end());
        std::sort(b2.begin(), b2.end());
        if (a != b2) ++keptWrong;
        // And the tree holds the same: a node's drawn flag as reported.
        for (TerrainNodeId id : drawnNodes)
            if (!view.terrain().node(id).drawn()) ++keptWrong;
    };
    bool overlaps = false, gaps = false, underChunks = false, beyondDrawn = false;
    int retiringDrawn = 0;
    int released = 0;
    int hiddenNodes = 0, beyondLeaves = 0, underDrawn = 0;
    WorldPos vp = groundViewpoint(seed);
    // Whether a column node's square at z = 0 is past the view radius (the
    // view plans at vp: every step moves past kReplanDistance).
    auto beyond = [&](const TerrainNode& n) {
        const double s = static_cast<double>(sizeOf(n)), x0 = static_cast<double>(n.box.min.x), y0 = static_cast<double>(n.box.min.y);
        const double dx = std::max({x0 - vp.x, 0.0, vp.x - x0 - s}), dy = std::max({y0 - vp.y, 0.0, vp.y - y0 - s});
        return std::sqrt(dx * dx + dy * dy + vp.z * vp.z) >= static_cast<double>(kRoot);
    };
    int invariantsBroken = 0;
    auto check = [&] {
        const Terrain& t = view.terrain();
        invariantsBroken += checkInvariants(t);  // v0.2.16 b8
        const std::set<TerrainNodeId> on(drawnNodes.begin(), drawnNodes.end());
        // Where the drawn 3D draws the surface (v0.2.16 b5's draw rule).
        const Coverage covered = coverageOf(t, drawnNodes);
        auto drawnBelow = [&](TerrainNodeId id, auto&& self) -> bool {
            const TerrainNode& n = t.node(id);
            if (n.isLeaf()) return false;
            for (TerrainNodeId c : n.children())
                if (on.count(c) || self(c, self)) return true;
            return false;
        };
        for (TerrainNodeId r : t.columns().roots()) {
            double area = 0;
            std::vector<std::pair<TerrainNodeId, bool>> stack{{r, false}};
            while (!stack.empty()) {
                const auto [id, under] = stack.back();
                stack.pop_back();
                const TerrainNode& n = t.node(id);
                const auto [cov, total] = covered.of(n);
                const bool d = on.count(id) > 0, over = cov == total;
                if (d && under) overlaps = true;
                if (d) area += sizeOf(n) * sizeOf(n);
                // Drawn under the 3D as anywhere (octree step 6a: the stencil
                // keeps it off the 3D's pixels), never hidden for it.
                underDrawn += d && cov > 0 ? 1 : 0;
                underChunks = underChunks || (!d && over && n.isLeaf() && !beyond(n) && !view.itemsOf(id).empty());
                // Not drawn under a drawn ancestor's area, or still to come.
                if (!d && !under && over && !drawnBelow(id, drawnBelow)) {
                    area += sizeOf(n) * sizeOf(n);
                    hiddenNodes += view.itemsOf(id).empty() ? 0 : 1;
                    continue;
                }
                // Beyond the radius: a leaf counts as covered, undrawn.
                if (n.isLeaf() && beyond(n)) {
                    beyondDrawn = beyondDrawn || d;
                    if (!d && !under) area += sizeOf(n) * sizeOf(n);
                    ++beyondLeaves;
                }
                if (!n.isLeaf())
                    for (TerrainNodeId c : n.children()) stack.push_back({c, under || d});
            }
            if (t.node(r).classified() && area != static_cast<double>(kRoot) * static_cast<double>(kRoot)) gaps = true;
        }
        // Retiring (v0.2.13: released at once): a
        // retiring chunk is never drawn.
        for (TerrainNodeId r : t.cubes().roots()) {
            std::vector<TerrainNodeId> stack{r};
            while (!stack.empty()) {
                const TerrainNodeId id = stack.back();
                stack.pop_back();
                const TerrainNode& n = t.node(id);
                if (!n.isLeaf()) {
                    for (TerrainNodeId c : n.children()) stack.push_back(c);
                    continue;
                }
                // Retiring and drawn only while held (v0.2.16 b4): a
                // replacement above (a node at its rung's size whose children
                // all retire) not drawn yet.
                if (n.detail() == Detail::None && on.count(id)) {
                    bool replacement = false;
                    for (TerrainNodeId p = n.parent; p != kNoTerrainNode && !replacement; p = t.node(p).parent) {
                        const TerrainNode& a = t.node(p);
                        bool allNone = !a.isLeaf();
                        if (!a.isLeaf())
                            for (TerrainNodeId c : a.children()) allNone = allNone && t.node(c).detail() == Detail::None;
                        replacement = a.detail() != Detail::None && a.atRungSize() && allNone && !on.count(p);
                    }
                    if (!replacement) ++retiringDrawn;
                }
            }
        }
    };
    // The first frame: the 2D in full, installed.
    for (SurveyorDraw::Upload& u : view.update(vp, std::numeric_limits<double>::infinity(), 0.0)) queue.push_back(std::move(u));
    installSome(queue.size());
    applyFlags();
    check();
    CHECK(!overlaps && !gaps);
    // The walk: 40 steps of 50 units (past kReplanDistance each), 1 ms of
    // building a frame, 20 uploads installed a frame.
    int frames = 0, requests = 0, merges = 0;
    std::size_t retired = 0;
    for (int step = 0; step < 40; ++step) {
        vp.x += 50.0;
        for (int f = 0; f < 4; ++f, ++frames) {
            for (SurveyorDraw::Upload& u : view.update(vp, 1.0)) queue.push_back(std::move(u));
            requests += view.stats().build.requests;
            merges += view.stats().plan.merges;
            released += view.stats().released;
            retired += view.stats().retired;
            installSome(20);
            applyFlags();
            check();
        }
    }
    // Settle and install.
    while (!view.settled()) {
        for (SurveyorDraw::Upload& u : view.update(vp, 1.0)) queue.push_back(std::move(u));
        requests += view.stats().build.requests;
        ++frames;
    }
    installSome(queue.size());
    applyFlags();
    check();
    // One more update: what retiring isn't drawn now is released.
    for (SurveyorDraw::Upload& u : view.update(vp, 1.0)) queue.push_back(std::move(u));
    installSome(queue.size());
    applyFlags();
    check();
    // Then a long move (past the 512-unit column nodes): the old chunks
    // retire and are released.
    const WorldPos stay = vp;
    // At the ground there, so the eager chunks have a surface to make.
    vp = {vp.x + 2048.0, vp.y, viewSurveyor.heightAt(vp.x + 2048.0, vp.y) + 2.0};
    for (int i = 0; i < 400 && !(view.settled() && queue.empty() && i > 2); ++i) {
        for (SurveyorDraw::Upload& u : view.update(vp, 1.0)) queue.push_back(std::move(u));
        released += view.stats().released;
        installSome(20);
        applyFlags();
        check();
    }
    for (int i = 0; i < 3; ++i) {  // the last releases, after the swaps
        for (SurveyorDraw::Upload& u : view.update(vp, 1.0)) queue.push_back(std::move(u));
        released += view.stats().released;
        installSome(queue.size());
        applyFlags();
        check();
    }
    (void)stay;
    CHECK(keptChecks > 0 && keptWrong == 0);  // v0.2.16 step b3
    CHECK(invariantsBroken == 0);             // b8
    CHECK(retiringDrawn == 0);
    CHECK(!overlaps);
    CHECK(!gaps);
    CHECK(!underChunks);
    CHECK(!beyondDrawn && beyondLeaves > 0);  // the far edge is round
    // Under the 3D, column nodes drawn (octree step 6a).
    CHECK(underDrawn > 0);
    CHECK(requests > 0 && merges > 0 && retired > 0);
    // The same shape as marked out fresh there; the octree as it should be.
    Surveyor fs(seed);
    const Terrain& fresh = fs.trees();
    fs.setRules(rules);
    fs.setViewpoint(vp);
    (void)fs.plan();
    CHECK(intendedShapeOf(view.terrain()) == intendedShapeOf(fresh));
    int chunks = 0;
    checkOctree(view.terrain(), &chunks, true);
    // Every drawn item belongs to a live node, installed at its latest version.
    std::set<std::uint32_t> live;
    {
        const Terrain& t = view.terrain();
        std::vector<TerrainNodeId> stack(t.columns().roots().begin(), t.columns().roots().end());
        stack.insert(stack.end(), t.cubes().roots().begin(), t.cubes().roots().end());
        while (!stack.empty()) {
            const TerrainNodeId id = stack.back();
            stack.pop_back();
            for (std::uint32_t i : view.itemsOf(id)) live.insert(i);
            if (const auto probe = view.probeOf(id)) live.insert(*probe);  // a probe's item (an upgrade's, or a frontier one)
            const TerrainNode& n = t.node(id);
            if (!n.isLeaf())
                for (TerrainNodeId c : n.children()) stack.push_back(c);
        }
    }
    bool onlyLive = true;
    for (const auto& [item, d] : drawn)
        if (d) onlyLive = onlyLive && live.count(item) && installed[item] == view.latestVersion(item);
    CHECK(onlyLive && chunks > 0);
    std::printf("  view: %d frames, %d requests, %d merges, %zu items retired; %d chunks made, %d column nodes hidden under them;"
                " %d retiring nodes released\n",
                frames, requests, merges, retired, chunks, hiddenNodes, released);
    CHECK(released > 0);
}

// No 2D below the surface's lowest point (versions.md v0.2.13 step b,
// acceptance 6): from just below SurveyorDraw::lowest2DTop no column node is
// drawn; just above (no replan, within kReplanDistance) they are again.
// J's aim (SurveyorDraw::groundAlong): straight down lands on the ground
// below; a slanting ray's hit is on the ray and on the ground, with the ray
// above the ground before it; nothing upward, nor from under the ground.
void testGroundAlong() {
    SurveyorRules rules;
    Surveyor viewSurveyor("aim test", rules);
    SurveyorDraw& view = viewSurveyor.enableDrawing(registry(), 1);
    const double x = 1000.0, y = 2000.0, g = view.standingHeight(x, y);
    const auto down = view.groundAlong({x, y, g + 3000.0}, {0.0, 0.0, -1.0});
    CHECK(down && std::abs(down->x - x) < 1e-9 && std::abs(down->y - y) < 1e-9 && std::abs(down->z - g) < 1e-9);
    const WorldPos from{x, y, g + 2000.0};
    const glm::dvec3 dir = glm::normalize(glm::dvec3{0.6, 0.8, -0.35});
    const auto start = std::chrono::steady_clock::now();
    const auto hit = view.groundAlong(from, dir);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    CHECK(hit.has_value());
    bool clear = true;
    double along = 0.0;
    if (hit) {
        along = glm::dot(glm::dvec3{hit->x - from.x, hit->y - from.y, hit->z - from.z}, dir);
        const WorldPos on{from.x + along * dir.x, from.y + along * dir.y, from.z + along * dir.z};
        CHECK(std::abs(on.x - hit->x) < 0.1 && std::abs(on.y - hit->y) < 0.1 && std::abs(on.z - hit->z) < 0.1);
        CHECK(std::abs(view.standingHeight(hit->x, hit->y) - hit->z) < 1e-9);
        for (double t = 0.0; t < along - 1.0; t += 25.0)
            clear = clear && from.z + t * dir.z > view.standingHeight(from.x + t * dir.x, from.y + t * dir.y);
        CHECK(clear);
    }
    CHECK(!view.groundAlong(from, {0.3, 0.2, 1.0}));
    CHECK(!view.groundAlong({x, y, g - 50.0}, {1.0, 0.0, 0.0}));
    std::printf("  aim: a ray 2,000 up meets the ground %.0f along, above it before (%s), %.1f ms\n", along, clear ? "yes" : "no", ms);
}

void testBelow2D() {
    SurveyorRules rules;
    rules.rungRadius = 96.0;
    Surveyor viewSurveyor("below test", rules);
    SurveyorDraw& view = viewSurveyor.enableDrawing(registry(), 1);
    const double z = SurveyorDraw::lowest2DTop();
    CHECK(z < -600.0);
    std::map<std::uint32_t, std::uint64_t> installed;
    auto columnsDrawn = [&] {
        std::vector<TerrainNodeId> nodes;
        (void)view.drawFlags(
            [&](std::uint32_t item) {
                const auto it = installed.find(item);
                return it == installed.end() ? std::uint64_t{0} : it->second;
            },
            &nodes);
        int n = 0;
        for (TerrainNodeId id : nodes) n += view.terrain().node(id).box.kind == NodeKind::Column;
        return n;
    };
    for (const SurveyorDraw::Upload& u : view.update({0.0, 0.0, z - 1.0})) installed[u.item] = std::max(installed[u.item], u.version);
    CHECK(viewSurveyor.idle());
    CHECK(columnsDrawn() == 0);
    for (const SurveyorDraw::Upload& u : view.update({0.0, 0.0, z + 1.0})) installed[u.item] = std::max(installed[u.item], u.version);
    CHECK(!view.stats().planned);
    CHECK(columnsDrawn() > 0);
    std::printf("  no 2D below z = %.0f (the declared floor %.0f)\n", z, cartographer::terra::kSurfaceFloor);
}

// The signals' side of the tree (versions.md v0.2.13 step d, acceptance 5):
// chunk states; a wanted chunk made and tagged, the set emptied; renewal,
// expiry, and nothing wanted that isn't unmade; the chunks' flags.
void testSignals() {
    SurveyorRules rules;
    rules.rungRadius = 96.0;
    Surveyor viewSurveyor("signal test", rules);
    SurveyorDraw& view = viewSurveyor.enableDrawing(registry(), 1);
    const WorldPos vp = groundViewpoint("signal test");
    (void)view.update(vp);
    const Terrain& t = view.terrain();
    // An unmade chunk two chunks east of the viewpoint's, at its height or
    // the nearest one marked out.
    auto chunkOf = [](double v) { return static_cast<std::int64_t>(std::floor(v / 64.0)) * 64; };
    const std::int64_t cx = chunkOf(vp.x), cy = chunkOf(vp.y), cz = chunkOf(vp.z);
    // The state of the chunk at (x, y, z) (its minimum corner): the leaf at
    // its centre.
    auto chunkState = [&](std::int64_t x, std::int64_t y, std::int64_t z) { return t.cubes().plannedAt(x + 32, y + 32, z + 32).answer; };
    CHECK(chunkState(cx, cy, cz) != PlannedAnswer::Pending && !outsidePlan(chunkState(cx, cy, cz)));  // the seed's
    CHECK(outsidePlan(chunkState(cx + 64 * 60, cy, cz)));  // far beyond the outermost rung
    // Unmade chunks near the viewpoint's (the seed's ±1 are made).
    auto unmadeNear = [&](std::optional<std::array<std::int64_t, 3>> besides) {
        std::optional<std::array<std::int64_t, 3>> out;
        for (int dz = -2; dz <= 2 && !out; ++dz)
            for (int dy = -2; dy <= 2 && !out; ++dy)
                for (int dx = -2; dx <= 2 && !out; ++dx) {
                    const std::array<std::int64_t, 3> c{cx + 64 * dx, cy + 64 * dy, cz + 64 * dz};
                    const PlannedAt l = t.cubes().plannedAt(c[0] + 32, c[1] + 32, c[2] + 32);
                    if (l.answer == PlannedAnswer::Pending && l.box.log2Size == cartographer::kChunkLog2 && c != besides) out = c;
                }
        return out;
    };
    const std::optional<std::array<std::int64_t, 3>> target = unmadeNear(std::nullopt);
    CHECK(target.has_value());
    if (!target) return;
    const auto [x, y, z] = *target;
    CHECK(!viewSurveyor.want(cx, cy, cz, Why::Sample3D, 0.0));  // made (or certain): not wanted
    CHECK(viewSurveyor.want(x, y, z, Why::Sample3D, 0.0) && t.requestCount() == 1);
    CHECK(viewSurveyor.want(x, y, z, Why::Sample2D, 1.0) && t.requestCount() == 1);  // renewed, not added
    viewSurveyor.expire(3.5);  // seen at 1.0: kept
    CHECK(t.requestCount() == 1);
    const int sample3DBefore = viewSurveyor.madeBy()[static_cast<std::size_t>(Why::Sample3D)];
    for (int i = 0; i < 20 && !view.settled(); ++i) (void)view.update(vp);
    CHECK(view.settled() && t.requestCount() == 0);
    // Made (or found certain air or solid: a wanted chunk may be).
    CHECK(chunkState(x, y, z) != PlannedAnswer::Pending && !outsidePlan(chunkState(x, y, z)));
    CHECK(viewSurveyor.madeBy()[static_cast<std::size_t>(Why::Sample3D)] == sample3DBefore + 1);  // tagged by the first reason
    CHECK(viewSurveyor.madeBy()[static_cast<std::size_t>(Why::Untagged)] == 0);
    // Expiry: a chunk wanted and not renewed for more than kRequestExpiry.
    const std::optional<std::array<std::int64_t, 3>> other = unmadeNear(target);
    if (other) {
        CHECK(viewSurveyor.want((*other)[0], (*other)[1], (*other)[2], Why::Sample3D, 10.0) && t.requestCount() == 1);
        viewSurveyor.expire(10.0 + TerrainBuilder::kRequestExpiry + 0.1);
        CHECK(t.requestCount() == 0);
    }
    // Each item of a 3D node is flagged a chunk (octree step 6d: the neighbour
    // masks of the boundary-face picks are gone), the rest not.
    std::map<std::uint32_t, std::uint8_t> flags;
    for (const auto& [item, f] : view.chunkFlags()) flags[item] = f;
    CHECK(view.chunkFlags().empty());  // nothing changed since
    int checked = 0, odd = 0;
    for (TerrainNodeId r : t.cubes().roots()) {
        std::vector<TerrainNodeId> stack{r};
        while (!stack.empty()) {
            const TerrainNodeId id = stack.back();
            stack.pop_back();
            const TerrainNode& n = t.node(id);
            if (!n.isLeaf()) {
                for (TerrainNodeId c : n.children()) stack.push_back(c);
            } else if (n.box.kind == NodeKind::Cube) {
                for (std::uint32_t item : view.itemsOf(id)) {
                    CHECK(flags.count(item) && flags[item] == 1);
                    ++checked;
                }
            }
        }
    }
    for (const auto& [item, f] : flags) odd += f != 0 && f != 1 ? 1 : 0;
    CHECK(checked > 0 && odd == 0);
    std::printf("  signals: chunk (%lld, %lld, %lld) wanted and made; %d 3D items flagged\n", static_cast<long long>(x),
                static_cast<long long>(y), static_cast<long long>(z), checked);
}

// Registration from the plan (v0.2.22 a): two chunks wanted at once each get
// a chain in the same build, before either runs; the nearer one's runs first
// (the class, then the distance, ranked at the pull), and both are made,
// tagged by their request.
void testRegisteredAtOnce() {
    SurveyorRules rules;
    rules.rungRadius = 96.0;
    Surveyor viewSurveyor("signal test", rules);
    SurveyorDraw& view = viewSurveyor.enableDrawing(registry(), 1);
    const WorldPos vp = groundViewpoint("signal test");
    for (int i = 0; i < 20 && !view.settled(); ++i) (void)view.update(vp);
    const Terrain& t = view.terrain();
    CHECK(view.settled() && viewSurveyor.requestsOutstanding() == 0);
    // The leaf holding a point, among the cube trees.
    auto leafAt = [&](std::int64_t x, std::int64_t y, std::int64_t z) {
        for (TerrainNodeId r : t.cubes().roots()) {
            TerrainNodeId n = r;
            auto holds = [&](TerrainNodeId id) {
                const auto& b = t.node(id).box;
                const std::int64_t s = std::int64_t{1} << b.log2Size;
                return x >= b.min.x && x < b.min.x + s && y >= b.min.y && y < b.min.y + s && z >= b.min.z && z < b.min.z + s;
            };
            if (!holds(n)) continue;
            while (!t.node(n).isLeaf())
                for (TerrainNodeId c : t.node(n).children())
                    if (holds(c)) {
                        n = c;
                        break;
                    }
            return n;
        }
        return kNoTerrainNode;
    };
    auto chunkOf = [](double v) { return static_cast<std::int64_t>(std::floor(v / 64.0)) * 64; };
    const std::int64_t cx = chunkOf(vp.x), cy = chunkOf(vp.y), cz = chunkOf(vp.z);
    // Unmade chunks wanted made: the nearest and the farthest found.
    std::vector<std::pair<double, std::array<std::int64_t, 3>>> found;
    for (int dz = -3; dz <= 3; ++dz)
        for (int dy = -10; dy <= 10; ++dy)
            for (int dx = -10; dx <= 10; ++dx) {
                const std::array<std::int64_t, 3> c{cx + 64 * dx, cy + 64 * dy, cz + 64 * dz};
                const PlannedAt l = t.cubes().plannedAt(c[0] + 32, c[1] + 32, c[2] + 32);
                if (l.answer == PlannedAnswer::Pending && l.box.log2Size == cartographer::kChunkLog2)
                    found.push_back({std::hypot(dx, dy, dz), c});
            }
    std::sort(found.begin(), found.end());
    CHECK(found.size() >= 2);
    if (found.size() < 2) return;
    const std::optional<std::array<std::int64_t, 3>> nearC = found.front().second, farC = found.back().second;
    const TerrainNodeId nearL = leafAt((*nearC)[0] + 32, (*nearC)[1] + 32, (*nearC)[2] + 32);
    const TerrainNodeId farL = leafAt((*farC)[0] + 32, (*farC)[1] + 32, (*farC)[2] + 32);
    CHECK(nearL != kNoTerrainNode && farL != kNoTerrainNode && nearL != farL);
    CHECK(viewSurveyor.want((*farC)[0], (*farC)[1], (*farC)[2], Why::Sample3D, 0.0));
    CHECK(viewSurveyor.want((*nearC)[0], (*nearC)[1], (*nearC)[2], Why::Sample3D, 0.0));
    const int before = viewSurveyor.madeBy()[static_cast<std::size_t>(Why::Sample3D)];
    // One request's budget: both chains registered, one link run.
    viewSurveyor.setFixedRequestMs(1.0);
    const BuildStats one = viewSurveyor.build(0.5);
    CHECK(one.requests == 1);
    CHECK(viewSurveyor.beingMade(farL));  // the far chain is out, untouched
    CHECK(t.node(nearL).classified() || viewSurveyor.beingMade(nearL));
    // (Had the far chain run first, a one-link chain would be made, or a
    // longer one's top made in place of the near one's.)
    const std::size_t out = viewSurveyor.requestsOutstanding();
    CHECK(viewSurveyor.validate().empty());
    // The rest within no budget: both made, by their request.
    const BuildStats rest = viewSurveyor.build();
    CHECK(t.node(nearL).classified() && t.node(farL).classified() && viewSurveyor.requestsOutstanding() == 0);
    CHECK(viewSurveyor.madeBy()[static_cast<std::size_t>(Why::Sample3D)] == before + 2);
    CHECK(viewSurveyor.madeBy()[static_cast<std::size_t>(Why::Untagged)] == 0);
    CHECK(viewSurveyor.validate().empty());
    std::printf("  registered at once: two wanted chunks, %zu goal actors out after one request, %d more to make both\n", out,
                rest.requests);
}

// The request cap (the transition audit, v0.2.16 j): every unmade draw leaf
// of a plan asked for at once, at most kMaxRequests are taken; then all left
// to expire.
void testRequestCap() {
    Surveyor viewSurveyor("signal test");
    SurveyorDraw& view = viewSurveyor.enableDrawing(registry(), 1);
    (void)view.update(groundViewpoint("signal test"), 0.0);
    const Terrain& t = view.terrain();
    int candidates = 0, accepted = 0;
    std::vector<TerrainNodeId> stack(t.cubes().roots().begin(), t.cubes().roots().end());
    while (!stack.empty()) {
        const TerrainNodeId id = stack.back();
        stack.pop_back();
        const TerrainNode& n = t.node(id);
        if (!n.isLeaf()) {
            for (TerrainNodeId c : n.children()) stack.push_back(c);
        } else if (n.atDrawSize() && !n.classified()) {
            ++candidates;
            const std::int64_t h = (std::int64_t{1} << n.box.log2Size) / 2;
            accepted += viewSurveyor.want(n.box.min.x + h, n.box.min.y + h, n.box.min.z + h, Why::Sample3D, 20.0) ? 1 : 0;
        }
    }
    CHECK(candidates > static_cast<int>(TerrainBuilder::kMaxRequests) && accepted == static_cast<int>(TerrainBuilder::kMaxRequests) &&
          t.requestCount() == TerrainBuilder::kMaxRequests);
    viewSurveyor.expire(20.0 + TerrainBuilder::kRequestExpiry + 0.1);
    CHECK(t.requestCount() == 0);
    std::printf("  request cap: of %d unmade draw leaves asked for at once, %d taken (the cap)\n", candidates, accepted);
}

// The height probe (versions.md v0.2.14 step a, acceptance 4): against a
// made 512-unit column node's tops (8-unit spacing, rounded to it), within
// a placeholder tolerance; and its cost.
void testProbes() {
    Surveyor tSurveyor("probe test");
    Terrain& t = SurveyorTestAccess::trees(tSurveyor);  // tree-level setup
    std::optional<cartographer::ColumnTop> top;
    cartographer::NodeBox topBox;
    tSurveyor.setVisitor([&](TerrainNodeId, const cartographer::NodeData& d) {
        if (d.box().log2Size == 9 && d.top()) top = *d.top(), topBox = d.box();
    });
    TerrainNodeId id = t.columns().addRoot(0, 0);
    (void)tSurveyor.build();
    while (t.node(id).box.log2Size > 9) {
        const ChildIds& set = t.addChildren(id);
        (void)tSurveyor.build();
        // Toward lowland: the lowest child wholly above sea level (at sea
        // the tops are the water's, v0.2.14 step f), else the highest.
        id = kNoTerrainNode;
        for (TerrainNodeId c : set)
            if (t.node(c).surface().low > 5.0 && (id == kNoTerrainNode || t.node(c).surface().low < t.node(id).surface().low)) id = c;
        if (id == kNoTerrainNode) {
            id = set[0];
            for (TerrainNodeId c : set)
                if (t.node(c).surface().low > t.node(id).surface().low) id = c;
        }
    }
    CHECK(top.has_value());
    if (!top) return;
    const cartographer::Grid& g = top->top;
    double worst = 0, sum = 0;
    int n = 0;
    const auto t0 = std::chrono::steady_clock::now();
    for (int j = cartographer::kApron2D; j < g.size()[1] - cartographer::kApron2D; j += 4)
        for (int i = cartographer::kApron2D; i < g.size()[0] - cartographer::kApron2D; i += 4) {
            // Land only: at sea the top is the water's (v0.2.14 step f).
            if (cartographer::terra::isWater(top->material[static_cast<std::size_t>(i + g.size()[0] * j)])) continue;
            const auto p = g.position(i, j, 0);
            const double h = tSurveyor.heightAt(static_cast<double>(p[0]), static_cast<double>(p[1]));
            const double e = std::abs(h - static_cast<double>(g.at(i, j, 0)));
            worst = std::max(worst, e);
            sum += e;
            ++n;
        }
    const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / n;
    // The tops are rounded to the 8-unit spacing (up to 4 off), and the probe
    // sums each octave exactly where the pyramid interpolates it from a
    // coarser grid: the 512-unit detail octave (amplitude 64) is binned at
    // 256-unit spacing, two samples a wavelength, so the drawn terrain
    // departs from it by about its amplitude (the toy's sines: about 57).
    // Simplex changes up to 8.93 a wavelength (testNoise), 1.42 times a
    // sine's 2π, and departs further between samples (FastNoise2, v0.2.15
    // step e2: about 74). The probe is a planning estimate, so the tolerance is
    // that octave's amplitude scaled by that ratio, and the rounding.
    CHECK(worst <= 64.0 * 1.42 + 4.0);
    std::printf("  probes: %d against a 512-unit node's tops at (%lld, %lld): mean %.2f, worst %.2f units off; %.2f us a sample\n", n,
                static_cast<long long>(topBox.min.x), static_cast<long long>(topBox.min.y), sum / n, worst, us);
}

// The rungs (versions.md v0.2.14 step a, acceptance 2), the Surveyor alone
// (boxes only): a node splits exactly when its centre is within its size's
// radius (or toward the eager chunks); a leaf's detail is its size's rung;
// nothing None, the eager 27 Full; a radius change re-plans to a fresh
// plan's shape.
void testRungs() {
    SurveyorRules rules;
    rules.hysteresis = 0.0;  // a re-plan is compared with a fresh plan's shape (testHysteresis has its own)
    Surveyor s("rung test");
    const Terrain& t = s.trees();
    const WorldPos vp = groundViewpoint("rung test");
    s.setRules(rules);
    s.setViewpoint(vp);
    (void)s.plan();
    // A node splits within its children's fine reach, fineReach / 2 of its size's
    // radius (octree, unified nodes stage 4), the roots (1,024) too: unsplit, a
    // root is drawn whole (Coarse16).
    auto radius = [&](int log2) {
        const double fraction = std::min(1.0, rules.fineReach / 2 * (1 + rules.splitLead));
        switch (log2) {
            case 7: case 8: case 9: case 10: return rules.rungBand(log2 - 7) * fraction;
            default: return 0.0;
        }
    };
    const Detail kLeaf[] = {Detail::Full, Detail::Coarse2, Detail::Coarse4, Detail::Coarse8, Detail::Coarse16};
    bool splitsRight = true, leavesRight = true;
    int leaves[5] = {0, 0, 0, 0, 0}, eager = 0, none = 0;
    for (TerrainNodeId r : t.cubes().roots()) {
        std::vector<TerrainNodeId> stack{r};
        while (!stack.empty()) {
            const TerrainNodeId id = stack.back();
            stack.pop_back();
            const TerrainNode& n = t.node(id);
            if (n.detail() == Detail::None) {
                ++none;
                continue;
            }
            const bool within = centreDistance(n.box, vp) < radius(n.box.log2Size);
            if (!n.isLeaf()) {
                splitsRight = splitsRight && (within || n.box.log2Size <= 7);  // split: within (or toward eager chunks)
                for (TerrainNodeId c : n.children()) stack.push_back(c);
                continue;
            }
            const int rung = n.box.log2Size - 6;
            leavesRight = leavesRight && rung >= 0 && rung < 5 && n.detail() == kLeaf[rung] && !within;
            if (rung >= 0 && rung < 5) ++leaves[rung];
            if (n.eager()) {
                ++eager;
                leavesRight = leavesRight && n.detail() == Detail::Full;
            }
        }
    }
    CHECK(splitsRight && leavesRight);
    // Nothing is dropped (planned by distance
    // everywhere, knowing nothing of the surface).
    CHECK(eager == 27 && leaves[0] >= 27 && leaves[1] > 0 && leaves[2] > 0 && leaves[3] > 0 && none == 0);
    std::printf("  rungs: %d Full, %d 2-unit, %d 4-unit, %d 8-unit, %d 16-unit (roots drawn whole) leaves, %d None\n", leaves[0], leaves[1], leaves[2], leaves[3], leaves[4], none);
    // A radius change re-plans to a fresh plan's shape.
    SurveyorRules other = rules;
    other.rungRadius = 200.0;
    s.setRules(other);  // a re-plan of the same trees (one Surveyor owns them)
    s.setViewpoint(vp);
    (void)s.plan();
    Surveyor fs("rung test");
    const Terrain& fresh = fs.trees();
    fs.setRules(other);
    fs.setViewpoint(vp);
    (void)fs.plan();
    CHECK(intendedShapeOf(t) == intendedShapeOf(fresh));
}

// High above the ground (versions.md v0.2.14 step a, acceptance 3; once
// of tiles): from 3,000 above, nothing 3D is made.
void testHighAbove() {
    SurveyorRules rules;
    rules.rungRadius = 96.0;  // the eager chunks are what is made: a small sphere
    Surveyor viewSurveyor("tile test", rules);
    SurveyorDraw& view = viewSurveyor.enableDrawing(registry(), 1);
    const WorldPos vp = groundViewpoint("tile test");
    (void)view.update(vp);
    CHECK(view.stats().build.chunksMade > 0);  // at the ground, the eager chunks
    Surveyor highSurveyor("tile test", rules);
    SurveyorDraw& high = highSurveyor.enableDrawing(registry(), 1);
    const double ground = highSurveyor.heightAt(vp.x, vp.y);
    (void)high.update({vp.x, vp.y, ground + 3000.0});
    CHECK(high.stats().planned && high.stats().build.chunksMade == 0);
    std::printf("  high above: %d chunks made at the ground, %d from 3,000 above\n", view.stats().build.chunksMade, high.stats().build.chunksMade);
}

// The coarse leaves nearest a viewpoint, by rung (Coarse2, 4, 8), at most
// `per` each, not under a certain node.
// With `surface`, only leaves the probed surface crosses at their centre
// (near steep ground the nearest leaves may be air under a peak's bound).
std::array<std::vector<TerrainNodeId>, 3> coarseLeaves(const Terrain& t, const WorldPos& vp, std::size_t per, const Surveyor* surface = nullptr) {
    std::array<std::vector<std::pair<double, TerrainNodeId>>, 3> by;
    for (TerrainNodeId r : t.cubes().roots()) {
        std::vector<TerrainNodeId> stack{r};
        while (!stack.empty()) {
            const TerrainNodeId id = stack.back();
            stack.pop_back();
            const TerrainNode& n = t.node(id);
            if (n.certain() || n.detail() == Detail::None) continue;
            if (!n.isLeaf()) {
                for (TerrainNodeId c : n.children()) stack.push_back(c);
                continue;
            }
            const int rung = n.detail() == Detail::Coarse2 ? 0 : n.detail() == Detail::Coarse4 ? 1 : n.detail() == Detail::Coarse8 ? 2 : -1;
            if (rung < 0) continue;
            if (surface) {
                const double half = static_cast<double>(std::int64_t{1} << (n.box.log2Size - 1));
                const double h = surface->heightAt(static_cast<double>(n.box.min.x) + half, static_cast<double>(n.box.min.y) + half);
                if (h < static_cast<double>(n.box.min.z) || h >= static_cast<double>(n.box.min.z) + 2.0 * half) continue;
            }
            by[static_cast<std::size_t>(rung)].push_back({centreDistance(n.box, vp), id});
        }
    }
    std::array<std::vector<TerrainNodeId>, 3> out;
    for (std::size_t r = 0; r < 3; ++r) {
        std::sort(by[r].begin(), by[r].end());
        for (std::size_t k = 0; k < by[r].size() && out[r].size() < per; ++k) out[r].push_back(by[r][k].second);
    }
    return out;
}

// Coarse Bricks (versions.md v0.2.14 step b, acceptance 5): a coarse leaf's
// Brick at its cell size, meshed at it; the material from what is known at
// the cell (grass at the surface, at most one grass cell a column).
void testCoarseBricks() {
    SurveyorRules rules;
    rules.rungRadius = 96.0;
    Surveyor viewSurveyor("coarse test", rules);
    SurveyorDraw& view = viewSurveyor.enableDrawing(registry(), 1);
    const WorldPos vp = groundViewpoint("coarse test");
    (void)view.update(vp);
    const Terrain& t = view.terrain();
    // The materials of each coarse leaf made, through the tree's visitor
    // (the view's is replaced: meshing is checked from the uploads below).
    int columnsLand = 0, grassTopped = 0, grassNoSoil = 0, soilNoGrass = 0, twoGrass = 0, bricks = 0;
    const auto leaves = coarseLeaves(t, vp, 6, &viewSurveyor);
    bool meshesRight = true;
    int meshes = 0;
    for (std::size_t r = 0; r < 3; ++r)
        for (TerrainNodeId id : leaves[r]) {
            const std::vector<SurveyorDraw::Upload> ups = view.makeLeaf(id);
            for (const SurveyorDraw::Upload& u : ups) {
                if (u.mesh.quads.empty() && u.mesh.translucentQuads.empty()) continue;
                ++meshes;
                const NodeBox& b = t.node(id).box;
                // Its own cell size, or twice it: a sub-cube installs coarse
                // first (octree step 5).
                meshesRight = meshesRight && (u.mesh.cellLog2 == static_cast<int>(r) + 1 || u.mesh.cellLog2 == static_cast<int>(r) + 2) &&
                              u.mesh.origin.x == static_cast<double>(b.min.x) &&
                              u.mesh.origin.y == static_cast<double>(b.min.y) && u.mesh.origin.z == static_cast<double>(b.min.z);
            }
        }
    CHECK(meshesRight && meshes > 0);
    // Materials, on Bricks made directly.
    Surveyor ds("coarse test");
    const Terrain& direct = ds.trees();
    ds.setVisitor([&](TerrainNodeId, const cartographer::NodeData& d) {
        const auto* br = d.brick();
        if (!br || d.box().log2Size <= cartographer::kChunkLog2) return;
        ++bricks;
        for (int j = 0; j < 64; ++j)
            for (int i = 0; i < 64; ++i) {
                int grass = 0, topK = -1;
                for (int k = 63; k >= 0; --k) {
                    const auto m = br->at(static_cast<std::uint32_t>(brickCellIndex(i, j, k)));
                    if (m == cartographer::terra::kGrass) ++grass;
                    if (topK < 0 && m != cartographer::kWorldgenAir && !cartographer::terra::isWater(m)) topK = k;
                }
                if (topK < 0 || topK == 63) continue;  // no top in this leaf
                const auto top = br->at(static_cast<std::uint32_t>(brickCellIndex(i, j, topK)));
                // The surface's own top cell on land (not a cave's floor, nor
                // the sea's): grass exactly where its column has soil (v0.2.42
                // g1: the layers; on steeper ground subsoil, gravel or stone).
                namespace terra = cartographer::terra;
                const int ti = i + cartographer::kApron2D, tj = j + cartographer::kApron2D;
                const cartographer::TerrainInputs in{d.box(), d.fields()};
                const double surface = cartographer::surfaceAt(in, ti, tj);
                const double cellSize = static_cast<double>((std::int64_t{1} << d.box().log2Size) / 64);
                const double zLow = static_cast<double>(d.box().min.z) + topK * cellSize;
                if (surface <= terra::kSeaLevel || surface <= zLow || surface > zLow + cellSize) continue;
                const double sx = d.field(cartographer::kSurfaceSlopeX)->at(ti, tj), sy = d.field(cartographer::kSurfaceSlopeY)->at(ti, tj);
                const terra::ColumnSoil soil =
                    terra::columnSoil(surface, sx, sy, d.field(terra::fieldId(terra::Field::StoneLine))->at(ti, tj));
                ++columnsLand;
                grassTopped += top == terra::kGrass;
                // v0.2.42 g3: the block from the blended normal, so near a lip
                // the face's steepness thins the soil a little: grass and the
                // column's own soil agree but for those few.
                grassNoSoil += top == terra::kGrass && soil.layers[0] <= 0.0;
                soilNoGrass += top != terra::kGrass && soil.layers[0] > 0.0;
                twoGrass += grass > 1;
            }
    });
    ds.setRules(rules);
    ds.setViewpoint(vp);
    (void)ds.plan();
    BuildStats bs;
    for (const auto& rung : coarseLeaves(direct, vp, 4, &ds))
        for (TerrainNodeId id : rung) (void)ds.makeLeaf(id, bs);
    CHECK(bricks > 0 && columnsLand > 0);
    CHECK((grassNoSoil + soilNoGrass) * 50 < columnsLand && twoGrass == 0);  // grass where the soil is (to 2%), on the top cell only
    std::printf("  coarse bricks: %d meshes at their cell size; %d Bricks, %d of %d land tops grass (grass without its column's soil %d, "
                "its soil without grass %d), %d with two grass cells\n",
                meshes, bricks, grassTopped, columnsLand, grassNoSoil, soilNoGrass, twoGrass);
}

// Signals across the rungs (versions.md v0.2.14 step c, acceptance 6): the
// walk, through leaves of any size, stops at the first unmade drawable leaf
// on its ray, past made, air and outside ones; a coarse leaf wanted by a
// point in it is made and tagged; the leaf across each face's centre of a
// coarse leaf touches that face.
void testCoarseSignals() {
    SurveyorRules rules;
    rules.rungRadius = 96.0;
    Surveyor viewSurveyor("coarse signal test", rules);
    SurveyorDraw& view = viewSurveyor.enableDrawing(registry(), 1);
    const WorldPos vp = groundViewpoint("coarse signal test");
    (void)view.update(vp);
    CHECK(view.settled());  // the eager chunks and nothing else
    const Terrain& t = view.terrain();
    const double reach = rules.reach3D;
    // Rays toward the nearest unmade coarse leaves of each rung.
    const auto leaves = coarseLeaves(t, vp, 4);
    std::set<int> foundSizes;
    bool first = true, unmade = true;
    int rays = 0;
    for (const auto& rung : leaves)
        for (TerrainNodeId id : rung) {
            const NodeBox& b = t.node(id).box;
            const double h = static_cast<double>(sizeOf(t.node(id))) / 2;
            const glm::dvec3 dir = glm::dvec3(static_cast<double>(b.min.x) + h, static_cast<double>(b.min.y) + h, static_cast<double>(b.min.z) + h) -
                                   glm::dvec3(vp.x, vp.y, vp.z);
            ++rays;
            const std::optional<WalkEnd> end = t.cubes().firstAlong(vp, dir, reach);
            const std::optional<ChunkMin> hit = end && end->state == CellPass::Want ? std::optional<ChunkMin>(end->at) : std::nullopt;
            if (!hit) continue;
            const PlannedAt l = t.cubes().plannedAt(hit->x + 32, hit->y + 32, hit->z + 32);
            unmade = unmade && l.answer == PlannedAnswer::Pending;
            foundSizes.insert(l.box.log2Size);
            // Nothing unmade or solid on the ray before the hit's cell (by
            // half-unit steps up to where the ray enters it).
            const glm::dvec3 u = dir / std::sqrt(glm::dot(dir, dir));
            double enter = 0.0;
            for (int a = 0; a < 3; ++a) {
                const double o = a == 0 ? vp.x : a == 1 ? vp.y : vp.z;
                const double lo = static_cast<double>(a == 0 ? hit->x : a == 1 ? hit->y : hit->z);
                if (u[a] != 0.0) enter = std::max(enter, std::min((lo - o) / u[a], (lo + 64.0 - o) / u[a]));
            }
            for (double s = 0.0; s < enter - 0.5; s += 0.5) {
                const glm::dvec3 p = glm::dvec3(vp.x, vp.y, vp.z) + u * s;
                const PlannedAnswer st = t.cubes().plannedAt(static_cast<std::int64_t>(std::floor(p.x)), static_cast<std::int64_t>(std::floor(p.y)), static_cast<std::int64_t>(std::floor(p.z)))
                                          .answer;
                first = first && st != PlannedAnswer::Pending;
            }
        }
    CHECK(unmade && first && rays > 0);
    CHECK(std::any_of(foundSizes.begin(), foundSizes.end(), [](int l) { return l > cartographer::kChunkLog2; }));  // coarse leaves reached
    // A coarse leaf wanted by a point in it: one entry for the leaf, made
    // and tagged. First the nearest ones the rays went toward, in turn:
    // making toward one may make an ancestor first and find it certain,
    // and then its want is dropped (none left, the leaf's point read
    // certain). Then, if none was made itself, ones the surface crosses
    // (no ancestor of theirs can be certain).
    TerrainNodeId target = kNoTerrainNode;
    int foundCertain = 0;
    bool dropped = true;
    std::vector<TerrainNodeId> candidates;
    for (const auto& rung : leaves) candidates.insert(candidates.end(), rung.begin(), rung.end());
    for (const auto& rung : coarseLeaves(t, vp, 4, &viewSurveyor)) candidates.insert(candidates.end(), rung.begin(), rung.end());
    for (TerrainNodeId id : candidates) {
        if (target != kNoTerrainNode || t.node(id).classified()) continue;
        const NodeBox b = t.node(id).box;
        const std::int64_t bs = std::int64_t{1} << b.log2Size;
        if (t.cubes().plannedAt(b.min.x + 1, b.min.y + 1, b.min.z + 1).answer != PlannedAnswer::Pending) continue;
        CHECK(viewSurveyor.want(b.min.x + 1, b.min.y + 1, b.min.z + 1, Why::Sample3D, 0.0) && t.requestCount() == 1);
        CHECK(viewSurveyor.want(b.min.x + bs - 1, b.min.y + bs - 1, b.min.z + bs - 1, Why::Sample2D, 0.5) && t.requestCount() == 1);  // the same leaf
        const int sample3DBefore = viewSurveyor.madeBy()[static_cast<std::size_t>(Why::Sample3D)];
        for (int i = 0; i < 40 && !view.settled(); ++i) (void)view.update(vp);
        CHECK(view.settled() && t.requestCount() == 0);
        CHECK(t.cubes().plannedAt(b.min.x + 1, b.min.y + 1, b.min.z + 1).answer != PlannedAnswer::Pending);  // made, or found certain
        if (t.node(id).classified()) {
            CHECK(viewSurveyor.madeBy()[static_cast<std::size_t>(Why::Sample3D)] == sample3DBefore + 1 &&
                  viewSurveyor.madeBy()[static_cast<std::size_t>(Why::Untagged)] == 0);
            target = id;
        } else {
            ++foundCertain;
            dropped = dropped && t.requestCount() == 0;
        }
    }
    CHECK(target != kNoTerrainNode && dropped);
    if (target == kNoTerrainNode) return;
    const NodeBox tb = t.node(target).box;
    const std::int64_t ts = std::int64_t{1} << tb.log2Size;
    // Across each face's centre, the leaf there touches that face.
    const std::int64_t h = ts / 2, x = tb.min.x, y = tb.min.y, z = tb.min.z;
    const std::int64_t across[6][3] = {{x + ts, y + h, z + h}, {x - 1, y + h, z + h}, {x + h, y + ts, z + h},
                                       {x + h, y - 1, z + h}, {x + h, y + h, z + ts}, {x + h, y + h, z - 1}};
    bool touching = true;
    std::set<int> acrossSizes;
    for (int f = 0; f < 6; ++f) {
        const PlannedAt l = t.cubes().plannedAt(across[f][0], across[f][1], across[f][2]);
        if (outsidePlan(l.answer)) continue;
        // A certain ancestor holding the target (proven air by the extremes
        // its making recorded) covers the face from outside it: no leaf
        // across to touch.
        const auto holds = [&](const cartographer::NodeBox& o) {
            const std::int64_t os = std::int64_t{1} << o.log2Size;
            return o.log2Size > tb.log2Size && x >= o.min.x && x < o.min.x + os && y >= o.min.y && y < o.min.y + os && z >= o.min.z &&
                   z < o.min.z + os;
        };
        if (l.answer != PlannedAnswer::Drawn && holds(l.box)) continue;
        acrossSizes.insert(l.box.log2Size);
        const int a = f / 2;
        const std::int64_t lo = a == 0 ? l.box.min.x : a == 1 ? l.box.min.y : l.box.min.z, ls = std::int64_t{1} << l.box.log2Size;
        const std::int64_t face = (a == 0 ? x : a == 1 ? y : z) + (f % 2 == 0 ? ts : 0);
        touching = touching && (f % 2 == 0 ? lo == face : lo + ls == face);
    }
    CHECK(touching);
    std::printf("  coarse signals: %d rays, leaves of %zu sizes found; %lld-unit leaf wanted and made (%d found certain first, their wants dropped); "
                "leaves across of %zu sizes\n",
                rays, foundSizes.size(), static_cast<long long>(ts), foundCertain, acrossSizes.size());
}

// Motion between the rungs (versions.md v0.2.14 step d): leaves made near
// two points, then the viewpoint moved from one to the other and back.
// After each move, settled and released: an upgrade (a made coarse leaf
// now split) holds no meshes; a downgrade (made finer leaves now under a
// coarse leaf) leaves that leaf drawable, made as one when wanted again;
// no coarse node is left with only retired children; every made drawable
// leaf was made as one; only drawable leaves are drawn.
void testMotion() {
    SurveyorRules rules;
    rules.rungRadius = 96.0;
    Surveyor viewSurveyor("motion test", rules);
    SurveyorDraw& view = viewSurveyor.enableDrawing(registry(), 1);
    const WorldPos a = groundViewpoint("motion test");
    const WorldPos b{a.x + 256.0, a.y, a.z};
    const Terrain& t = view.terrain();
    double now = 0.0;
    // The unmade drawable leaves nearest a point, `per` of each size.
    auto nearest = [&](const WorldPos& p, std::size_t per) {
        std::map<int, std::vector<std::pair<double, TerrainNodeId>>> by;
        for (TerrainNodeId r : t.cubes().roots()) {
            std::vector<TerrainNodeId> stack{r};
            while (!stack.empty()) {
                const TerrainNodeId id = stack.back();
                stack.pop_back();
                const TerrainNode& n = t.node(id);
                if (n.certain() || n.detail() == Detail::None) continue;
                if (!n.isLeaf()) {
                    for (TerrainNodeId c : n.children()) stack.push_back(c);
                    continue;
                }
                if ((n.atDrawSize() && !n.uniform()) && !n.classified()) by[n.box.log2Size].push_back({centreDistance(n.box, p), id});
            }
        }
        std::vector<NodeBox> out;
        for (auto& [log2, v] : by) {
            std::sort(v.begin(), v.end());
            for (std::size_t k = 0; k < v.size() && k < per; ++k) out.push_back(t.node(v[k].second).box);
        }
        return out;
    };
    // Every update followed by the draw pass, everything installed, as each
    // frame is (v0.2.16 b4: a swap completes through the view's reports).
    auto frame = [&](const WorldPos& vp) {
        (void)view.update(vp);
        (void)view.drawFlags([](std::uint32_t) { return std::numeric_limits<std::uint64_t>::max(); });
    };
    auto settle = [&](const WorldPos& vp) {
        frame(vp);  // the plan, if it moved
        for (int i = 0; i < 200 && !view.settled(); ++i) frame(vp);
        for (int i = 0; i < 4; ++i) frame(vp);  // the releases and swaps after the build
    };
    auto wantNear = [&](const WorldPos& vp, const WorldPos& p) {
        now += 0.1;
        for (const NodeBox& box : nearest(p, 1)) {
            const std::int64_t h = (std::int64_t{1} << box.log2Size) / 2;
            (void)viewSurveyor.want(box.min.x + h, box.min.y + h, box.min.z + h, Why::Sample3D, now);
        }
        settle(vp);
    };
    // The leaves made, by box.
    auto madeLeaves = [&] {
        std::set<std::tuple<std::int64_t, std::int64_t, std::int64_t, int>> out;
        for (TerrainNodeId r : t.cubes().roots()) {
            std::vector<TerrainNodeId> stack{r};
            while (!stack.empty()) {
                const TerrainNodeId id = stack.back();
                stack.pop_back();
                const TerrainNode& n = t.node(id);
                if (!n.isLeaf())
                    for (TerrainNodeId c : n.children()) stack.push_back(c);
                else if ((n.atDrawSize() && !n.uniform()) && n.classified() && !n.certain())
                    out.insert({n.box.min.x, n.box.min.y, n.box.min.z, n.box.log2Size});
            }
        }
        return out;
    };
    bool splitHolds = false, notAsLeaf = false, orphaned = false, drawnOff = false;
    auto check = [&] {
        std::vector<TerrainNodeId> drawn;
        (void)view.drawFlags([](std::uint32_t) { return std::numeric_limits<std::uint64_t>::max(); }, &drawn);
        for (TerrainNodeId id : drawn)
            if (t.node(id).box.kind == NodeKind::Cube &&
                !(t.node(id).atDrawSize() && (!t.node(id).uniform() || t.node(id).content() == cartographer::Content::Solid)))  // a certain solid chunk is drawn (octree step 6e)
                drawnOff = true;
        for (TerrainNodeId r : t.cubes().roots()) {
            std::vector<TerrainNodeId> stack{r};
            while (!stack.empty()) {
                const TerrainNodeId id = stack.back();
                stack.pop_back();
                const TerrainNode& n = t.node(id);
                // A draw node classified but not meshed (merged back: b4 keeps
                // its classification) waits to be meshed as any unmade one
                // does: not drawn, and the point query asks for it.
                if ((n.atDrawSize() && !n.uniform()) && n.classified() && !n.certain() && !n.meshed()) {
                    const std::int64_t h = (std::int64_t{1} << n.box.log2Size) / 2;
                    const PlannedAt l = t.cubes().plannedAt(n.box.min.x + h, n.box.min.y + h, n.box.min.z + h);
                    if (n.drawn() || l.answer != PlannedAnswer::Pending) notAsLeaf = true;
                }
                if (n.isLeaf()) continue;
                if (!view.itemsOf(id).empty()) splitHolds = true;
                bool allNone = true;
                for (TerrainNodeId c : n.children()) {
                    allNone = allNone && t.node(c).detail() == Detail::None;
                    stack.push_back(c);
                }
                if (allNone && isCoarse(n.detail())) orphaned = true;
            }
        }
    };
    // Each transition: leaves made before that are now covered by a finer
    // split (upgrades) or under a coarser leaf (downgrades).
    int upgrades = 0, downgrades = 0;
    auto transitions = [&](const std::set<std::tuple<std::int64_t, std::int64_t, std::int64_t, int>>& before) {
        for (const auto& [x, y, z, log2] : before) {
            const PlannedAt l = t.cubes().plannedAt(x, y, z);
            if (outsidePlan(l.answer)) continue;
            if (l.box.log2Size < log2) ++upgrades;
            if (l.box.log2Size > log2) ++downgrades;
        }
    };
    settle(a);
    wantNear(a, a);
    wantNear(a, b);
    check();
    for (const WorldPos& to : {b, a}) {
        const auto before = madeLeaves();
        settle(to);
        transitions(before);
        check();
        wantNear(to, to);  // the signals' part: the leaves near the new viewpoint
        check();
    }
    CHECK(!splitHolds && !notAsLeaf && !orphaned && !drawnOff);
    CHECK(upgrades > 0 && downgrades > 0);
    CHECK(viewSurveyor.madeBy()[static_cast<std::size_t>(Why::Untagged)] == 0);
    std::printf("  motion: 256 units and back; %d upgrades, %d downgrades; %d leaves remade\n", upgrades, downgrades, viewSurveyor.remade());
}

// Open sea at full detail (versions.md v0.2.14 step f): over deep sea, the
// eager chunks include ones certain to be water; each such node at full
// detail is drawn as a box of static water, translucent only, at its own
// cell size; none at a coarser rung has one; far away, none is left.
void testWaterBoxes() {
    Surveyor viewSurveyor("lantern");
    SurveyorDraw& view = viewSurveyor.enableDrawing(registry(), 1);
    const Terrain& t = view.terrain();
    // Deep sea near (79362, 31911): the nearest point (on a 2,048-unit
    // grid) with the floor more than 200 down, so the chunks under
    // the surface are certain water (the classifier's margins).
    WorldPos vp{79362.0, 31911.0, 20.0};
    bool deep = false;
    // (Out to 400,000: land and sea areas are tens of miles across.)
    for (double r = 0; r < 400000 && !deep; r += 2048)
        for (double a = 0; a < 6.283 && !deep; a += 2048.0 / std::max(r, 2048.0)) {
            const WorldPos p{79362.0 + r * std::cos(a), 31911.0 + r * std::sin(a), 20.0};
            if (viewSurveyor.heightAt(p.x, p.y) < -200.0) vp = p, deep = true;
        }
    CHECK(deep);
    std::map<std::uint32_t, WorldMesh> meshes;
    auto settle = [&](const WorldPos& p) {
        for (int i = 0; i < 200; ++i) {
            for (SurveyorDraw::Upload& u : view.update(p)) meshes[u.item] = std::move(u.mesh);
            if (view.settled() && i > 1) break;
        }
    };
    settle(vp);
    int boxes = 0, wrong = 0;
    bool translucentOnly = true, sized = true;
    std::set<std::tuple<std::int64_t, std::int64_t, std::int64_t, int>> boxed;  // the boxes drawn, by place
    auto scan = [&] {
        boxes = wrong = 0;
        boxed.clear();
        std::vector<TerrainNodeId> stack(t.cubes().roots().begin(), t.cubes().roots().end());
        while (!stack.empty()) {
            const TerrainNodeId id = stack.back();
            stack.pop_back();
            const TerrainNode& n = t.node(id);
            if (n.certain() && n.content() == cartographer::Content::Water) {
                const std::vector<std::uint32_t> items = view.itemsOf(id);
                if (n.detail() != Detail::Full) {
                    wrong += items.empty() ? 0 : 1;
                } else if (!items.empty()) {
                    ++boxes;
                    boxed.insert({n.box.min.x, n.box.min.y, n.box.min.z, n.box.log2Size});
                    for (std::uint32_t item : items) {
                        const WorldMesh& m = meshes[item];
                        translucentOnly = translucentOnly && m.quads.empty() && !m.translucentQuads.empty();
                        sized = sized && m.cellLog2 == n.box.log2Size - cartographer::kChunkLog2;
                    }
                }
                continue;
            }
            if (!n.isLeaf())
                for (TerrainNodeId c : n.children()) stack.push_back(c);
        }
    };
    scan();
    CHECK(boxes > 0 && wrong == 0 && translucentOnly && sized);
    const int near = boxes;
    const auto before = boxed;
    settle({vp.x + 6000.0, vp.y, vp.z});
    scan();
    int kept = 0;
    for (const auto& b : before) kept += boxed.count(b) ? 1 : 0;
    CHECK(wrong == 0 && kept == 0);  // the first boxes released
    std::printf("  water boxes: %d over deep sea, translucent at their cell size; none kept 6,000 units away (%d there)\n", near, boxes);
}

// Diving into deep sea (found live: FATAL "invariant 1: installed but not
// meshed"): a certain-water leaf larger than a chunk, made while its detail
// was Full, is drawn as a water box, so the tree must call it meshed. The
// viewpoint dives from the surface to 150 down with the sweep asking for what
// it passes; the view's reports meet the tree's invariants all the way, and no
// installed node is left unmeshed.
// A valid state the API reaches only live, set up direct (testSeaDive): a
// classified uniform node made unproven, and unmeshed.
struct TerrainNodeTestAccess {
    static void unprove(TerrainNode& n) { n.made_->cls = TerrainNode::clsOf(n.content(), false); }
    static void unmesh(TerrainNode& n) { n.setMeshed(false); }
};

void testSeaDive() {
    // The world and place where it was found: open sea, diving from eye height.
    Surveyor viewSurveyor("01MA3SPVADRW97K0HZCS1SY0W7");
    SurveyorDraw& view = viewSurveyor.enableDrawing(registry(), 1);
    const Terrain& t = view.terrain();
    const WorldPos vp{544429215.4, -842456055.9, 5.0};
    double now = 0;
    int boxes = 0, bigBoxes = 0;
    for (double z = 5.0; z > -150.0; z -= 0.5) {
        const WorldPos p{vp.x, vp.y, z};
        for (int i = 0; i < 40; ++i) {
            now += 0.05;
            viewSurveyor.sweep(p, now);
            // What a diver's seen samples would ask for: the water about the viewpoint.
            for (double dx = -192.0; dx <= 192.0; dx += 64.0)
                for (double dz = -192.0; dz <= 0.0; dz += 64.0) viewSurveyor.want(static_cast<std::int64_t>(p.x + dx), static_cast<std::int64_t>(p.y), static_cast<std::int64_t>(p.z + dz), Why::Sample3D, now);
            (void)view.update(p, 4.0, 4.0, now);
        }
    }
    std::vector<TerrainNodeId> stack(t.cubes().roots().begin(), t.cubes().roots().end());
    int unmeshed = 0;
    while (!stack.empty()) {
        const TerrainNodeId id = stack.back();
        stack.pop_back();
        const TerrainNode& n = t.node(id);
        if (n.installed() && !n.meshed()) ++unmeshed;
        if (n.waterBox() && !view.itemsOf(id).empty()) {
            ++boxes;
            bigBoxes += n.box.log2Size > cartographer::kChunkLog2 ? 1 : 0;
        }
        if (!n.isLeaf())
            for (TerrainNodeId c : n.children()) stack.push_back(c);
    }
    CHECK(unmeshed == 0 && boxes > 0);
    // The sequence found live, made direct: a classified uniform-water node
    // made above its rung's size as a split node (unproven, unmeshed), then
    // found certain, then merged by the plan, is a water box and must be
    // meshed. Made from the water boxes larger than a chunk.
    int merged = 0, bad = 0;
    stack.assign(t.cubes().roots().begin(), t.cubes().roots().end());
    std::vector<TerrainNodeId> bigBoxLeaves;
    while (!stack.empty()) {
        const TerrainNodeId id = stack.back();
        stack.pop_back();
        const TerrainNode& n = t.node(id);
        if (!n.isLeaf()) {
            for (TerrainNodeId c : n.children()) stack.push_back(c);
        } else if (n.waterBox() && n.box.log2Size > cartographer::kChunkLog2) {
            bigBoxLeaves.push_back(id);
        }
    }
    // A shape set up direct, on the Surveyor's trees (tree-level setup,
    // until stage 4 makes it a tree unit test).
    Terrain& shape = SurveyorTestAccess::trees(viewSurveyor);  // tree-level setup
    for (TerrainNodeId id : bigBoxLeaves) {
        auto& made = const_cast<TerrainNode&>(t.node(id));
        TerrainNodeTestAccess::unprove(made);
        (void)shape.addChildren(id);
        TerrainNodeTestAccess::unmesh(made);
        shape.cubes().certify(shape.cube(id));
        if (!t.node(id).proven()) continue;  // the surface's extremes don't prove it
        shape.merge(id);
        ++merged;
        bad += t.node(id).waterBox() && !t.node(id).meshed() ? 1 : 0;
    }
    CHECK(merged > 0 && bad == 0);
    std::printf("  sea dive: no installed node unmeshed; %d water boxes drawn, %d of them larger than a chunk; %d split water nodes certified and merged, all meshed as boxes\n", boxes, bigBoxes, merged);
}

// The mesher bounded to a corner (the coarse meshes' 32³; bitmaskMeshPalette's
// extent): a Brick whose cells lie in its low 32³ meshes the same at extent 32
// as at 64, quad for quad, opaque, cutout and translucent, with normals or not.
// The Bricks: real terrain, drawable leaves of 128 to 512 over the ground (and
// the sea) made by the tree, downsampled as the view does.
void testMeshExtent() {
    namespace terra = cartographer::terra;
    const WorldgenTranslation tr(terra::palette(), testStates());
    const MeshContext ctx{registry(), testStates()};
    int meshes = 0, quads = 0, differ = 0, translucent = 0, bricksDiffer = 0;
    struct Place {
        const char* seed;
        std::optional<WorldPos> at;  // none: the seed's ground viewpoint
    };
    for (const Place& place : {Place{"lantern", {}}, Place{"states test", {}},
                               Place{"01MA3SPVADRW97K0HZCS1SY0W7", WorldPos{544429215.4, -842456055.9, 5.0}}}) {  // open sea (testSeaDive's)
        const char* seed = place.seed;
        Surveyor s(seed);
        const Terrain& t = s.trees();
        std::vector<std::unique_ptr<Brick<cartographer::WorldgenMaterial>>> bricks;
        s.setVisitor([&](TerrainNodeId, const cartographer::NodeData& d) {
            if (d.box().kind == NodeKind::Cube && d.box().log2Size > cartographer::kChunkLog2 && d.brick() &&
                !dynamic_cast<const UniformBrick<cartographer::WorldgenMaterial>*>(d.brick()))
                bricks.push_back(d.brick()->clone());
        });

        const WorldPos vp = place.at ? *place.at : groundViewpoint(seed);
        s.setViewpoint(vp);
        (void)s.plan();
        int made = 0;
        std::vector<TerrainNodeId> stack(t.cubes().roots().begin(), t.cubes().roots().end());
        while (!stack.empty() && made < 6) {
            const TerrainNodeId id = stack.back();
            stack.pop_back();
            const TerrainNode& n = t.node(id);
            if (!n.isLeaf()) {
                for (TerrainNodeId c : n.children()) stack.push_back(c);
                continue;
            }
            const double half = static_cast<double>(std::int64_t{1} << n.box.log2Size) / 2;
            const double g = s.heightAt(static_cast<double>(n.box.min.x) + half, static_cast<double>(n.box.min.y) + half);
            // Over the ground, or (at sea) holding the sea level and the floor below.
            const double z0 = static_cast<double>(n.box.min.z), z1 = z0 + 2 * half;
            const bool ground = g >= z0 && g < z1, sea = g < 0.0 && z0 <= g && z1 > -8.0;
            if (!n.atDrawSize() || n.box.log2Size == cartographer::kChunkLog2 || !(ground || sea)) continue;
            BuildStats stats;
            (void)s.makeLeaf(id, stats);
            ++made;
        }
        for (const auto& brick : bricks) {
            const std::vector<cartographer::WorldgenMaterial> cells = sub_cubes::downsample(*brick);
            const std::unique_ptr<Brick<cartographer::WorldgenMaterial>> coarse = cartographer::buildBrick(cells), fromCorner = cartographer::buildBrick(cells, 32);
            // The same Brick from the corner alone: its palette in the same order, every cell.
            const auto* pa = dynamic_cast<const PaletteBrick<cartographer::WorldgenMaterial>*>(coarse.get());
            const auto* pb = dynamic_cast<const PaletteBrick<cartographer::WorldgenMaterial>*>(fromCorner.get());
            bool sameBrick = (pa == nullptr) == (pb == nullptr);
            if (sameBrick && pa) {
                sameBrick = pa->entries() == pb->entries() && pa->width() == pb->width();
                for (std::uint32_t e = 0; sameBrick && e < pa->entries(); ++e) sameBrick = pa->entry(e) == pb->entry(e);
                for (std::uint32_t c = 0; sameBrick && c < kBrickCells; ++c) sameBrick = pa->indexAt(c) == pb->indexAt(c);
            }
            for (std::uint32_t c = 0; sameBrick && c < kBrickCells; ++c) sameBrick = coarse->at(c) == fromCorner->at(c);
            bricksDiffer += sameBrick ? 0 : 1;
            const std::unique_ptr<Brick<StateId>> states = tr.translate(coarse->clone());
            const auto* palette = dynamic_cast<const PaletteBrick<StateId>*>(states.get());
            if (!palette) continue;
            const std::vector<std::uint8_t> normals = slope::ofBrick(*palette, testStates());
            for (const std::uint8_t* nm : {static_cast<const std::uint8_t*>(nullptr), normals.data()}) {
                WorldMesh full, corner;
                bitmaskMeshPalette(*palette, ctx, true, full, nm);
                bitmaskMeshPalette(*palette, ctx, true, corner, nm, 32);
                ++meshes;
                quads += static_cast<int>(full.quads.size() + full.cutoutQuads.size() + full.translucentQuads.size());
                translucent += static_cast<int>(full.translucentQuads.size());
                differ += full.quads != corner.quads || full.cutoutQuads != corner.cutoutQuads || full.translucentQuads != corner.translucentQuads ? 1 : 0;
            }
        }
    }
    {
        // Made-up ground under water in the corner, for the translucent pass.
        auto b = makePaletteBrick<StateId>(2);
        b->append(kAirState);
        b->append(tr.state(terra::kStone));
        b->append(tr.state(terra::kWater));
        for (int z = 0; z < 32; ++z)
            for (int y = 0; y < 32; ++y)
                for (int x = 0; x < 32; ++x) {
                    const int floor = 6 + (x * 3 + y * 5) % 9;
                    b->setIndex(static_cast<std::uint32_t>(brickCellIndex(x, y, z)), z < floor ? 1u : z < 20 ? 2u : 0u);
                }
        WorldMesh full, corner;
        bitmaskMeshPalette(*b, ctx, true, full);
        bitmaskMeshPalette(*b, ctx, true, corner, nullptr, 32);
        ++meshes;
        quads += static_cast<int>(full.quads.size() + full.translucentQuads.size());
        translucent += static_cast<int>(full.translucentQuads.size());
        differ += full.quads != corner.quads || full.translucentQuads != corner.translucentQuads ? 1 : 0;
    }
    CHECK(meshes >= 4 && quads > 0 && translucent > 0 && differ == 0 && bricksDiffer == 0);
    std::printf("  mesh extent: %d coarse meshes (%d quads, %d translucent) the same at extent 32 as at 64: %s; their Bricks the same from the corner: %s\n", meshes, quads,
                translucent, differ == 0 ? "yes" : "no", bricksDiffer == 0 ? "yes" : "no");
}

// Underground (v0.2.15 step g): under 2D tiles the 3D is planned by
// distance, knowing nothing of the surface (where both
// exist both are drawn, the glitches deferred), and made when seen. Deep in
// the rock (no 3D tile within the handover) a leaf past the eager chunks
// can be wanted and is made; at the ground leaves are planned under 2D
// tiles, and nothing new is made.
void testUnderground() {
    SurveyorRules rules;
    rules.rungRadius = 96.0;  // a small sphere: the test's cost
    const WorldPos ground = groundViewpoint("cave test");
    // The drawable cube leaves planned beyond the handover from `at` (not the
    // eager ones): planned by distance there too, as everywhere.
    auto leavesBeyond = [&](const Terrain& t, const WorldPos& at) {
        int count = 0;
        std::vector<TerrainNodeId> stack(t.cubes().roots().begin(), t.cubes().roots().end());
        while (!stack.empty()) {
            const TerrainNodeId id = stack.back();
            stack.pop_back();
            const TerrainNode& n = t.node(id);
            if (n.detail() == Detail::None) continue;
            if (!n.isLeaf()) {
                for (TerrainNodeId c : n.children()) stack.push_back(c);
                continue;
            }
            if (!n.eager() && centreDistance(n.box, at) > rules.handover) ++count;
        }
        return count;
    };
    {
        Surveyor s("cave test");
        const Terrain& t = s.trees();
        s.setRules(rules);
        s.setViewpoint(ground);
        BuildStats b;
        (void)planAndBuild(s, &b);
        int made = 0;
        checkOctree(t, &made);
        CHECK(made > 0 && made <= 27);  // the eager chunks alone, as before: nothing is seen into the rock
        const int under = leavesBeyond(t, ground);
        CHECK(under > 0);
        std::printf("  underground: at the ground, %d leaves planned beyond the handover\n", under);
    }
    {
        // 3,000 below the ground (the surface beyond the handover, even under
        // the steep ground beside it).
        Surveyor s("cave test");
        const Terrain& t = s.trees();
        s.setRules(rules);
        const WorldPos deep{ground.x, ground.y, ground.z - 3000.0};
        s.setViewpoint(deep);
        (void)planAndBuild(s);
        const int under = leavesBeyond(t, deep);
        CHECK(under > 0);
        // A planned leaf past the eager chunks (the nearest unmade one at
        // least 150 away; the plan, not a fixed offset, says where one is):
        // wanted when seen, then made.
        std::optional<WorldPos> far;
        double farDist = 0.0;
        {
            std::vector<TerrainNodeId> stack(t.cubes().roots().begin(), t.cubes().roots().end());
            while (!stack.empty()) {
                const TerrainNode& n = t.node(stack.back());
                stack.pop_back();
                if (n.detail() == Detail::None) continue;
                if (!n.isLeaf()) {
                    for (TerrainNodeId c : n.children()) stack.push_back(c);
                    continue;
                }
                const double half = static_cast<double>(std::int64_t{1} << n.box.log2Size) / 2.0;
                const WorldPos c{static_cast<double>(n.box.min.x) + half, static_cast<double>(n.box.min.y) + half,
                                 static_cast<double>(n.box.min.z) + half};
                const double d = std::hypot(c.x - deep.x, c.y - deep.y, c.z - deep.z);
                if (n.eager() || d < 150.0 || (far && d >= farDist)) continue;
                if (t.cubes().plannedAt(static_cast<std::int64_t>(c.x), static_cast<std::int64_t>(c.y), static_cast<std::int64_t>(c.z)).answer != PlannedAnswer::Pending)
                    continue;
                far = c;
                farDist = d;
            }
        }
        CHECK(far.has_value());
        if (far) {
            const auto fx = static_cast<std::int64_t>(far->x), fy = static_cast<std::int64_t>(far->y), fz = static_cast<std::int64_t>(far->z);
            CHECK(s.want(fx, fy, fz, Why::Sample3D, 0.0));
            (void)s.build();
            const PlannedAnswer now = t.cubes().plannedAt(fx, fy, fz).answer;
            CHECK(now == PlannedAnswer::Drawn || now == PlannedAnswer::Empty);
        }
        std::printf("  underground: 1,500 down, %d leaves planned beyond the handover; one %.0f away wanted and made\n", under, farDist);
    }
}

// A certain solid chunk (octree step 6e) is made like any node, with a Brick
// and its occupancy, and answers Drawn: nothing is sampled
// again, and a ray that reaches it stops there. Nothing larger than a chunk
// is certain solid (cartographer::classify).
void testSolidChunks() {
    SurveyorRules rules;
    rules.rungRadius = 96.0;
    // 478 below the ground at the column of the cave view where rays were
    // seen to stop at solid chunks: the leaves of a block around it, wanted
    // as the sweep's walks would and made (certain siblings with them).
    Surveyor s("lantern");
    const Terrain& t = s.trees();
    const WorldPos deep{63598.0, 69632.0, s.heightAt(63598.0, 69632.0) - 478.0};
    s.setRules(rules);
    std::map<std::tuple<std::int64_t, std::int64_t, std::int64_t, int>, bool> bricks;  // made boxes: whether with a Brick
    s.setVisitor([&](TerrainNodeId, const cartographer::NodeData& d) {
        bricks[{d.box().min.x, d.box().min.y, d.box().min.z, d.box().log2Size}] = d.brick() != nullptr;
    });
    s.setViewpoint(deep);
    (void)planAndBuild(s);
    const std::int64_t x0 = static_cast<std::int64_t>(std::floor(deep.x)), y0 = static_cast<std::int64_t>(std::floor(deep.y)),
                       z0 = static_cast<std::int64_t>(std::floor(deep.z));
    constexpr std::int64_t kReach = 256;
    for (std::int64_t dz = -kReach; dz <= kReach; dz += 64)
        for (std::int64_t dy = -kReach; dy <= kReach; dy += 64)
            for (std::int64_t dx = -kReach; dx <= kReach; dx += 64) (void)s.want(x0 + dx, y0 + dy, z0 + dz, Why::Sample3D, 0.0);
    (void)s.build();
    // Certain solid: chunks only; each made with a Brick, an occupancy with
    // every block solid where its cells are, drawn by the plan's answer.
    int solidChunks = 0, withBrick = 0, withOccupancy = 0;
    bool onlyChunks = true, allDrawn = true;
    {
        std::vector<TerrainNodeId> stack(t.cubes().roots().begin(), t.cubes().roots().end());
        while (!stack.empty()) {
            const TerrainNode& n = t.node(stack.back());
            stack.pop_back();
            if (n.certain()) {
                if (n.content() == cartographer::Content::Solid) {
                    onlyChunks = onlyChunks && n.box.log2Size == cartographer::kChunkLog2;
                    ++solidChunks;
                    const auto it = bricks.find({n.box.min.x, n.box.min.y, n.box.min.z, n.box.log2Size});
                    withBrick += it != bricks.end() && it->second ? 1 : 0;
                    withOccupancy += n.occupancy() && n.occupancy()->any() ? 1 : 0;
                    const std::int64_t h = (std::int64_t{1} << n.box.log2Size) / 2;
                    allDrawn = allDrawn && t.cubes().plannedAt(n.box.min.x + h, n.box.min.y + h, n.box.min.z + h).answer == PlannedAnswer::Drawn;
                }
                continue;
            }
            if (!n.isLeaf())
                for (TerrainNodeId c : n.children()) stack.push_back(c);
        }
    }
    CHECK(onlyChunks);
    CHECK(solidChunks > 0);
    CHECK(withBrick == solidChunks && withOccupancy == solidChunks && allDrawn);
    CHECK(s.remade() == 0);
    CHECK(s.validate().empty());
    std::printf("  solid chunks: %d certain solid nodes, all chunks, %d with a Brick, %d with an occupancy; all answer Drawn\n", solidChunks, withBrick,
                withOccupancy);
}

// A node made for no sighting (only the sweep asked for it) stands at probes
// until a seen sample lands on a sub-cube (octree step 6e): that sub-cube alone
// installs its coarse mesh. A node made for a sighting installs coarse at once,
// and an always fine one (the viewpoint's own seed) fine, whatever its content.
void testUnseenProbes() {
    SurveyorRules rules;
    rules.rungRadius = 96.0;
    Surveyor viewSurveyor("lantern", rules);
    SurveyorDraw& view = viewSurveyor.enableDrawing(registry(), 1);
    const Terrain& t = view.terrain();
    const WorldPos deep{63598.0, 69632.0, viewSurveyor.heightAt(63598.0, 69632.0) - 478.0};
    (void)view.update(deep);
    const std::int64_t x0 = static_cast<std::int64_t>(std::floor(deep.x)), y0 = static_cast<std::int64_t>(std::floor(deep.y)),
                       z0 = static_cast<std::int64_t>(std::floor(deep.z));
    constexpr std::int64_t kReach = 256;
    // The west half asked for as the sweep would, the rest as a sample would.
    for (std::int64_t dz = -kReach; dz <= kReach; dz += 64)
        for (std::int64_t dy = -kReach; dy <= kReach; dy += 64)
            for (std::int64_t dx = -kReach; dx <= kReach; dx += 64)
                (void)viewSurveyor.want(x0 + dx, y0 + dy, z0 + dz, dx < 0 ? Why::Sweep : Why::Sample3D, 0.0);
    for (int i = 0; i < 400 && !(view.settled() && t.requestCount() == 0); ++i) {
        (void)view.update(deep);
    }
    CHECK(registry().defs()[*registry().find("probe")].material.probe);  // the probe block is the probe material (its pixels fill the probe sample)
    int unseenNodes = 0, seenNodes = 0, fineSeed = 0, probes = 0, wrong = 0, solidUnseen = 0, solidSeen = 0;
    TerrainNodeId target = kNoTerrainNode;
    std::vector<TerrainNodeId> stack(t.cubes().roots().begin(), t.cubes().roots().end());
    while (!stack.empty()) {
        const TerrainNodeId id = stack.back();
        const TerrainNode& n = t.node(id);
        stack.pop_back();
        if (!n.isLeaf()) {
            for (TerrainNodeId c : n.children()) stack.push_back(c);
            continue;
        }
        const auto sc = view.subCubes(id);
        if (!n.meshed() || !sc) continue;
        const bool solid = n.content() == cartographer::Content::Solid;
        (n.unseen ? unseenNodes : seenNodes) += 1;
        if (n.unseen && !n.alwaysFine()) solidUnseen += solid ? 1 : 0;
        if (!n.unseen) solidSeen += solid ? 1 : 0;
        for (const SurveyorDraw::SubCube& c : *sc) {
            if (c.quads == 0) continue;
            if (n.alwaysFine()) {
                fineSeed += c.mesh == SurveyorDraw::SubMesh::Fine ? 1 : 0;
                wrong += c.mesh != SurveyorDraw::SubMesh::Fine ? 1 : 0;
            } else if (n.unseen) {
                probes += c.mesh == SurveyorDraw::SubMesh::Probe ? 1 : 0;
                wrong += c.mesh != SurveyorDraw::SubMesh::Probe ? 1 : 0;
                if (target == kNoTerrainNode) target = id;
            } else {
                wrong += c.mesh == SurveyorDraw::SubMesh::Probe ? 1 : 0;
            }
        }
    }
    CHECK(unseenNodes > 0 && seenNodes > 0 && probes > 0 && wrong == 0);
    CHECK(view.subCubeStats().subProbes == probes);
    CHECK(viewSurveyor.validate().empty());
    // A sample on one probe's item: that sub-cube alone installs coarse.
    CHECK(target != kNoTerrainNode);
    if (target == kNoTerrainNode) return;
    const auto sc = *view.subCubes(target);
    int octant = -1, before = 0;
    for (int o = 0; o < 8; ++o) {
        if (sc[static_cast<std::size_t>(o)].quads == 0) continue;
        if (octant < 0) octant = o;
        before += sc[static_cast<std::size_t>(o)].mesh == SurveyorDraw::SubMesh::Probe ? 1 : 0;
    }
    seen::Sample sample;
    sample.item = sc[static_cast<std::size_t>(octant)].item + 1;
    view.noteSamples({sample}, 1.0);
    int left = 0;
    for (const SurveyorDraw::SubCube& c : *view.subCubes(target)) left += c.mesh == SurveyorDraw::SubMesh::Probe ? 1 : 0;
    CHECK(left == before - 1 && view.subCubes(target)->at(static_cast<std::size_t>(octant)).mesh != SurveyorDraw::SubMesh::Probe);
    CHECK(view.subCubeStats().subProbes == probes - 1);
    CHECK(viewSurveyor.validate().empty());
    std::printf("  unseen probes: %d nodes made for the sweep (%d solid) at %d sub-cube probes, %d for a sighting (%d solid) installed, %d always fine at fine; "
                "a sample on one installed it alone\n",
                unseenNodes, solidUnseen, probes, seenNodes, solidSeen, fineSeed);
}

// The Surveyor's frontier probes (octree step 6e), at the underground
// scenario's camera: a probe for each unmade draw leaf within the handover that
// lies wholly below its column's lowest sampled surface (less the margin), beside
// a made node that isn't certain solid, and for no other; one retired once its
// node is made and installed.
// The underground scenario's cave (v0.2.26 b: one walk for both): the
// frontier probes, and coverage.
//
// Coverage (invariant 19; attic/surveyor-overhaul.md stage 1): in the
// underground scenario's cave, with every install at once, no wanted draw
// leaf within the 3D's reach that is open to see-through space stands with
// nothing covering it, as the terrain fills in, settles and the viewpoint
// moves. Underground it holds (stage 2e: the probe rule over whole faces,
// make before break); the surface stratum waits for cover by the 2D.
//
// The frontier probes (octree step 6e): every flagged leaf meets the probe
// rule, and every unmade leaf meeting it within the handover is flagged; a
// seen sample on a flagged probe makes its node; a flagged leaf split loses
// its flag and probe.
void testFrontierProbes() {
    SurveyorRules rules;
    Surveyor viewSurveyor("01MA16P7R3Z35V2EECHCB2WC8P", rules);
    SurveyorDraw& view = viewSurveyor.enableDrawing(registry(), 1);
    view.setCountingUncovered(true);  // coverage
    const Terrain& t = view.terrain();
    const WorldPos cave{-871766501.5, -783496808.3, 4098.6};
    // The renderer installs and draws what the view gives it: drawFlags reports it back.
    auto frame = [&](const WorldPos& at) {
        (void)view.update(at);
        (void)view.drawFlags([](std::uint32_t) { return std::numeric_limits<std::uint64_t>::max(); });
    };
    for (int i = 0; i < 80; ++i) {
        frame(cave);
        if (i > 3 && view.settled()) break;
    }
    // Every flagged leaf meets the rule, and every unmade leaf that meets it is flagged.
    int flagged = 0, probed = 0, wrong = 0, candidates = 0, suppressed = 0, worstWrong = 0;
    TerrainNodeId first = kNoTerrainNode;
    auto scan = [&] {
        flagged = probed = wrong = candidates = 0;
        first = kNoTerrainNode;
        std::vector<TerrainNodeId> stack(t.cubes().roots().begin(), t.cubes().roots().end());
        while (!stack.empty()) {
            const TerrainNodeId id = stack.back();
            stack.pop_back();
            const TerrainNode& n = t.node(id);
            if (!n.isLeaf()) {
                for (TerrainNodeId c : n.children()) stack.push_back(c);
                continue;
            }
            const std::int64_t half = (std::int64_t{1} << n.box.log2Size) / 2;
            const bool drawnOver = t.cubes().drawnAt(n.box.min.x + half, n.box.min.y + half, n.box.min.z + half) != kNoTerrainNode;
            // The rule (stage 2e): wanted, unmade, not eager, at its draw size,
            // underground, open through any part of a face.
            const bool rule = n.detail() != Detail::None && n.atDrawSize() && !n.classified() && !n.eager() &&
                              t.stratumOf(n.box) == Terrain::Stratum::Underground && t.exposed(n.box);
            const bool inReach = view.surveyor().distanceTo(n.box) <= view.surveyor().rules().handover;
            const bool flaggedHere = t.isIndexed(TreeIndex::OwesProbe, id) && inReach && !drawnOver;
            // (The distance limit is the Surveyor's; a leaf past it is flagged for no one.)
            if (rule && drawnOver) ++suppressed;  // over drawn terrain (a held parent's): never flagged
            if (flaggedHere) {
                ++flagged;
                wrong += rule ? 0 : 1;
                probed += view.probeOf(id).has_value() ? 1 : 0;
                if (first == kNoTerrainNode) first = id;
            } else if (rule && !drawnOver) {
                ++candidates;  // meets the rule, not flagged: only past the handover
                wrong += inReach ? 1 : 0;
            }
        }
        worstWrong = std::max(worstWrong, wrong);
    };
    const int settledUncovered = view.coverage().uncovered;  // coverage
    scan();
    CHECK(flagged > 0 && wrong == 0 && probed == flagged);
    // Moving, so the plan upgrades and downgrades with parents held: no flagged leaf lies over drawn terrain, at any step.
    WorldPos last = cave;
    for (int step = 1; step <= 8; ++step) {
        last = WorldPos{cave.x + 40.0 * step, cave.y, cave.z};
        for (int i = 0; i < 6; ++i) frame(last);
        scan();
    }
    CHECK(worstWrong == 0);
    CHECK(viewSurveyor.validate().empty());
    {
        // Coverage over the settling and the walk: underground, held since
        // stage 2e; the surface stratum waits for cover by the 2D (with the new
        // design).
        const SurveyorDraw::Coverage& c = view.coverage();
        CHECK(c.maxByStratum[static_cast<std::size_t>(Terrain::Stratum::Underground)] == 0);
        EXPECT_UNTIL("cover by the 2D (the surface stratum)", c.max == 0);
        std::printf("  coverage: %d leaves uncovered once settled, at most %d (underground %d, surface %d, sky %d) over %ld updates with any\n",
                    settledUncovered, c.max, c.maxByStratum[0], c.maxByStratum[1], c.maxByStratum[2], c.updatesWith);
    }
    // A seen sample on a flagged node's probe asks for the node (Why::Probe),
    // which is made, flagged no more, and its probe retired once installed.
    CHECK(first != kNoTerrainNode && view.probeOf(first).has_value());
    if (first == kNoTerrainNode || !view.probeOf(first)) return;
    const int byProbeBefore = viewSurveyor.madeBy()[static_cast<std::size_t>(Why::Probe)];
    const std::size_t requestsBefore = t.requestCount();
    view.noteSamples({seen::Sample{0, 0, *view.probeOf(first) + 1}}, 0.0);
    CHECK(t.requestCount() == requestsBefore + 1);
    for (int i = 0; i < 80 && (view.probeOf(first).has_value() || !t.node(first).classified()); ++i) frame(last);
    CHECK(t.node(first).classified() && !t.isIndexed(TreeIndex::OwesProbe, first) && !view.probeOf(first).has_value());
    CHECK(viewSurveyor.madeBy()[static_cast<std::size_t>(Why::Probe)] == byProbeBefore + 1);
    CHECK(viewSurveyor.validate().empty());
    // A flagged leaf the plan splits (the viewpoint moved to it) is flagged no
    // more and its probe retired: the flag was left set on the split node, and
    // its probe stood over it (invariant 17).
    TerrainNodeId big = kNoTerrainNode;
    {
        std::vector<TerrainNodeId> stack(t.cubes().roots().begin(), t.cubes().roots().end());
        while (!stack.empty() && big == kNoTerrainNode) {
            const TerrainNodeId id = stack.back();
            stack.pop_back();
            const TerrainNode& n = t.node(id);
            if (!n.isLeaf()) {
                for (TerrainNodeId c : n.children()) stack.push_back(c);
            } else if (t.isIndexed(TreeIndex::OwesProbe, id) && view.probeOf(id) && n.box.log2Size > cartographer::kChunkLog2) {
                big = id;
            }
        }
    }
    CHECK(big != kNoTerrainNode);
    bool splitClean = false;
    if (big != kNoTerrainNode) {
        const NodeBox b = t.node(big).box;
        const double s2 = static_cast<double>(std::int64_t{1} << b.log2Size) / 2;
        const WorldPos at{static_cast<double>(b.min.x) + s2, static_cast<double>(b.min.y) + s2, static_cast<double>(b.min.z) + s2};
        for (int i = 0; i < 6; ++i) frame(at);
        splitClean = !t.node(big).isLeaf() && !t.isIndexed(TreeIndex::OwesProbe, big) && !view.probeOf(big).has_value();
        CHECK(splitClean);
        CHECK(viewSurveyor.validate().empty());
    }
    std::printf("  frontier probes: %d leaves flagged, %d with a probe, %d rule-meeting leaves beyond the handover, %d over drawn terrain never flagged (over 8 moves); "
                "one made and its probe retired; one split, its flag cleared and probe retired: %s\n",
                flagged, probed, candidates, suppressed, splitClean ? "yes" : "no");
}

// The 2D standing as a probe for the missing 3D (octree step 6e): a column node in the
// 3D's reach at the quadtree's finest size (the cap, spacing 8, 512 units with 3D on)
// carries kTerrain2DProbe, and no other does; with 3D off, none.
void testTwoDProbeKind() {
    SurveyorRules rules;
    rules.rungRadius = 96.0;
    Surveyor viewSurveyor("lantern", rules);
    SurveyorDraw& view = viewSurveyor.enableDrawing(registry(), 1);
    const WorldPos vp = groundViewpoint("lantern");
    for (int i = 0; i < 60; ++i) {
        (void)view.update(vp);
        (void)view.drawFlags([](std::uint32_t) { return std::numeric_limits<std::uint64_t>::max(); });
        if (i > 3 && view.settled()) break;
    }
    const Terrain& t = view.terrain();
    const double cap = view.surveyor().capSpacing();
    int flagged = 0, inReachOther = 0, wrong = 0;
    std::set<int> sizes;
    std::vector<TerrainNodeId> stack(t.columns().roots().begin(), t.columns().roots().end());
    while (!stack.empty()) {
        const TerrainNodeId id = stack.back();
        stack.pop_back();
        const TerrainNode& n = t.node(id);
        if (!n.isLeaf())
            for (TerrainNodeId c : n.children()) stack.push_back(c);
        const std::uint8_t kind = view.terrainKind(id);
        const bool inReach = (kind & SurveyorDraw::kTerrainInReach) != 0, probe = (kind & SurveyorDraw::kTerrain2DProbe) != 0;
        const bool finest = static_cast<double>(std::int64_t{1} << n.box.log2Size) / cartographer::kGridSamples <= cap;
        if (probe) ++flagged, sizes.insert(n.box.log2Size);
        else if (inReach) ++inReachOther;
        wrong += probe != (inReach && finest) ? 1 : 0;
    }
    CHECK(cap == 8.0 && flagged > 0 && inReachOther > 0 && wrong == 0 && sizes == std::set<int>{9});
    rules.threeD = false;
    Surveyor flatSurveyor("lantern", rules);
    SurveyorDraw& flat = flatSurveyor.enableDrawing(registry(), 1);
    for (int i = 0; i < 20; ++i) (void)flat.update(vp);
    bool none = true;
    std::vector<TerrainNodeId> st(flat.terrain().columns().roots().begin(), flat.terrain().columns().roots().end());
    while (!st.empty()) {
        const TerrainNodeId id = st.back();
        st.pop_back();
        const TerrainNode& n = flat.terrain().node(id);
        if (!n.isLeaf())
            for (TerrainNodeId c : n.children()) st.push_back(c);
        none = none && (flat.terrainKind(id) & SurveyorDraw::kTerrain2DProbe) == 0;
    }
    CHECK(none);
    std::printf("  2D probe kind: %d column nodes flagged, all of size 512 (the cap); %d other in-reach nodes not; none with 3D off\n", flagged,
                inReachOther);
}

// --- v0.2.16 step b: the trees' states, case by case ---------------------------
// The cases of design/terrain-states.md, each the behaviour wanted: those
// that don't hold yet are EXPECT_UNTIL the sub-step that fixes them (b4
// holding and merging, b5 the draw rule between the trees, b7 the point
// query), so the fix shows as one turning into a CHECK.

namespace {

// A view driven by hand: updates, the renderer's installs (all, or none
// yet), and the draw flags, with the 3D made where a test asks (the GPU's
// signals don't run headless).
// Ground points (just inside the ground) on a 32-unit grid, within a
// distance of the viewpoint (to the point): where fill3D and the cases ask
// for the 3D, in place of v0.2.14's 3D tiles.
std::vector<std::array<double, 3>> groundWithin(SurveyorDraw& view, const WorldPos& vp, double reach) {
    std::vector<std::array<double, 3>> out;
    const auto c = [](double v) { return std::floor(v / 32.0) * 32.0 + 16.0; };
    for (double y = c(vp.y - reach); y <= vp.y + reach; y += 32.0)
        for (double x = c(vp.x - reach); x <= vp.x + reach; x += 32.0) {
            const double z = view.standingHeight(x, y) - 0.5;
            const glm::dvec3 d(x - vp.x, y - vp.y, z - vp.z);
            if (glm::length(d) < reach) out.push_back({x, y, z});
        }
    return out;
}

struct Rig {
    Surveyor surveyor;  // beside its render items (stage 3a)
    SurveyorDraw& view;
    std::map<std::uint32_t, std::uint64_t> installed;
    std::vector<SurveyorDraw::Upload> pending;
    std::vector<TerrainNodeId> drawnNodes;
    double now = 0.0;
    int requests = 0;  // Cartographer requests since the counter was cleared
    int reinstalled = 0;  // nodes meshed from the view's held meshes (octree step 5)

    Rig(const std::string& seed, const SurveyorRules& rules) : surveyor(seed, rules), view(surveyor.enableDrawing(registry(), 1)) {}
    const Terrain& terrain() const { return surveyor.trees(); }
    int violations = 0;  // the trees' invariants broken, over every update (b8)
    // Nodes cases have taken (drawnCubeNode), by box: cases share a rig (v0.2.26 b).
    std::set<std::tuple<std::int64_t, std::int64_t, std::int64_t, int>> taken;
    std::set<std::tuple<std::int64_t, std::int64_t, std::int64_t, int>> takenSubCubes;  // coarseSubCube's, by box and octant
    ~Rig() { CHECK(violations == 0); CHECK(leaks == 0); }
    // The renderer's model: each item's latest version handed out and whether
    // that mesh draws anything. An item the view no longer owns must have been
    // handed an empty mesh, else its old one stays on the GPU (retiring an
    // item reaches the renderer).
    std::map<std::uint32_t, std::pair<std::uint64_t, bool>> latest;
    int leaks = 0;
    // An update's uploads, into the renderer's queue and its model.
    void receive(std::vector<SurveyorDraw::Upload>&& ups) {
        for (SurveyorDraw::Upload& u : ups) {
            auto& l = latest[u.item];
            if (u.version >= l.first) l = {u.version, !u.mesh.empty()};
            pending.push_back(std::move(u));
        }
        checkLeaks();
    }
    void checkLeaks() {
        const std::set<std::uint32_t> live = view.liveItems();
        int n = 0;
        for (const auto& [item, l] : latest)
            if (l.second && live.count(item) == 0) {
                if (n++ < 3) std::printf("  item %u: retired, its mesh (v%llu) never cleared\n", item, static_cast<unsigned long long>(l.first));
            }
        leaks += n;
    }
    // The renderer's per-item flags as the view sets them (chunkFlags,
    // terrainKinds), kept across calls as the renderer keeps them.
    std::map<std::uint32_t, std::uint8_t> chunkFlag, terrainKind;
    void syncFlags() {
        for (const auto& [item, f] : view.chunkFlags()) chunkFlag[item] = f;
        for (const auto& [item, k] : view.terrainKinds()) terrainKind[item] = k;
    }
    void update(const WorldPos& vp) {
        syncFlags();
        receive(view.update(vp));
        requests += view.stats().build.requests;
        reinstalled += view.stats().build.reinstalled;
        now += 1.0 / 60.0;
    }
    void install() {
        for (const SurveyorDraw::Upload& u : pending) {
            std::uint64_t& v = installed[u.item];
            v = std::max(v, u.version);
        }
        pending.clear();
    }
    void flags() {
        struct Check {  // after the reports the draw flags send back
            Rig& r;
            ~Check() {
                // The system's validity, one call (stage 3d): the trees, the
                // Surveyor's state, the render items' own (14, 15, 17).
                const std::vector<std::string> broken = r.surveyor.validate();
                for (std::size_t i = 0; i < broken.size() && i < 3; ++i) std::printf("  invariant broken: %s\n", broken[i].c_str());
                r.violations += static_cast<int>(broken.size());
                // 14's second half, against what the renderer has: a node
                // reported installed has a mesh installed for each item.
                int early = 0;
                for (TerrainNodeId id = 0; id < static_cast<TerrainNodeId>(r.view.terrain().nodeSlots()); ++id) {
                    const TerrainNode& n = r.view.terrain().node(id);
                    if (!n.live || !n.installed()) continue;
                    for (std::uint32_t item : r.view.itemsOf(id)) early += r.installed[item] == 0 ? 1 : 0;
                }
                if (early > 0) std::printf("  invariant broken: 14: %d items of nodes reported installed have no mesh installed\n", early);
                r.violations += early;
            }
        } check{*this};
        (void)view.drawFlags(
            [&](std::uint32_t item) {
                const auto it = installed.find(item);
                return it == installed.end() ? std::uint64_t{0} : it->second;
            },
            &drawnNodes);
    }
    // (Octree step 5) seen samples on a node's sub-cubes, the octants in
    // `octants` (as the renderer's read-back would report them).
    void see(TerrainNodeId id, std::uint8_t octants) {
        const auto sc = view.subCubes(id);
        if (!sc) return;
        std::vector<seen::Sample> samples;
        for (int o = 0; o < 8; ++o)
            if ((octants >> o & 1u) != 0 && (*sc)[static_cast<std::size_t>(o)].quads > 0)
                samples.push_back({0, 0, (*sc)[static_cast<std::size_t>(o)].item + 1});
        view.noteSamples(samples, now);
    }
    void settle(const WorldPos& vp) {
        for (int i = 0; i < 4000; ++i) {
            update(vp);
            install();
            flags();
            if (view.settled() && pending.empty()) break;
        }
    }
    // The 3D made over the ground within the handover (as the signals
    // would, for what a viewer sees), then settled.
    void fill3D(const WorldPos& vp) {
        const std::vector<std::array<double, 3>> asks = groundWithin(view, vp, view.surveyor().rules().handover);
        for (int pass = 0; pass < 64; ++pass) {
            int asked = 0;
            for (const auto& p : asks) {
                if (surveyor.want(static_cast<std::int64_t>(std::floor(p[0])), static_cast<std::int64_t>(std::floor(p[1])),
                                   static_cast<std::int64_t>(std::floor(p[2])), Why::Sample3D, now))
                    ++asked;
                if (asked >= 200) break;
            }
            settle(vp);
            if (asked == 0) break;
        }
    }
    // The 3D under each point asked for and settled (a surface between
    // fill3D's samples can cross a chunk boundary).
    void fillAt(const std::vector<std::array<double, 3>>& points, const WorldPos& vp) {
        for (std::size_t k = 0; k < points.size(); k += 200) {
            for (std::size_t i = k; i < std::min(points.size(), k + 200); ++i)
                (void)surveyor.want(static_cast<std::int64_t>(std::floor(points[i][0])), static_cast<std::int64_t>(std::floor(points[i][1])),
                                     static_cast<std::int64_t>(std::floor(points[i][2])), Why::Sample3D, now);
            settle(vp);
        }
    }
    // Which drawn nodes draw a point: column nodes over (x, y), cube nodes
    // holding (x, y, z).
    std::pair<int, int> drawers(double x, double y, double z) const {
        int twoD = 0, threeD = 0;
        for (TerrainNodeId id : drawnNodes) {
            const TerrainNode& n = view.terrain().node(id);
            const double s = sizeOf(n), x0 = static_cast<double>(n.box.min.x), y0 = static_cast<double>(n.box.min.y);
            if (x < x0 || x >= x0 + s || y < y0 || y >= y0 + s) continue;
            if (n.box.kind == NodeKind::Column) ++twoD;
            else if (z >= static_cast<double>(n.box.min.z) && z < static_cast<double>(n.box.min.z) + s) ++threeD;
        }
        return {twoD, threeD};
    }
    // Surface points (just inside the ground) on a grid around a point.
    std::vector<std::array<double, 3>> surface(const WorldPos& at, double radius, double step) {
        std::vector<std::array<double, 3>> out;
        for (double y = at.y - radius; y <= at.y + radius; y += step)
            for (double x = at.x - radius; x <= at.x + radius; x += step) out.push_back({x, y, view.standingHeight(x, y) - 0.5});
        return out;
    }
    // Of the points, those drawn by nobody.
    int undrawn(const std::vector<std::array<double, 3>>& points) const {
        // No points, no proof (v0.2.26 b: a case on a shared scene whose node
        // held no ground passed by counting nothing).
        CHECK(!points.empty());
        int n = 0;
        for (const auto& p : points) {
            const auto [a, b] = drawers(p[0], p[1], p[2]);
            n += a + b == 0 ? 1 : 0;
        }
        return n;
    }
    bool drawn(TerrainNodeId id) const { return std::find(drawnNodes.begin(), drawnNodes.end(), id) != drawnNodes.end(); }
};

SurveyorRules stateRules() {
    SurveyorRules r;
    // (The rungs at their default: one radius scales every band now, octree
    // stage 4b, and these cases were placed in the default bands.)
    // A node splits within its size's whole radius here, not within its
    // children's fine reach (fineReach / 2 of it): these cases were written to
    // the radii (octree, unified nodes stage 4; testRungs and the fine-reach
    // cases set their own).
    r.fineReach = 2.0;
    return r;
}

// A drawn cube draw node of `log2` nearest a distance from the viewpoint,
// made by asking for the ground under a point that far out along x.
std::optional<TerrainNodeId> drawnCubeNode(Rig& rig, const WorldPos& vp, int log2, double distance) {
    // Along +x first, then the other axes and the diagonals; a node an
    // earlier case on the same rig took is passed over (v0.2.26 b: cases
    // share a scene), so each gets one nobody has seen, split or withdrawn.
    constexpr double kD = 0.70710678118654752;
    constexpr double kDirs[8][2] = {{1.0, 0.0}, {0.0, 1.0}, {-1.0, 0.0}, {0.0, -1.0}, {kD, kD}, {-kD, kD}, {-kD, -kD}, {kD, -kD}};
    for (const auto& dir : kDirs)
        for (double d = distance; d < distance + 512.0; d += 32.0) {
            const double x = vp.x + d * dir[0], y = vp.y + d * dir[1];
            const double z = rig.view.standingHeight(x, y) - 0.5;
            (void)rig.surveyor.want(static_cast<std::int64_t>(std::floor(x)), static_cast<std::int64_t>(std::floor(y)),
                                     static_cast<std::int64_t>(std::floor(z)), Why::Sample3D, rig.now);
            rig.settle(vp);
            for (TerrainNodeId id : rig.drawnNodes) {
                const TerrainNode& n = rig.view.terrain().node(id);
                const double s = sizeOf(n);
                if (n.box.kind == NodeKind::Cube && n.box.log2Size == log2 && x >= static_cast<double>(n.box.min.x) &&
                    x < static_cast<double>(n.box.min.x) + s && y >= static_cast<double>(n.box.min.y) &&
                    y < static_cast<double>(n.box.min.y) + s && z >= static_cast<double>(n.box.min.z) &&
                    z < static_cast<double>(n.box.min.z) + s &&  // the ground in it, as on +x before
                    rig.taken.insert({n.box.min.x, n.box.min.y, n.box.min.z, n.box.log2Size}).second)
                    return id;
            }
        }
    return std::nullopt;
}

}  // namespace

// Cases 1 and 3 (the 2D and the 3D): with the 3D made over the ground
// within the handover, the ground near the viewpoint is drawn everywhere,
// and the 3D never changes which 2D is drawn (octree step 6a).
void caseStatesTwoDAndThreeD(Rig& rig, const WorldPos& vp) {
    const auto points = rig.surface(vp, 900.0, 24.0);
    rig.fillAt(points, vp);
    const int none = rig.undrawn(points);
    const Coverage covered = coverageOf(rig.view.terrain(), rig.drawnNodes);
    int whole = 0, partly = 0;
    std::set<TerrainNodeId> columns;
    for (TerrainNodeId id : rig.drawnNodes) {
        const TerrainNode& n = rig.view.terrain().node(id);
        if (n.box.kind != NodeKind::Column) continue;
        columns.insert(id);
        const auto [cov, total] = covered.of(n);
        whole += cov == total ? 1 : 0;
        partly += cov > 0 && cov < total ? 1 : 0;
    }
    // Case 3 (octree step 6a): the 3D never changes which 2D is drawn (the
    // stencil keeps the 2D off the 3D's pixels): the column nodes drawn
    // are the same with the 3D hidden.
    rig.view.setShown(true, false);
    rig.flags();
    std::set<TerrainNodeId> without;
    for (TerrainNodeId id : rig.drawnNodes)
        if (rig.view.terrain().node(id).box.kind == NodeKind::Column) without.insert(id);
    rig.view.setShown(true, true);
    rig.flags();
    CHECK(!covered.columns.empty());
    CHECK(columns == without);  // case 3
    CHECK(none == 0);           // case 1
    std::printf("  states, 2D and 3D: %zu chunk columns the 3D covers; %zu column nodes drawn (%d covered whole, %d partly), "
                "the same %s with the 3D hidden; of %zu ground points within 900, %d drawn by nobody\n",
                covered.columns.size(), columns.size(), whole, partly,
                columns == without ? "yes" : "no", points.size(), none);
}

// Case 17: ground the 3D doesn't reach (with the 3D's reach, reach3D, cut to
// the handover, among steep mountains): the 2D draws what the 3D doesn't
// (b5; before, v0.2.14's 3D tiles left it drawn by nobody).
void testStatesBeyondReach() {
    SurveyorRules rules = stateRules();
    rules.reach3D = rules.handover;
    // Among steep mountains: mountains.json's camera and seed.
    Rig rig(kMountainsSeed, rules);
    const WorldPos vp = kMountainsCamera;
    rig.settle(vp);
    rig.fill3D(vp);
    // Ground out to half again the 3D's reach, outside every cube root (no
    // 3D planned there): a steep slope rising out of the octree.
    std::vector<std::array<double, 3>> beyond;
    for (const auto& p : groundWithin(rig.view, vp, rules.reach3D * 1.5)) {
        const auto cell = [](double v) { return static_cast<std::int64_t>(std::floor(v)); };
        bool inRoot = false;
        for (TerrainNodeId r : rig.view.terrain().cubes().roots()) {
            const NodeBox& rb = rig.view.terrain().node(r).box;
            const std::int64_t rs = std::int64_t{1} << rb.log2Size;
            inRoot = inRoot || (cell(p[0]) >= rb.min.x && cell(p[0]) < rb.min.x + rs && cell(p[1]) >= rb.min.y && cell(p[1]) < rb.min.y + rs &&
                                cell(p[2]) >= rb.min.z && cell(p[2]) < rb.min.z + rs);
        }
        if (!inRoot) beyond.push_back(p);
    }
    rig.fillAt(beyond, vp);
    const int none = rig.undrawn(beyond);
    CHECK(!beyond.empty());
    CHECK(none == 0);  // case 17 (b5: the 2D draws what the 3D doesn't)
    std::printf("  states, beyond the 3D's reach: %zu ground points outside every cube root, %d drawn by nobody\n", beyond.size(), none);
}

// Cases 2 and 4 (octree step 6a): a column node partly under the drawn
// 3D is drawn, at its true height (no sinking); where both trees draw one
// point of the ground, the column node's items are the 2D in the reach
// (SurveyorDraw::terrainKind), so the renderer draws them after the 3D, in
// the second G-buffer pass, only where the 3D drew nothing (the stencil;
// the GPU side is checked on captures).
void caseStatesBoth(Rig& rig, const WorldPos& vp) {
    const Coverage covered = coverageOf(rig.view.terrain(), rig.drawnNodes);
    int partly = 0;
    for (TerrainNodeId id : rig.drawnNodes) {
        const TerrainNode& n = rig.view.terrain().node(id);
        if (n.box.kind != NodeKind::Column) continue;
        const auto [cov, total] = covered.of(n);
        partly += cov > 0 && cov < total ? 1 : 0;
    }
    CHECK(partly > 0);  // case 2
    int both = 0, notInReach = 0;
    constexpr std::uint8_t kInReach2D = SurveyorDraw::kTerrain2D | SurveyorDraw::kTerrainInReach;
    for (const auto& p : rig.surface(vp, 900.0, 24.0)) {
        const auto [twoD, threeD] = rig.drawers(p[0], p[1], p[2]);
        if (twoD == 0 || threeD == 0) continue;
        ++both;
        for (TerrainNodeId id : rig.drawnNodes) {
            const TerrainNode& n = rig.view.terrain().node(id);
            const double x0 = static_cast<double>(n.box.min.x), y0 = static_cast<double>(n.box.min.y);
            if (n.box.kind == NodeKind::Column && p[0] >= x0 && p[0] < x0 + sizeOf(n) && p[1] >= y0 && p[1] < y0 + sizeOf(n) &&
                (rig.view.terrainKind(id) & kInReach2D) != kInReach2D)
                ++notInReach;
        }
    }
    CHECK(both > 0 && notInReach == 0);  // case 4
    std::printf("  states, both drawn: %d column nodes partly covered, drawn; %d ground points drawn by both, %d of those "
                "with the 2D not marked in the reach\n",
                partly, both, notInReach);
}

// Case 18 (b5): a 3D node above the ground is drawn, and so is the ground
// under it. Today's terrain has nothing floating (invariant 7), so the
// nearest real case: among steep mountains, drawn cube nodes over chunk
// columns whose ground lies below them (a cliff's chunks, beside the
// ground's), the ground there drawn by some node. Hiding the 3D where it
// rises above the 2D, or counting any 3D over a column as covering it,
// would fail it.
void testStatesAboveGround() {
    Rig rig(kMountainsSeed, stateRules());
    const WorldPos vp = kMountainsCamera;
    rig.settle(vp);
    rig.fill3D(vp);
    int above = 0, undrawnBelow = 0;
    std::set<std::pair<std::int64_t, std::int64_t>> seen;
    for (TerrainNodeId id : rig.drawnNodes) {
        const TerrainNode& n = rig.view.terrain().node(id);
        if (n.box.kind != NodeKind::Cube) continue;
        const std::int64_t s = std::int64_t{1} << n.box.log2Size;
        for (std::int64_t y = n.box.min.y; y < n.box.min.y + s; y += 64)
            for (std::int64_t x = n.box.min.x; x < n.box.min.x + s; x += 64) {
                const double cx = static_cast<double>(x) + 32.0, cy = static_cast<double>(y) + 32.0;
                const double ground = std::max(rig.view.standingHeight(cx, cy), cartographer::terra::kSeaLevel);
                if (ground >= static_cast<double>(n.box.min.z) || !seen.insert({x, y}).second) continue;
                ++above;
                const auto [twoD, threeD] = rig.drawers(cx, cy, ground - 0.5);
                undrawnBelow += twoD + threeD == 0 ? 1 : 0;
            }
    }
    CHECK(above > 0 && undrawnBelow == 0);  // case 18
    std::printf("  states, above the ground: %d chunk columns with a drawn 3D node above their ground, %d of those grounds drawn by nobody\n",
                above, undrawnBelow);
}

// Case 5: from below the 2D's lowest top, no 2D is drawn.
void caseStatesBelow2D(Rig& rig, const WorldPos& ground) {
    const WorldPos deep{ground.x, ground.y, SurveyorDraw::lowest2DTop() - 10.0};
    rig.settle(deep);
    int twoD = 0;
    for (TerrainNodeId id : rig.drawnNodes) twoD += rig.view.terrain().node(id).box.kind == NodeKind::Column ? 1 : 0;
    CHECK(twoD == 0);
}

// Cases 6 and 7: an upgrade and a downgrade in the 3D leave no gap. A drawn
// 2-unit draw node (128) beyond the 1-unit cells' range; the viewpoint moved to it,
// so it splits into chunks, and the frame after the plan (nothing new
// installed yet) still draws its ground; then moved back past the margin,
// so the chunks retire for it again.
void caseStatesUpgradeDowngrade(Rig& rig, const WorldPos& vp) {
    rig.settle(vp);
    const auto coarse = drawnCubeNode(rig, vp, cartographer::kChunkLog2 + 1, 200.0);
    CHECK(coarse.has_value());
    if (!coarse) return;
    const NodeBox box = rig.view.terrain().node(*coarse).box;
    const double cx = static_cast<double>(box.min.x) + 64.0, cy = static_cast<double>(box.min.y) + 64.0;
    const WorldPos near{cx, cy, rig.view.standingHeight(cx, cy) + 5.0};
    const auto points = rig.surface({cx, cy, 0.0}, 56.0, 8.0);
    CHECK(rig.undrawn(points) == 0);
    rig.update(near);  // plans: it splits
    rig.flags();
    const int upgradeGap = rig.undrawn(points);
    CHECK(upgradeGap == 0);  // case 6 (b4: held until its children cover it)
    rig.settle(near);
    // Every chunk under it made (the signals' work), then drawn.
    for (const auto& p : points)
        (void)rig.surveyor.want(static_cast<std::int64_t>(std::floor(p[0])), static_cast<std::int64_t>(std::floor(p[1])),
                                 static_cast<std::int64_t>(std::floor(p[2])), Why::Sample3D, rig.now);
    rig.settle(near);
    CHECK(rig.undrawn(points) == 0);
    rig.update(vp);  // back: past 96 × 9/8 from its chunks, they retire for it
    rig.flags();
    rig.update(vp);  // the next update releases them
    rig.flags();
    const int downgradeGap = rig.undrawn(points);
    CHECK(downgradeGap == 0);  // case 7 (b4: the chunks held until the coarse node is drawn)
    std::printf("  states, upgrade and downgrade: of %zu ground points, %d drawn by nobody on the upgrade, %d on the downgrade\n",
                points.size(), upgradeGap, downgradeGap);
}

// v0.2.32 a: the Surveyor's turn as a batch is the frame's old sequence of
// pieces. Two views of one seed, frame by frame: one driven by the pieces
// (the update, the draw pass asking what is installed, the sweep's signal
// queued after it), the other by turn() with the same as mail (the installs
// reported since the last, the last frame's signal); the renderer modelled
// for each (a frame's uploads installed at its end). Every frame's uploads
// and draw delta are the same, and so are the trees at the end, through a
// settle, a move and a settle again.
void testTurnAsPieces() {
    struct Side {
        static SurveyorRules rules() {
            SurveyorRules r;
            r.rungRadius = 96.0;  // a small sphere: the test's cost
            return r;
        }
        Surveyor s{"turn test", rules()};
        SurveyorDraw& view = s.enableDrawing(registry(), 1);
        std::map<std::uint32_t, std::uint64_t> installed;
        std::vector<std::pair<std::uint32_t, std::uint64_t>> reported;  // since the last mail
        void install(const std::vector<SurveyorDraw::Upload>& ups) {
            for (const SurveyorDraw::Upload& u : ups) {
                std::uint64_t& v = installed[u.item];
                if (u.version > v) v = u.version, reported.emplace_back(u.item, u.version);
            }
        }
    };
    Side pieces, batch;
    pieces.s.setFixedRequestMs(1.0);  // the budget counts requests, so both build the same each frame
    batch.s.setFixedRequestMs(1.0);
    const WorldPos start = groundViewpoint("turn test");
    const WorldPos moved{start.x + 300.0, start.y + 120.0, start.z + 20.0};
    std::optional<std::pair<WorldPos, double>> sweep;  // the batch's next mail's signal
    int frames = 0, differ = 0;
    auto same = [](const std::vector<SurveyorDraw::Upload>& a, const std::vector<SurveyorDraw::Upload>& b) {
        if (a.size() != b.size()) return false;
        for (std::size_t i = 0; i < a.size(); ++i)
            if (a[i].item != b[i].item || a[i].version != b[i].version || a[i].mesh.quads != b[i].mesh.quads) return false;
        return true;
    };
    for (const WorldPos& vp : {start, moved}) {
        for (int i = 0; i < 600; ++i, ++frames) {
            const double now = frames / 60.0;
            // The pieces, in the frame's old order.
            const std::vector<SurveyorDraw::Upload> ups = pieces.view.update(vp, 4.0, std::numeric_limits<double>::infinity(), now);
            const SurveyorDraw::DrawDelta delta = pieces.view.drawPass([&](std::uint32_t item) {
                const auto it = pieces.installed.find(item);
                return it == pieces.installed.end() ? std::uint64_t{0} : it->second;
            });
            pieces.view.sweepFrom(vp, now);
            pieces.install(ups);
            // The batch.
            SurveyorDraw::Mail mail;
            mail.viewpoint = vp;
            mail.budgetMs = 4.0;
            mail.now = now;
            mail.installs = std::exchange(batch.reported, {});
            mail.sweep = std::exchange(sweep, std::pair{vp, now});
            SurveyorDraw::Output out = batch.view.turn(std::move(mail));
            batch.install(out.uploads);
            if (!same(ups, out.uploads) || delta.drawn != out.delta.drawn || delta.chunkFlags != out.delta.chunkFlags ||
                delta.kinds != out.delta.kinds)
                ++differ;
            if (i > 60 && pieces.view.settled() && out.report.settled) break;
        }
    }
    const bool trees = pieces.view.treesDigest() == batch.view.treesDigest();
    CHECK(differ == 0 && trees && pieces.view.settled());
    std::printf("  the turn as a batch: %d frames through a settle, a move and a settle, %d differing from the pieces; the trees %s\n",
                frames, differ, trees ? "equal" : "DIFFERENT");
}

// Invariant 15 through a merge (v0.2.31: scenarios/terrain/walk.json broke
// it on the wall clock, from frame 606): the walk's seed, its camera at
// frame 120 over a 2^8 node, split, whose octant 2 draws nothing at its own
// cells though its child there (2^7, finer cells over a sliver of ground)
// has quads; the child seen, then the camera where it is at frame 600, so
// the child's data is released under the drawn node. What was seen of the
// child folds into the node's octant, but not where the node draws nothing;
// flags() validates after every step.
void testSeenFoldOverEmpty() {
    Rig rig("01M9N6XMC0MY4VZ3EWDP56B229", SurveyorRules{});
    const WorldPos over{-508492483.8, -97106744.0, 533.8}, away{-508492711.7, -97106367.6, 503.6};
    rig.settle(over);
    const Terrain& t = rig.view.terrain();
    TerrainNodeId node = kNoTerrainNode;
    for (TerrainNodeId id = 0; id < t.nodeSlots(); ++id) {
        const NodeBox& b = t.node(id).box;
        if (t.node(id).live && b.kind == NodeKind::Cube && b.log2Size == 8 && b.min.x == -508492800 && b.min.y == -97106944 && b.min.z == 512)
            node = id;
    }
    // Its child at octant 2 wanted (the walk's samples asked for it), made and drawn.
    if (node != kNoTerrainNode && !t.node(node).isLeaf()) {
        const NodeBox& cb = t.node(t.node(node).children()[2]).box;
        const double h = static_cast<double>(std::int64_t{1} << cb.log2Size) / 2.0;
        // Its ground is a sliver over the child's floor (the walk's: 491 to
        // 513 under a floor at 512), so wanted just above the floor.
        for (double x = 4.0; x < 2.0 * h; x += 8.0)
            for (double y = 4.0; y < 2.0 * h; y += 8.0)
                (void)rig.surveyor.want(cb.min.x + static_cast<std::int64_t>(x), cb.min.y + static_cast<std::int64_t>(y), cb.min.z + 1,
                                        Why::Sample3D, rig.now);
        rig.settle(over);
    }
    bool split = false, seen = false;
    if (node != kNoTerrainNode && !t.node(node).isLeaf()) {
        split = true;
        const TerrainNodeId child = t.node(node).children()[2];
        if (const auto sc = rig.view.subCubes(child)) {
            for (const auto& sub : sc) seen = seen || sub.quads > 0;
            rig.see(child, 0xff);  // all of it with quads
        }
    }
    const int before = check::failures();
    // Away, past the wants' expiry (TerrainBuilder::kRequestExpiry), so
    // nothing holds the child.
    for (int i = 0; i < 300; ++i) {
        rig.update(away);
        rig.install();
        rig.flags();
    }
    rig.settle(away);
    const bool valid = check::failures() == before;
    // The child's data gone (discarded, or merged away), the node drawn.
    bool emptyThere = false, merged = false;
    if (node != kNoTerrainNode && t.node(node).live && t.node(node).drawn()) {
        const TerrainNode& n = t.node(node);
        merged = n.isLeaf() || !t.node(n.children()[2]).classified();
        if (const auto sc = rig.view.subCubes(node)) emptyThere = (*sc)[2].quads == 0;
    }
    CHECK(split && seen && merged && emptyThere && valid);
    std::printf("  a seen child over an octant drawing nothing: the 2^8 node %s, its child at octant 2 %s, then %s, the node's octant 2 %s: %s\n",
                split ? "split" : "NOT SPLIT", seen ? "seen" : "NOT SEEN", merged ? "gone" : "NOT GONE", emptyThere ? "empty" : "NOT EMPTY",
                valid ? "valid" : "BROKEN");
}

// An upgrade's setting for cases 6 (restated in b6) and 20: a drawn 2-unit
// draw node (128) beyond the 1-unit cells' range, the viewpoint moved over it, so
// it splits into chunks; then built with no signal asking, so only what the
// swap wants is made (the eager chunks and the seen children).
namespace {
struct Upgrade {
    NodeBox box;
    TerrainNodeId parent = kNoTerrainNode;
    std::vector<TerrainNodeId> children, seen, unseen, eager;  // unseen: with quads in the parent's octant
    WorldPos near;
    int made = 0;  // children classified once settled
};
// The upgrade cases' rules (the states tests' own, at the default rungs).
SurveyorRules upgradeRules() {
    SurveyorRules r = stateRules();
    return r;
}
// Just above a node's top: within its children's split radius, clear of
// the eager chunks (they lie wholly above it), so its split is refinement.
WorldPos overTop(const NodeBox& b) {
    const double s = static_cast<double>(std::int64_t{1} << b.log2Size);
    return {static_cast<double>(b.min.x) + s / 2.0, static_cast<double>(b.min.y) + s / 2.0, static_cast<double>(b.min.z) + s + 80.0};
}
// (Octree step 5) Before the move, seen samples on the parent's octants
// with quads but the last such (so one child with quads is left unseen, for
// a probe).
std::optional<Upgrade> upgradeBySwapAlone(Rig& rig, const WorldPos& vp, WorldPos (*from)(const NodeBox&) = overTop) {
    rig.settle(vp);
    const auto coarse = drawnCubeNode(rig, vp, cartographer::kChunkLog2 + 1, 260.0);
    if (!coarse) return std::nullopt;
    Upgrade u;
    u.parent = *coarse;
    u.box = rig.view.terrain().node(*coarse).box;
    u.near = from(u.box);
    const auto sc = rig.view.subCubes(u.parent);
    if (!sc) return std::nullopt;
    std::uint8_t withQuads = 0;
    for (int o = 0; o < 8; ++o) withQuads = static_cast<std::uint8_t>(withQuads | ((*sc)[static_cast<std::size_t>(o)].quads > 0 ? 1u << o : 0u));
    int last = 7;
    while (last >= 0 && (withQuads >> last & 1u) == 0) --last;
    if (last < 0) return std::nullopt;
    const auto seenMask = static_cast<std::uint8_t>(withQuads & ~(1u << last));
    rig.see(u.parent, seenMask);
    // Plans (it splits) and builds nothing yet, so its seen children are
    // judged as the build will judge them.
    rig.receive(rig.view.update(u.near, 0.0));
    rig.now += 1.0 / 60.0;
    const TerrainNode& n = rig.view.terrain().node(u.parent);
    if (n.isLeaf()) return std::nullopt;
    const std::vector<TerrainNodeId>& kids = n.children();
    for (std::size_t k = 0; k < kids.size(); ++k) {
        const TerrainNodeId c = kids[k];
        u.children.push_back(c);
        if (rig.view.terrain().node(c).eager()) u.eager.push_back(c);
        else if (rig.view.terrain().seenChild(c)) u.seen.push_back(c);
        else if ((withQuads >> k & 1u) != 0) u.unseen.push_back(c);
    }
    rig.settle(u.near);
    for (TerrainNodeId c : u.children) u.made += rig.view.terrain().node(c).classified() ? 1 : 0;
    return u;
}

// Ground points over a node's footprint lying inside it.
std::vector<std::array<double, 3>> groundIn(Rig& rig, const NodeBox& b) {
    std::vector<std::array<double, 3>> out;
    const double s = static_cast<double>(std::int64_t{1} << b.log2Size);
    for (double y = static_cast<double>(b.min.y) + 2.0; y < static_cast<double>(b.min.y) + s; y += 4.0)
        for (double x = static_cast<double>(b.min.x) + 2.0; x < static_cast<double>(b.min.x) + s; x += 4.0) {
            const double z = rig.view.standingHeight(x, y) - 0.5;
            if (z >= static_cast<double>(b.min.z) && z < static_cast<double>(b.min.z) + s) out.push_back({x, y, z});
        }
    return out;
}

}  // namespace

// The memory table's probes and VRAM against the view's counts (v0.2.26:
// shared by the memory table's case and an upgrade's, where a held
// sub-cube carries a probe): the rows' probes equal the view's, and the
// VRAM (one byte an item here) is every live node's items and every probe.
bool memoryProbesAgree(Rig& rig) {
    const SurveyorDraw::Memory m = rig.view.memory([](std::uint32_t) { return std::uint64_t{1}; });
    const SurveyorDraw::SubCubeStats st = rig.view.subCubeStats();
    std::uint64_t items = 0, vram = 0;
    int probes = 0;
    for (TerrainNodeId id = 0; id < static_cast<TerrainNodeId>(rig.view.terrain().nodeSlots()); ++id)
        if (rig.view.terrain().node(id).live) items += rig.view.itemsOf(id).size();
    for (const SurveyorDraw::MemoryRow& r : m.rows) vram += r.vram, probes += r.probes;
    return probes == st.probes && vram == items + static_cast<std::uint64_t>(st.probes);
}

// Case 6, restated (v0.2.16 b6; octree step 5): an upgrade makes only what
// its swap waits for, the eager chunks and the seen children, each alone;
// once they are drawn the held node isn't, no ground point in them is drawn
// by nobody, and each unseen child with quads in its parent's octant has a
// probe.
void caseStatesUpgradeCandidates(Rig& rig, const WorldPos& vp) {
    const auto u = upgradeBySwapAlone(rig, vp);
    CHECK(u.has_value());
    if (!u) return;
    CHECK(!rig.drawn(u->parent));  // the swap is done
    CHECK(rig.view.holds(u->parent));  // its meshes held, for retreating
    int probed = 0;
    for (TerrainNodeId c : u->unseen) probed += rig.view.probeOf(c) || rig.view.terrain().node(c).classified() ? 1 : 0;
    CHECK(probed == static_cast<int>(u->unseen.size()) && !u->unseen.empty());
    // A probe is no terrain chunk and no 2D (its item may be one another node
    // just retired): flags and kind 0, as the renderer has them.
    rig.syncFlags();
    int stale = 0;
    for (TerrainNodeId c : u->unseen)
        if (const auto probe = rig.view.probeOf(c)) stale += rig.chunkFlag[*probe] != 0 || rig.terrainKind[*probe] != 0 ? 1 : 0;
    CHECK(stale == 0);
    int points = 0, undrawn = 0;
    for (const std::vector<TerrainNodeId>* set : {&u->seen, &u->eager})
        for (TerrainNodeId c : *set)
            for (const auto& p : groundIn(rig, rig.view.terrain().node(c).box)) {
                ++points;
                undrawn += rig.drawers(p[0], p[1], p[2]).second == 0 ? 1 : 0;  // by the 3D
            }
    CHECK(undrawn == 0);
    CHECK(u->made < static_cast<int>(u->children.size()));
    // The memory table, with a held sub-cube's probe standing (the only
    // state that reaches its count of held probes).
    int heldProbes = 0;
    for (TerrainNodeId c : u->unseen) heldProbes += rig.view.holds(u->parent) && rig.view.probeOf(c) ? 1 : 0;
    CHECK(heldProbes > 0 && memoryProbesAgree(rig));
    std::printf("  states, upgrade by seen children: %zu children, %zu eager, %zu seen, %zu unseen with quads (%d probed), %d made; of %d "
                "ground points in the seen and eager, %d not drawn by the 3D\n",
                u->children.size(), u->eager.size(), u->seen.size(), u->unseen.size(), probed, u->made, points, undrawn);
}

// v0.2.22 acceptance 2 (withdrawal, b): an upgrade's swap under way (its
// children's chains registered, some made, a little a frame), then the
// viewpoint goes back so the plan no longer wants them: the chains still out
// are withdrawn, and no ground point in the node is drawn by nobody at any
// step (the held parent draws what its children don't), the system valid
// throughout (Rig::flags).
void caseStatesWithdrawnUnderHeld(Rig& rig, const WorldPos& vp) {
    rig.settle(vp);
    const auto coarse = drawnCubeNode(rig, vp, cartographer::kChunkLog2 + 1, 260.0);
    CHECK(coarse.has_value());
    if (!coarse) return;
    const NodeBox box = rig.view.terrain().node(*coarse).box;
    const WorldPos near = overTop(box);
    const auto points = groundIn(rig, box);
    std::uint8_t withQuads = 0;
    const auto sc = rig.view.subCubes(*coarse);
    for (int o = 0; o < 8; ++o) withQuads = static_cast<std::uint8_t>(withQuads | ((*sc)[static_cast<std::size_t>(o)].quads > 0 ? 1u << o : 0u));
    rig.see(*coarse, withQuads);
    int withdrawn = 0, abandoned = 0, worst = 0, steps = 0;
    auto step = [&](const WorldPos& at) {
        rig.receive(rig.view.update(at, 4.0, 1.0));
        withdrawn += rig.view.stats().build.withdrawn;
        abandoned += rig.view.stats().build.abandoned;
        rig.now += 1.0 / 60.0;
        rig.install();
        rig.flags();
        worst = std::max(worst, rig.undrawn(points));
        ++steps;
    };
    for (int i = 0; i < 3; ++i) step(near);
    const bool underWay = !rig.view.terrain().node(*coarse).isLeaf() && rig.surveyor.requestsOutstanding() > 0;
    for (int i = 0; i < 2000; ++i) {
        step(vp);
        if (rig.view.settled() && rig.pending.empty()) break;
    }
    CHECK(underWay && withdrawn > 0 && !points.empty() && worst == 0 && rig.surveyor.requestsOutstanding() == 0);
    std::printf("  states, withdrawn under a held parent: %d goal actors withdrawn (%d more abandoned with them) over %d steps; at most %d of %zu "
                "ground points drawn by nobody\n",
                withdrawn, abandoned, steps, worst, points.size());
}

// v0.2.22 acceptance 2 (b, c): a cube node's children completed while the
// plan merges the node and splits it again (the same octant nodes, a new
// split; with workers a result can land so): the result is dropped at
// install, not installed into the nodes reused, and the system is valid at
// the steps after.
void caseStatesMergedSetDropped(Rig& rig, const WorldPos& vp) {
    rig.settle(vp);
    const auto coarse = drawnCubeNode(rig, vp, cartographer::kChunkLog2 + 1, 260.0);
    CHECK(coarse.has_value());
    if (!coarse) return;
    Surveyor& s = rig.surveyor;
    const Terrain& t = s.trees();
    const NodeBox box = t.node(*coarse).box;
    SurveyorTestAccess::plan(s, overTop(box));
    CHECK(!t.node(*coarse).isLeaf());
    if (t.node(*coarse).isLeaf()) return;
    const std::vector<TerrainNodeId> kids(t.node(*coarse).children().begin(), t.node(*coarse).children().end());
    const NodeBox kb = t.node(kids[0]).box;
    const std::int64_t h = (std::int64_t{1} << kb.log2Size) / 2;
    (void)s.want(kb.min.x + h, kb.min.y + h, kb.min.z + h, Why::Sample3D, rig.now);
    BuildStats st;
    (void)SurveyorTestAccess::registerWanted(s, st);
    const SlabHandle set = t.node(kids[0]).inFlight;  // on the child (v0.2.22 b)
    CHECK(set.valid());
    if (!set.valid()) return;
    // Run until it has completed (and whatever ranks before it), nothing installed.
    while (SurveyorTestAccess::stateOf(s, set) != GoalState::Completed && SurveyorTestAccess::runOne(s, st)) {
    }
    const bool completed = SurveyorTestAccess::stateOf(s, set) == GoalState::Completed;
    const std::uint32_t generation = t.node(kids[0]).generation;
    SurveyorTestAccess::plan(s, vp);  // merged: nothing under it made
    const bool merged = t.node(*coarse).isLeaf();
    SurveyorTestAccess::plan(s, overTop(box));  // split again: the same octant nodes, a new split
    const std::vector<TerrainNodeId> again(t.node(*coarse).children().begin(), t.node(*coarse).children().end());
    BuildStats installed;
    SurveyorTestAccess::installCompleted(s, installed);
    int made = 0;
    for (TerrainNodeId c : again) made += t.node(c).classified() ? 1 : 0;
    // Then the step as usual: the system valid (Rig::flags, at every step).
    for (int i = 0; i < 4; ++i) {
        rig.update(overTop(box));
        rig.install();
        rig.flags();
    }
    CHECK(completed && merged && again == kids && t.node(kids[0]).generation != generation && installed.dropped >= 1 && made == 0);
    std::printf("  states, a merged set's result: completed %s, merged and split again (the same %zu nodes, a child's generation %u to %u), "
                "%d result(s) dropped at install, %d of the children made\n",
                completed ? "yes" : "no", again.size(), generation, t.node(kids[0]).generation, installed.dropped, made);
}

// v0.2.22 c: a goal actor withdrawn after it completed (the plan stopped
// wanting what it makes while it ran, as with workers): its result is
// dropped at install, nothing made from it, and the system valid after.
void caseStatesWithdrawnResultDropped(Rig& rig, const WorldPos& vp) {
    rig.settle(vp);
    const auto coarse = drawnCubeNode(rig, vp, cartographer::kChunkLog2 + 1, 260.0);
    CHECK(coarse.has_value());
    if (!coarse) return;
    Surveyor& s = rig.surveyor;
    const Terrain& t = s.trees();
    const NodeBox box = t.node(*coarse).box;
    SurveyorTestAccess::plan(s, overTop(box));
    CHECK(!t.node(*coarse).isLeaf());
    if (t.node(*coarse).isLeaf()) return;
    const std::vector<TerrainNodeId> kids(t.node(*coarse).children().begin(), t.node(*coarse).children().end());
    const NodeBox kb = t.node(kids[0]).box;
    const std::int64_t h = (std::int64_t{1} << kb.log2Size) / 2;
    (void)s.want(kb.min.x + h, kb.min.y + h, kb.min.z + h, Why::Sample3D, rig.now);
    BuildStats st;
    (void)SurveyorTestAccess::registerWanted(s, st);
    const SlabHandle g = t.node(kids[0]).inFlight;
    CHECK(g.valid());
    if (!g.valid()) return;
    while (SurveyorTestAccess::stateOf(s, g) != GoalState::Completed && SurveyorTestAccess::runOne(s, st)) {
    }
    const bool completed = SurveyorTestAccess::stateOf(s, g) == GoalState::Completed;
    SurveyorTestAccess::withdraw(s, g, st);
    BuildStats installed;
    SurveyorTestAccess::installCompleted(s, installed);
    const bool kept = !t.node(kids[0]).classified() && !t.node(kids[0]).inFlight.valid();
    for (int i = 0; i < 4; ++i) {  // then the step as usual: valid (Rig::flags)
        rig.update(overTop(box));
        rig.install();
        rig.flags();
    }
    CHECK(completed && installed.dropped >= 1 && kept);
    std::printf("  states, a result withdrawn after it completed: %d dropped at install, the child left unmade and unmarked %s\n",
                installed.dropped, kept ? "yes" : "no");
}

// v0.2.22 acceptance 3: withdrawing every goal actor in flight, mid-build
// (an upgrade's chains and the signals' out), leaves the trees' state as it
// was and nothing marked; the build then makes what is still wanted, with
// nothing made twice, and the system valid at each step (Rig::flags).
void caseStatesWithdrawAll(Rig& rig, const WorldPos& vp) {
    rig.settle(vp);
    SurveyorTestAccess::forgetMade(rig.surveyor);  // made twice in this case's run
    const auto coarse = drawnCubeNode(rig, vp, cartographer::kChunkLog2 + 1, 260.0);
    CHECK(coarse.has_value());
    if (!coarse) return;
    const NodeBox box = rig.view.terrain().node(*coarse).box;
    const WorldPos near = overTop(box);
    rig.see(*coarse, 0xff);
    auto step = [&](const WorldPos& at) {
        rig.receive(rig.view.update(at, 4.0, 1.0));
        rig.now += 1.0 / 60.0;
        rig.install();
        rig.flags();
    };
    for (int i = 0; i < 3; ++i) step(near);
    const std::size_t out = rig.surveyor.requestsOutstanding();
    const std::uint64_t before = rig.view.treesDigest();
    BuildStats st;
    SurveyorTestAccess::withdrawAll(rig.surveyor, st);
    const std::uint64_t after = rig.view.treesDigest();
    int marked = 0;
    const Terrain& t = rig.surveyor.trees();
    for (std::uint32_t i = 0; i < t.nodeSlots(); ++i) marked += t.node(i).live && t.node(i).inFlight.valid() ? 1 : 0;
    const int remadeBefore = rig.surveyor.remade();
    for (int i = 0; i < 2000; ++i) {
        step(near);
        if (rig.view.settled() && rig.pending.empty()) break;
    }
    CHECK(out > 0 && before == after && marked == 0 && rig.surveyor.requestsOutstanding() == 0 && rig.surveyor.remade() == remadeBefore);
    std::printf("  states, every goal actor withdrawn: %zu out, %d withdrawn (%d abandoned with them); the trees' state %s, %d nodes marked after; "
                "settled again with %d remade\n",
                out, st.withdrawn, st.abandoned, before == after ? "unchanged" : "CHANGED", marked, rig.surveyor.remade() - remadeBefore);
}

// v0.2.23 c: the terrain built through the Dispenser's lockstep worker (its
// turns on another thread, the baton handed over for each) is the terrain
// the inline executor builds: the same trees' digest once settled, and the
// worker ran every request.
void testLockstepBuild() {
    auto settle = [](bool throughWorker) {
        Surveyor s("lockstep test");
        SurveyorDraw& view = s.enableDrawing(registry(), 1);
        if (throughWorker) s.useDispenser();
        const WorldPos vp = groundViewpoint("lockstep test");
        int requests = 0;
        for (int i = 0; i < 200 && !view.settled(); ++i) {
            (void)view.update(vp);
            requests += view.stats().build.requests;
        }
        return std::tuple{s.trees().treesDigest(), view.settled(), requests};
    };
    const auto [inline_, inlineSettled, inlineRequests] = settle(false);
    const dispenser::Run run(/*lockstep=*/true);
    const auto [stepped, steppedSettled, steppedRequests] = settle(true);
    const std::uint64_t batches = dispenser::batchesRun();
    CHECK(inlineSettled && steppedSettled && inline_ == stepped && inlineRequests == steppedRequests &&
          batches == static_cast<std::uint64_t>(steppedRequests));
    std::printf("  lockstep: %d requests through the worker, %llu batches; the trees' digest %s the inline executor's\n", steppedRequests,
                static_cast<unsigned long long>(batches), inline_ == stepped ? "equal to" : "DIFFERENT from");
}

// The swap per octant (octree, unified nodes stage 3): an upgrade whose
// children are made one at a time, a little building a frame. While some
// children cover their octants and others don't, the held node shows its mesh
// only for the octants not yet covered (some of its items on, some off), and
// no ground point in it is drawn by nobody at any step.
void caseStatesSwapPerOctant(Rig& rig, const WorldPos& vp) {
    rig.settle(vp);
    const auto coarse = drawnCubeNode(rig, vp, cartographer::kChunkLog2 + 1, 260.0);
    CHECK(coarse.has_value());
    if (!coarse) return;
    const NodeBox box = rig.view.terrain().node(*coarse).box;
    const WorldPos near = overTop(box);
    const auto points = groundIn(rig, box);
    std::uint8_t withQuads = 0;
    const auto sc = rig.view.subCubes(*coarse);
    for (int o = 0; o < 8; ++o) withQuads = static_cast<std::uint8_t>(withQuads | ((*sc)[static_cast<std::size_t>(o)].quads > 0 ? 1u << o : 0u));
    rig.see(*coarse, withQuads);  // every octant with quads seen: the swap waits for all their children
    int partial = 0, worst = 0, steps = 0;
    const auto installed = [&](std::uint32_t item) {
        const auto it = rig.installed.find(item);
        return it == rig.installed.end() ? std::uint64_t{0} : it->second;
    };
    for (int i = 0; i < 2000; ++i) {
        rig.receive(rig.view.update(near, 4.0, 1.0));
        rig.now += 1.0 / 60.0;
        rig.install();
        rig.flags();
        const std::vector<std::uint32_t> items = rig.view.itemsOf(*coarse);
        if (items.empty()) break;  // the swap is done: its meshes dropped
        std::map<std::uint32_t, bool> on;
        for (const auto& [item, flag] : rig.view.drawFlagsFull(installed)) on[item] = flag;
        int shown = 0;
        for (std::uint32_t item : items) shown += on[item] ? 1 : 0;
        partial += shown > 0 && shown < static_cast<int>(items.size()) ? 1 : 0;
        worst = std::max(worst, rig.undrawn(points));
        ++steps;
    }
    CHECK(partial > 0 && worst == 0);
    std::printf("  states, swap per octant: %d of %d steps had the held node's mesh shown for some octants only; at most %d of %zu ground points drawn by nobody\n",
                partial, steps, worst, points.size());
}

// Case 20 (b6; octree step 5): a child the upgrade left unmade has a probe;
// a seen sample on the probe requests the child (Why::Probe), which is made
// and drawn, and the probe retired.
void caseStatesLeftToFeedback(Rig& rig, const WorldPos& vp) {
    const auto u = upgradeBySwapAlone(rig, vp);
    CHECK(u.has_value());
    if (!u) return;
    std::optional<TerrainNodeId> left;
    for (TerrainNodeId c : u->unseen)
        if (!rig.view.terrain().node(c).classified() && rig.view.probeOf(c) && !left) left = c;
    CHECK(left.has_value());
    if (!left) return;
    const std::uint32_t probe = *rig.view.probeOf(*left);
    const int probesBefore = rig.surveyor.madeBy()[static_cast<std::size_t>(Why::Probe)];
    rig.view.noteSamples({seen::Sample{0, 0, probe + 1}}, rig.now);
    rig.settle(u->near);
    const bool made = rig.view.terrain().node(*left).classified();
    const bool retired = !rig.view.probeOf(*left).has_value();
    const int byProbe = rig.surveyor.madeBy()[static_cast<std::size_t>(Why::Probe)] - probesBefore;
    CHECK(made && retired && byProbe == 1);
    std::printf("  states, a probe seen: its child made %s (by a probe: %d), the probe %s\n", made ? "yes" : "no", byProbe,
                retired ? "retired" : "standing");
}

// Eviction (the transition audit, v0.2.16 j): an upgrade done, its parent's
// meshes held off the GPU with probes for its unmade children, then the
// viewpoint moved far enough for every root there to go. The held meshes,
// the probes and the items go with the nodes: the view holds nothing for a
// node not live (SurveyorDraw::validate, each frame), and every item it gave
// up was handed an empty mesh (the rig's renderer model).
void caseStatesEvictHeld(Rig& rig, const WorldPos& vp) {
    const auto u = upgradeBySwapAlone(rig, vp);
    CHECK(u.has_value());
    if (!u) return;
    int probes = 0;
    for (TerrainNodeId c : u->unseen) probes += rig.view.probeOf(c) ? 1 : 0;
    const SurveyorDraw::SubCubeStats before = rig.view.subCubeStats();
    CHECK(rig.view.holds(u->parent) && probes > 0 && before.held > 0);
    const WorldPos far{u->near.x + 400000.0, u->near.y, u->near.z};
    rig.settle(far);
    // settle stops once nothing is left to make; what retired is released at
    // the start of the next updates (release runs each update in the game).
    for (int i = 0; i < 10; ++i) rig.update(far), rig.install(), rig.flags();
    const SurveyorDraw::SubCubeStats after = rig.view.subCubeStats();
    const TerrainNode& p = rig.view.terrain().node(u->parent);
    const bool gone = !p.live || !(p.box.min == u->box.min && p.box.log2Size == u->box.log2Size);
    CHECK(gone && after.held == 0 && rig.leaks == 0 && rig.violations == 0);
    std::printf("  states, eviction: a held node with %d probes and %d held nodes in all, moved 400,000 away: %d held after, %d leaked items\n",
                probes, before.held, after.held, rig.leaks);
}

// Seen survives a retreat: an upgrade done, one child
// pulled in by its probe and seen once made, then the viewpoint backed away
// (the parent reinstalled from its held meshes) and brought back with no
// sample in between. An octant counts as seen if any of it was: the children
// seen before the split and the one seen after it are wanted by the new swap
// and get no probe, so no visible terrain is replaced by one.
void caseStatesSeenAfterRetreat(Rig& rig, const WorldPos& vp) {
    const auto u = upgradeBySwapAlone(rig, vp);
    CHECK(u.has_value());
    if (!u) return;
    // An unseen child pulled in by its probe, then seen.
    std::optional<TerrainNodeId> late;
    for (TerrainNodeId c : u->unseen)
        if (!late && rig.view.probeOf(c)) late = c;
    CHECK(late.has_value());
    if (!late) return;
    rig.view.noteSamples({seen::Sample{0, 0, *rig.view.probeOf(*late) + 1}}, rig.now);
    rig.settle(u->near);
    CHECK(rig.view.terrain().node(*late).classified() && !rig.view.terrain().node(*late).seen);
    rig.see(*late, 0xFF);
    CHECK(rig.view.terrain().cubes().seenOctants(rig.view.terrain().cube(*late)) != 0);
    // Back away: merged back, the parent reinstalled.
    const int before = rig.reinstalled;
    rig.settle(vp);
    for (int i = 0; i < 10; ++i) rig.update(vp), rig.install(), rig.flags();  // the retired children released
    CHECK(rig.reinstalled > before && rig.view.terrain().node(u->parent).isLeaf());
    // Back again, no sample: the plan splits it, and the build runs.
    std::vector<TerrainNodeId> wanted(u->seen);
    wanted.push_back(*late);
    rig.receive(rig.view.update(u->near, 0.0));
    rig.now += 1.0 / 60.0;
    int seenNow = 0;
    for (TerrainNodeId c : wanted) seenNow += rig.view.terrain().seenChild(c) ? 1 : 0;
    rig.settle(u->near);
    int probed = 0;
    for (TerrainNodeId c : wanted) probed += rig.view.probeOf(c) ? 1 : 0;
    CHECK(seenNow == static_cast<int>(wanted.size()) && probed == 0);
    std::printf("  states, seen after a retreat: of %zu children seen (%zu before the split, 1 after it), %d still seen on the next split, %d probed\n",
                wanted.size(), u->seen.size(), seenNow, probed);
}

// The octant nodes (unified nodes; the transition audit, v0.2.16 j): an
// unsplit meshed node's 8 are made once, beside the tree (not planned nodes,
// detail None), in octant order; a seen report marks one. Split, they become
// its children, the same nodes, the seen flag kept; merged, they go back
// beside the tree, the same nodes again, and an adopted child's own octant
// nodes are freed with it.
void caseStatesOctantNodes(Rig& rig, const WorldPos& vp) {
    rig.settle(vp);
    const auto made = drawnCubeNode(rig, vp, cartographer::kChunkLog2 + 1, 260.0);
    CHECK(made.has_value());
    if (!made) return;
    Terrain& t = SurveyorTestAccess::trees(rig.surveyor);  // tree-level setup
    const TerrainNodeId id = *made;
    const NodeBox box = t.node(id).box;
    const std::size_t live = t.liveNodes();
    const std::array<TerrainNodeId, 8> octants = plainIds(t.cubes().octantsOf(t.cube(id)));
    const std::int64_t half = std::int64_t{1} << (box.log2Size - 1);
    // Made once: asked again, the same nodes, and nothing more made.
    bool shaped = plainIds(*t.cubes().octantsIfAny(t.cube(id))) == octants && plainIds(t.cubes().octantsOf(t.cube(id))) == octants && t.liveNodes() == live && t.node(id).isLeaf();
    for (int k = 0; k < 8; ++k) {
        const TerrainNode& o = t.node(octants[static_cast<std::size_t>(k)]);
        const glm::i64vec3 at{box.min.x + ((k & 1) != 0 ? half : 0), box.min.y + ((k & 2) != 0 ? half : 0), box.min.z + ((k & 4) != 0 ? half : 0)};
        shaped = shaped && o.live && t.cubes().isOctant(octants[static_cast<std::size_t>(k)]) && t.cubes().octantIndexOf(t.cube(octants[static_cast<std::size_t>(k)])) == k && o.parent == id && o.detail() == Detail::None && o.isLeaf() &&
                 o.box.log2Size == box.log2Size - 1 && o.box.min.x == at.x && o.box.min.y == at.y && o.box.min.z == at.z;
    }
    t.cubes().reportSeen(t.cube(octants[5]));
    const bool seen = t.cubes().seenOctants(t.cube(id)) == (1u << 5);
    // Split: the same nodes, in order, the seen flag kept.
    const ChildIds& set = t.addChildren(id);
    const ChildIds& kids = set;
    const bool adopted = kids.size() == 8 && std::equal(kids.begin(), kids.end(), octants.begin()) && t.liveNodes() == live + 8 &&
                         t.node(octants[5]).seen && !t.node(octants[4]).seen && t.cubes().seenOctants(t.cube(id)) == (1u << 5);
    // A child's own octant nodes, then merged: the children back beside the
    // tree, that child's octants freed.
    const std::array<TerrainNodeId, 8> grand = plainIds(t.cubes().octantsOf(t.cube(octants[0])));
    t.merge(id);
    bool back = t.node(id).isLeaf() && t.cubes().octantsIfAny(t.cube(id)) && plainIds(*t.cubes().octantsIfAny(t.cube(id))) == octants && t.liveNodes() == live &&
                t.cubes().seenOctants(t.cube(id)) == (1u << 5) && !t.cubes().octantsIfAny(t.cube(octants[0]));
    for (TerrainNodeId o : octants) back = back && t.node(o).live && t.cubes().isOctant(o) && t.node(o).detail() == Detail::None && t.node(o).isLeaf();
    int freed = 0;
    for (TerrainNodeId g : grand) freed += t.node(g).live ? 0 : 1;
    CHECK(shaped && seen && adopted && back && freed == 8);
    CHECK(t.validate().empty());
    std::printf("  states, octant nodes: made beside the tree %s, a seen report %s, adopted on a split %s, back beside it on a merge %s, "
                "%d of 8 of a child's own freed\n",
                shaped ? "yes" : "no", seen ? "marked" : "lost", adopted ? "yes" : "no", back ? "yes" : "no", freed);
}

// Case 21 (b6): refinement one rung at a time. A drawn 4-unit draw node
// (256) the viewpoint moves over splits one level by the plan, its children
// not split by distance until the next plan (toward the eager chunks they
// may be); the next plan goes on.
void caseStatesOneRung(Rig& rig, const WorldPos& vp) {
    rig.settle(vp);
    const auto coarse = drawnCubeNode(rig, vp, cartographer::kChunkLog2 + 2, 600.0);
    CHECK(coarse.has_value());
    if (!coarse) return;
    const WorldPos over = overTop(rig.view.terrain().node(*coarse).box);
    rig.update(over);
    const Terrain& t = rig.view.terrain();
    CHECK(!t.node(*coarse).isLeaf());
    int splitByDistance = 0;
    for (TerrainNodeId c : t.node(*coarse).children()) {
        const TerrainNode& n = t.node(c);
        bool eagerBelow = false;
        std::vector<TerrainNodeId> stack{c};
        while (!stack.empty()) {
            const TerrainNode& m = t.node(stack.back());
            stack.pop_back();
            eagerBelow = eagerBelow || m.eager();
            if (!m.isLeaf())
                for (TerrainNodeId k : m.children()) stack.push_back(k);
        }
        splitByDistance += !n.isLeaf() && !eagerBelow ? 1 : 0;
    }
    const bool left = rig.view.surveyor().refinementLeft();
    rig.update(over);  // the next plan (no time given: at once)
    int splitNext = 0;
    for (TerrainNodeId c : t.node(*coarse).children()) splitNext += t.node(c).isLeaf() ? 0 : 1;
    CHECK(splitByDistance == 0 && left);
    CHECK(splitNext > 0);
    std::printf("  states, one rung: %d children split by distance in the first plan, %d after the next\n", splitByDistance, splitNext);
}


// The replan score (attic/surveyor-overhaul.md stage 3e): movement and time add
// up while refinement is held back, so half the distance and half the wait
// together replan, where the either-or rule waited; settled, time adds nothing.
void caseReplanScore(Rig& rig, const WorldPos& vp) {
    rig.settle(vp);
    const auto coarse = drawnCubeNode(rig, vp, cartographer::kChunkLog2 + 2, 600.0);
    CHECK(coarse.has_value());
    if (!coarse) return;
    const WorldPos over = overTop(rig.view.terrain().node(*coarse).box);
    const double t0 = 100.0;
    rig.receive(rig.view.update(over, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(), t0));
    const Surveyor& s = rig.surveyor;
    CHECK(s.refinementLeft());
    const double half = Surveyor::kReplanDistance / 2, halfWait = Surveyor::kRefineWait / 2;
    const WorldPos moved{over.x + half, over.y, over.z};
    const double both = s.replanScore(moved, t0 + halfWait), distanceOnly = s.replanScore(moved, t0), timeOnly = s.replanScore(over, t0 + halfWait);
    CHECK(both >= 1.0 - 1e-9 && distanceOnly < 1.0 && timeOnly < 1.0);
    // Settled (nothing held back): the wait adds nothing, however long.
    rig.settle(over);
    CHECK(!s.refinementLeft());
    const double settledLong = s.replanScore(moved, t0 + 1000.0);
    CHECK(settledLong < 1.0);
    std::printf("  replan score: held back, half the distance and half the wait %.2f (each alone %.2f, %.2f); settled, half the distance after 1,000 s %.2f\n",
                both, distanceOnly, timeOnly, settledLong);
}

// Case 8: a node split and merged back to its draw size keeps its
// classification (only its Brick, to mesh, is generated again unless kept),
// and its children stay drawn until it is (case 7's holding).
void caseStatesMergeBack(Rig& rig, const WorldPos& vp) {
    rig.settle(vp);
    const auto coarse = drawnCubeNode(rig, vp, cartographer::kChunkLog2 + 1, 200.0);
    CHECK(coarse.has_value());
    if (!coarse) return;
    const NodeBox box = rig.view.terrain().node(*coarse).box;
    const double cx = static_cast<double>(box.min.x) + 64.0, cy = static_cast<double>(box.min.y) + 64.0;
    rig.settle({cx, cy, rig.view.standingHeight(cx, cy) + 5.0});
    rig.update(vp);
    rig.update(vp);
    // The same node, a draw node again: still classified, not waiting for a
    // request to say what it holds.
    std::optional<TerrainNodeId> again;
    for (TerrainNodeId r : rig.view.terrain().cubes().roots()) {
        std::vector<TerrainNodeId> stack{r};
        while (!stack.empty()) {
            const TerrainNodeId id = stack.back();
            stack.pop_back();
            const TerrainNode& n = rig.view.terrain().node(id);
            if (n.box == box) again = id;
            if (!n.isLeaf())
                for (TerrainNodeId c : n.children()) stack.push_back(c);
        }
    }
    CHECK(again.has_value());
    if (again) CHECK(rig.view.terrain().node(*again).classified());  // case 8 (b4)
}

// Cases 9 and 19 (once of 3D tiles given back to the 2D): 3D near the
// viewpoint released by moving away, the ground it drew is drawn at once,
// by the 2D, with no new request; and back again, drawn throughout.
void caseStatesTileBack(Rig& rig, const WorldPos& vp) {
    rig.settle(vp);
    rig.fill3D(vp);
    // Ground the 3D draws now, near the viewpoint.
    std::vector<std::array<double, 3>> drawnBy3D;
    for (const auto& p : groundWithin(rig.view, vp, 400.0))
        if (rig.drawers(p[0], p[1], p[2]).second > 0) drawnBy3D.push_back(p);
    CHECK(!drawnBy3D.empty());
    // Away, 1,800 along: the frame after the plan (nothing new installed),
    // then settled.
    const WorldPos far{vp.x + 1800.0, vp.y, rig.view.standingHeight(vp.x + 1800.0, vp.y) + 5.0};
    rig.requests = 0;
    rig.update(far);
    rig.flags();
    const int gapsAtOnce = rig.undrawn(drawnBy3D);
    rig.settle(far);
    const int gapsSettled = rig.undrawn(drawnBy3D);
    // Back: drawn throughout.
    rig.update(vp);
    rig.flags();
    const int gapsBack = rig.undrawn(drawnBy3D);
    CHECK(gapsAtOnce == 0 && gapsSettled == 0 && gapsBack == 0);  // cases 9 and 19
    std::printf("  states, 3D released: %zu ground points the 3D drew; drawn by nobody at once %d, settled away %d, back %d\n",
                drawnBy3D.size(), gapsAtOnce, gapsSettled, gapsBack);
}

// Case 10: retiring nodes, across the 2D and 3D: moved a root away, the
// frame after the plan (nothing new installed) still draws the old ground.
void caseStatesRetiring(Rig& rig, const WorldPos& vp) {
    rig.settle(vp);
    rig.fill3D(vp);
    const auto points = rig.surface(vp, 200.0, 16.0);
    rig.fillAt(points, vp);
    // By the 3D (the 2D draws the ground here too).
    auto undrawn3D = [&] {
        int n = 0;
        for (const auto& q : points) n += rig.drawers(q[0], q[1], q[2]).second == 0 ? 1 : 0;
        return n;
    };
    const int before = undrawn3D();
    rig.update({vp.x + 300.0, vp.y, vp.z});
    rig.flags();
    rig.update({vp.x + 300.0, vp.y, vp.z});
    rig.flags();
    const int after = rig.undrawn(points);
    CHECK(before == 0);
    CHECK(after == 0);  // case 10 (b4)
    std::printf("  states, retiring: of %zu ground points, %d drawn by nobody before moving, %d the frame after\n", points.size(),
                before, after);
}

// Case 11 (b7): the trees answer two questions about a point, what the plan
// wants there and what is drawn there now, and a sweep walk needs both. In a
// downgrade, while the finer nodes retire still drawn (held until the
// coarser one is): the plan's answer is the coarser node, what is drawn a
// retiring one. Outside every root: nothing planned and nothing drawn.
void caseStatesPointQuery(Rig& rig, const WorldPos& vp) {
    rig.settle(vp);
    const Terrain& t = rig.surveyor.trees();  // tree-level setup, until stage 4
    const auto ix = static_cast<std::int64_t>(vp.x), iy = static_cast<std::int64_t>(vp.y);
    const PlannedAt outside = t.cubes().plannedAt(ix + 100000, iy, 0);
    CHECK(outside.answer == PlannedAnswer::NotPlanned && t.cubes().drawnAt(ix + 100000, iy, 0) == kNoTerrainNode);
    // A 2-unit draw node beyond the 1-unit cells' range: the viewpoint moved over it
    // (it splits, its chunks made), then back (they retire, held).
    const auto coarse = drawnCubeNode(rig, vp, cartographer::kChunkLog2 + 1, 200.0);
    CHECK(coarse.has_value());
    if (!coarse) return;
    const NodeBox box = t.node(*coarse).box;
    const double cx = static_cast<double>(box.min.x) + 64.0, cy = static_cast<double>(box.min.y) + 64.0;
    const WorldPos near{cx, cy, rig.view.standingHeight(cx, cy) + 5.0};
    const auto points = rig.surface({cx, cy, 0.0}, 56.0, 8.0);
    rig.settle(near);
    for (const auto& p : points)
        (void)rig.surveyor.want(static_cast<std::int64_t>(std::floor(p[0])), static_cast<std::int64_t>(std::floor(p[1])),
                        static_cast<std::int64_t>(std::floor(p[2])), Why::Sample3D, rig.now);
    rig.settle(near);
    rig.update(vp);  // back: the chunks retire for it
    rig.flags();
    int asked = 0, plannedCoarse = 0, drawnRetiring = 0;
    for (const auto& p : points) {
        const auto px = static_cast<std::int64_t>(std::floor(p[0])), py = static_cast<std::int64_t>(std::floor(p[1])),
                   pz = static_cast<std::int64_t>(std::floor(p[2]));
        // Only the ground inside the coarse node (on a slope, some of the
        // ground near its centre lies in the node below or above).
        const std::int64_t bs = std::int64_t{1} << box.log2Size;
        if (px < box.min.x || px >= box.min.x + bs || py < box.min.y || py >= box.min.y + bs || pz < box.min.z || pz >= box.min.z + bs) continue;
        const TerrainNodeId drawn = t.cubes().drawnAt(px, py, pz);
        if (drawn == kNoTerrainNode || t.node(drawn).detail() != Detail::None) continue;
        ++asked;
        const PlannedAt planned = t.cubes().plannedAt(px, py, pz);
        plannedCoarse += planned.box == box && (planned.answer == PlannedAnswer::Pending || planned.answer == PlannedAnswer::Drawn) ? 1 : 0;
        drawnRetiring += t.node(drawn).box.log2Size < box.log2Size ? 1 : 0;
    }
    CHECK(asked > 0 && plannedCoarse == asked && drawnRetiring == asked);
    std::printf("  states, point query: %d ground points drawn by retiring chunks in a downgrade, the plan's answer the coarse node at %d, "
                "the drawn one finer at %d\n",
                asked, plannedCoarse, drawnRetiring);
}

// Case 15 and invariants 4 and 5 (intent): no node is both eager and not
// wanted (eager is a priority); a node with detail
// None has only None under it. Checked settled at a spot and after moves.
void caseStatesIntent(Rig& rig, const WorldPos& vp) {
    int bad = 0, checked = 0;
    auto audit = [&] {
        const Terrain& t = rig.view.terrain();
        for (TerrainNodeId r : t.cubes().roots()) {
            std::vector<std::pair<TerrainNodeId, bool>> stack{{r, false}};
            while (!stack.empty()) {
                const auto [id, noneAbove] = stack.back();
                stack.pop_back();
                const TerrainNode& n = t.node(id);
                ++checked;
                // Eager is a priority: it implies wanted,
                // nothing about its shape or detail.
                if (n.eager() && n.detail() == Detail::None) ++bad;
                if (noneAbove && n.detail() != Detail::None) ++bad;
                // Always fine (octree): a detail, kept apart from eager,
                // set today on the eager chunks alone.
                if (n.alwaysFine() != n.eager()) ++bad;
                if (!n.isLeaf())
                    for (TerrainNodeId c : n.children()) stack.push_back({c, noneAbove || n.detail() == Detail::None});
            }
        }
    };
    rig.settle(vp);
    audit();
    for (double dx : {150.0, 700.0, 2500.0, 0.0}) {
        rig.update({vp.x + dx, vp.y, vp.z});
        audit();
        rig.settle({vp.x + dx, vp.y, vp.z});
        audit();
    }
    CHECK(checked > 0 && bad == 0);
}

// Case 23 (octree steps 3 and 4): a seen sample marks the sub-cube whose
// item it landed on, and the tree hears of the node's seen octants. At a
// settled view, a few meshed 3D nodes, each a sample on one of its
// sub-cubes' items; every 3D node at its rung's size with quads has a
// sub-cube item for each octant with quads.
void caseStatesSeenOctants(Rig& rig) {
    int tried = 0, marked = 0, others = 0, nodesChecked = 0, itemsRight = 0;
    const Terrain& t = rig.view.terrain();
    std::vector<TerrainNodeId> nodes;
    for (TerrainNodeId r : t.cubes().roots()) {
        std::vector<TerrainNodeId> stack{r};
        while (!stack.empty()) {
            const TerrainNodeId id = stack.back();
            stack.pop_back();
            const TerrainNode& n = t.node(id);
            if (const auto sc = rig.view.subCubes(id); sc && n.meshed() && n.atRungSize()) {
                nodes.push_back(id);
                ++nodesChecked;
                // one item per octant with quads, and the node's items those
                std::size_t withQuads = 0;
                bool ok = true;
                const std::vector<std::uint32_t> items = rig.view.itemsOf(id);
                for (const SurveyorDraw::SubCube& c : *sc) {
                    if (c.quads == 0) continue;
                    ++withQuads;
                    // coarse or fine (v0.2.26: on the filled scene, nodes made for
                    // samples are coarse until seen; coarse first is case 24)
                    ok = ok && (c.mesh == SurveyorDraw::SubMesh::Fine || c.mesh == SurveyorDraw::SubMesh::Coarse) &&
                         std::find(items.begin(), items.end(), c.item) != items.end();
                }
                itemsRight += ok && withQuads == items.size() ? 1 : 0;
            }
            if (!n.isLeaf())
                for (TerrainNodeId c : n.children()) stack.push_back(c);
        }
    }
    for (std::size_t k = 0; k < nodes.size() && tried < 6; ++k) {
        const TerrainNodeId id = nodes[k];
        const auto sc = *rig.view.subCubes(id);
        int o = 0;
        while (o < 8 && sc[static_cast<std::size_t>(o)].quads == 0) ++o;
        if (o == 8) continue;
        ++tried;
        const std::uint8_t before = t.cubes().seenOctants(t.cube(id));
        rig.view.noteSamples({seen::Sample{0, 0, sc[static_cast<std::size_t>(o)].item + 1}}, 7.0);
        const std::uint8_t after = t.cubes().seenOctants(t.cube(id));
        marked += (after & (1u << o)) != 0 ? 1 : 0;
        others += (after & ~(before | (1u << o))) != 0 ? 1 : 0;
        CHECK(rig.view.subCubes(id)->at(static_cast<std::size_t>(o)).seenAt == 7.0);
    }
    CHECK(rig.surveyor.validate().empty());
    CHECK(checkInvariants(t) == 0);
    std::printf("  states, seen octants: %d of %d samples marked their octant, %d marked another; %d of %d nodes with an item per octant with quads\n",
                marked, tried, others, itemsRight, nodesChecked);
    CHECK(tried > 0 && marked == tried && others == 0 && itemsRight == nodesChecked);
}

// Case 24 (octree step 5): coarse first. A settled view's sub-cubes are
// coarse (fine in an always fine node, or where the coarse mesh is empty);
// a seen sample switches one to fine, its node drawn throughout, the fine
// mesh a new version of the same item.
void caseStatesCoarseFirst(Rig& rig, const WorldPos& vp) {
    rig.settle(vp);
    const auto made = drawnCubeNode(rig, vp, cartographer::kChunkLog2 + 1, 260.0);  // a coarse node, by a sample's request
    CHECK(made.has_value());
    if (!made) return;
    const Terrain& t = rig.view.terrain();
    int coarse = 0, fine = 0, wrongFine = 0, alwaysFineCoarse = 0;
    std::optional<std::pair<TerrainNodeId, int>> pick;
    for (TerrainNodeId r : t.cubes().roots()) {
        std::vector<TerrainNodeId> stack{r};
        while (!stack.empty()) {
            const TerrainNodeId id = stack.back();
            stack.pop_back();
            const TerrainNode& n = t.node(id);
            if (const auto sc = rig.view.subCubes(id))
                for (int o = 0; o < 8; ++o) {
                    const SurveyorDraw::SubCube& c = (*sc)[static_cast<std::size_t>(o)];
                    if (c.quads == 0) continue;
                    if (c.mesh == SurveyorDraw::SubMesh::Coarse) {
                        ++coarse;
                        alwaysFineCoarse += n.alwaysFine() ? 1 : 0;
                        if (!pick && id == *made) pick = std::pair{id, o};
                    } else {
                        ++fine;
                        // fine only if always fine, seen (earlier cases on the
                        // shared scene see some), or with nothing coarse
                        wrongFine += !n.alwaysFine() && !c.coarse.empty() && !std::isfinite(c.seenAt) ? 1 : 0;
                    }
                }
            if (!n.isLeaf())
                for (TerrainNodeId c : n.children()) stack.push_back(c);
        }
    }
    CHECK(coarse > 0 && wrongFine == 0 && alwaysFineCoarse == 0);
    CHECK(pick.has_value());
    if (!pick) return;
    const auto [id, o] = *pick;
    const std::uint32_t item = rig.view.subCubes(id)->at(static_cast<std::size_t>(o)).item;
    rig.see(id, static_cast<std::uint8_t>(1u << o));
    const bool switched = rig.view.subCubes(id)->at(static_cast<std::size_t>(o)).mesh == SurveyorDraw::SubMesh::Fine;
    rig.update(vp);  // the fine mesh handed out
    rig.flags();     // not installed yet: the coarse one still drawn
    const bool drawnBefore = rig.drawn(id);
    bool newVersion = false;
    for (const SurveyorDraw::Upload& u : rig.pending) newVersion = newVersion || u.item == item;
    rig.install();
    rig.flags();
    CHECK(switched && drawnBefore && newVersion && rig.drawn(id));
    std::printf("  states, coarse first: %d sub-cubes coarse, %d fine; a seen one switched %s, its node drawn throughout %s\n", coarse, fine,
                switched && newVersion ? "yes" : "no", drawnBefore && rig.drawn(id) ? "yes" : "no");
}

// Case 25 (octree step 5): retreating. After an upgrade the parent's
// sub-cube meshes are held; moved back so it is a downgrade's replacement,
// it is meshed from them, without a request, and drawn.
void caseStatesRetreat(Rig& rig, const WorldPos& vp) {
    const auto u = upgradeBySwapAlone(rig, vp);
    CHECK(u.has_value());
    if (!u) return;
    CHECK(rig.view.holds(u->parent));
    const int before = rig.reinstalled;
    rig.settle(vp);
    const int reinstalled = rig.reinstalled - before;
    CHECK(reinstalled >= 1 && !rig.view.holds(u->parent) && rig.drawn(u->parent));
    // What a reinstall keeps and clears (the transition audit, v0.2.16 j): not
    // made again; each sub-cube with quads installed under an item of its own;
    // the tree's seen octants kept (the same meshes were seen); the probes for
    // the children gone with them.
    const auto sc = rig.view.subCubes(u->parent);
    int withItems = 0, withQuads = 0, keptSeen = 0;
    if (sc)
        for (TerrainNodeId c : u->seen) {
            const int o = rig.view.terrain().cubes().octantIndexOf(rig.view.terrain().cube(c));
            keptSeen += o < 8 && std::isfinite((*sc)[static_cast<std::size_t>(o)].seenAt) ? 1 : 0;
        }
    if (sc)
        for (int o = 0; o < 8; ++o) {
            const SurveyorDraw::SubCube& c = (*sc)[static_cast<std::size_t>(o)];
            if (c.quads == 0) continue;
            ++withQuads;
            withItems += c.item != 0 && c.mesh != SurveyorDraw::SubMesh::None && rig.installed[c.item] > 0 ? 1 : 0;
        }
    std::uint8_t seenMask = 0;
    for (TerrainNodeId c : u->seen) seenMask = static_cast<std::uint8_t>(seenMask | (1u << rig.view.terrain().cubes().octantIndexOf(rig.view.terrain().cube(c))));
    const bool seenKept = (rig.view.terrain().cubes().seenOctants(rig.view.terrain().cube(u->parent)) & seenMask) == seenMask;
    CHECK(sc && withQuads > 0 && withItems == withQuads && seenKept && !u->seen.empty() && keptSeen == static_cast<int>(u->seen.size()));
    std::printf("  states, retreat: %d node(s) reinstalled from held meshes; the parent drawn %s, %d of %d sub-cubes with quads installed, "
                "%d of %zu seen sub-cubes kept as seen (not made again), the tree's seen octants kept %s\n",
                reinstalled, rig.drawn(u->parent) ? "yes" : "no", withItems, withQuads, keptSeen, u->seen.size(), seenKept ? "yes" : "no");
}

// (Octree step 5b) a coarse sub-cube, not locked by the fine reach, of a
// coarse node made beyond the eager chunks (as testStatesCoarseFirst's).
std::optional<std::pair<TerrainNodeId, int>> coarseSubCube(Rig& rig, const WorldPos& vp) {
    rig.settle(vp);
    // What the timer cases need is a coarse sub-cube nobody has seen, not a
    // node nobody took (v0.2.26 b: cases share a scene): first among the
    // drawn 128-unit nodes 260 units out or more, each sub-cube once; then
    // nodes asked for as before.
    auto pickIn = [&](TerrainNodeId id) -> std::optional<std::pair<TerrainNodeId, int>> {
        const auto sc = rig.view.subCubes(id);
        if (!sc) return std::nullopt;
        const TerrainNode& n = rig.view.terrain().node(id);
        for (int o = 0; o < 8; ++o) {
            const SurveyorDraw::SubCube& c = (*sc)[static_cast<std::size_t>(o)];
            if (c.quads > 0 && c.mesh == SurveyorDraw::SubMesh::Coarse && !c.locked && !std::isfinite(c.seenAt) &&
                rig.takenSubCubes.insert({n.box.min.x, n.box.min.y, n.box.min.z, n.box.log2Size * 8 + o}).second)
                return std::pair{id, o};
        }
        return std::nullopt;
    };
    for (TerrainNodeId id : rig.drawnNodes) {
        const TerrainNode& n = rig.view.terrain().node(id);
        const double s = sizeOf(n);
        const double dx = static_cast<double>(n.box.min.x) + s / 2.0 - vp.x, dy = static_cast<double>(n.box.min.y) + s / 2.0 - vp.y;
        if (n.box.kind != NodeKind::Cube || n.box.log2Size != cartographer::kChunkLog2 + 1 || std::hypot(dx, dy) < 260.0) continue;
        if (const auto p = pickIn(id)) return p;
    }
    for (int tries = 0; tries < 6; ++tries) {
        const auto made = drawnCubeNode(rig, vp, cartographer::kChunkLog2 + 1, 260.0);
        if (!made) return std::nullopt;
        if (const auto p = pickIn(*made)) return p;
    }
    return std::nullopt;
}
// A sub-cube's state (octree step 5b), and a read-back with no samples at
// `now` (what brings the sub-cubes to what they want).
const SurveyorDraw::SubCube& subCube(const Rig& rig, TerrainNodeId id, int o) { return rig.view.subCubes(id)->at(static_cast<std::size_t>(o)); }
void quietAt(Rig& rig, double now) {
    rig.now = now;
    rig.view.noteSamples({}, now);
}
bool isFine(const Rig& rig, TerrainNodeId id, int o) { return subCube(rig, id, o).mesh == SurveyorDraw::SubMesh::Fine; }

// Case 27 (octree step 5b): coarsening by timeout. A seen sub-cube is fine;
// unseen just under its timeout, still fine; seen again, its clock starts
// over; unseen past it, coarse, a new version of the same item. An always
// fine node's sub-cubes stay fine however long unseen.
void caseStatesCoarsen(Rig& rig, const WorldPos& vp) {
    const auto pick = coarseSubCube(rig, vp);
    CHECK(pick.has_value());
    if (!pick) return;
    const auto [id, o] = *pick;
    const double T = rig.view.surveyor().rules().coarsenAfter;
    const double t0 = rig.now;
    rig.see(id, static_cast<std::uint8_t>(1u << o));
    const bool fineAtFirst = isFine(rig, id, o);
    quietAt(rig, t0 + T - 0.1);
    const bool fineBefore = isFine(rig, id, o);
    rig.see(id, static_cast<std::uint8_t>(1u << o));  // seen again: the clock starts over
    quietAt(rig, t0 + T + 0.5);
    const bool fineAfterAgain = isFine(rig, id, o);
    const long coarsenedBefore = rig.view.subCubeStats().coarsened;
    rig.pending.clear();
    rig.update(vp);
    rig.install();
    quietAt(rig, t0 + 2 * T);
    const bool coarseAfter = !isFine(rig, id, o);
    rig.update(vp);  // the coarse mesh handed out
    bool newVersion = false;
    for (const SurveyorDraw::Upload& u : rig.pending) newVersion = newVersion || u.item == subCube(rig, id, o).item;
    rig.install();
    const long coarsened = rig.view.subCubeStats().coarsened - coarsenedBefore;
    // Always fine: unseen for minutes, none coarse.
    quietAt(rig, t0 + 600.0);
    int alwaysFine = 0, alwaysFineCoarse = 0;
    const Terrain& t = rig.view.terrain();
    for (TerrainNodeId r : t.cubes().roots()) {
        std::vector<TerrainNodeId> stack{r};
        while (!stack.empty()) {
            const TerrainNodeId n = stack.back();
            stack.pop_back();
            const TerrainNode& node = t.node(n);
            if (const auto sc = rig.view.subCubes(n); sc && node.alwaysFine())
                for (const SurveyorDraw::SubCube& c : *sc) {
                    if (c.quads == 0) continue;
                    ++alwaysFine;
                    alwaysFineCoarse += c.mesh == SurveyorDraw::SubMesh::Coarse ? 1 : 0;
                }
            if (!node.isLeaf())
                for (TerrainNodeId c : node.children()) stack.push_back(c);
        }
    }
    rig.update(vp);
    rig.install();
    rig.flags();
    CHECK(fineAtFirst && fineBefore && fineAfterAgain && coarseAfter && newVersion && coarsened >= 1);
    CHECK(alwaysFine > 0 && alwaysFineCoarse == 0);
    std::printf("  states, coarsen: seen fine %s; fine just under the timeout %s, and past it once seen again %s; coarse past it %s (a new version %s, %ld coarsened); %d always fine sub-cubes, %d coarse after 10 minutes unseen\n",
                fineAtFirst ? "yes" : "no", fineBefore ? "yes" : "no", fineAfterAgain ? "yes" : "no", coarseAfter ? "yes" : "no",
                newVersion ? "yes" : "no", coarsened, alwaysFine, alwaysFineCoarse);
}

// Case 28 (octree step 5b): the backoff. Coarsened by its timeout and seen
// again within twice it, a sub-cube's timeout doubles, to the cap; seen
// again later, it is back at the first.
void caseStatesBackoff(Rig& rig, const WorldPos& vp) {
    const auto pick = coarseSubCube(rig, vp);
    CHECK(pick.has_value());
    if (!pick) return;
    const auto [id, o] = *pick;
    const SurveyorRules& rules = rig.view.surveyor().rules();
    const auto bit = static_cast<std::uint8_t>(1u << o);
    double t = rig.now;
    rig.see(id, bit);
    std::vector<double> timeouts;
    const long backoffsBefore = rig.view.subCubeStats().backoffs;
    for (int k = 0; k < 6; ++k) {  // coarsened, then seen 1 s later: each time T doubles
        t += subCube(rig, id, o).timeout + 0.5;
        quietAt(rig, t);
        if (isFine(rig, id, o)) break;
        t += 1.0;
        rig.now = t;
        rig.see(id, bit);
        timeouts.push_back(subCube(rig, id, o).timeout);
    }
    const long backoffs = rig.view.subCubeStats().backoffs - backoffsBefore;
    // Coarsened, then seen well after twice its timeout: back to the first.
    const double last = subCube(rig, id, o).timeout;
    t += last + 0.5;
    quietAt(rig, t);
    t += 2 * last + 1.0;
    rig.now = t;
    rig.see(id, bit);
    const double reset = subCube(rig, id, o).timeout;
    rig.update(vp);
    rig.install();
    rig.flags();
    const std::vector<double> expect{8.0, 16.0, 32.0, 60.0, 60.0, 60.0};
    CHECK(rules.coarsenAfter == 4.0 && rules.coarsenAfterMax == 60.0);
    CHECK(timeouts == expect && backoffs == 6 && reset == rules.coarsenAfter && isFine(rig, id, o));
    std::string seq;
    for (double v : timeouts) seq += (seq.empty() ? "" : ", ") + std::to_string(static_cast<int>(v));
    std::printf("  states, backoff: seen 1 s after each timeout, T went %s s (%ld doubled); seen %.0f s after one, back to %.0f s\n",
                seq.c_str(), backoffs, 2 * last + 1.0, reset);
}

// Case 29 (octree step 5b): the fine reach. A sub-cube beyond it stays
// coarse when seen; inside (1 + h) times it, the lock holds; inside it, a
// seen one goes fine; moved out past (1 + h) times it, coarse again. No
// timeout coarsening or backoff counted.
void caseStatesFineReach(Rig& rig, const WorldPos& vp) {
    const auto pick = coarseSubCube(rig, vp);
    CHECK(pick.has_value());
    if (!pick) return;
    const auto [id, o] = *pick;
    const auto bit = static_cast<std::uint8_t>(1u << o);
    const TerrainNode& n = rig.view.terrain().node(id);
    const double q = static_cast<double>(std::int64_t{1} << n.box.log2Size) / 4;
    const glm::dvec3 centre(static_cast<double>(n.box.min.x) + q * ((o & 1) != 0 ? 3 : 1), static_cast<double>(n.box.min.y) + q * ((o & 2) != 0 ? 3 : 1),
                            static_cast<double>(n.box.min.z) + q * ((o & 4) != 0 ? 3 : 1));
    const double d = glm::length(centre - glm::dvec3(vp.x, vp.y, vp.z));
    const double half = rig.view.surveyor().bandRadius(n.box.log2Size) / 2;
    const double h = rig.view.surveyor().rules().hysteresis;
    auto reachAt = [&](double reach) {  // the fine reach set so it lies at `reach`
        SurveyorRules r = rig.view.surveyor().rules();
        r.fineReach = reach / half;
        rig.view.setRules(r);
    };
    const SurveyorDraw::SubCubeStats before = rig.view.subCubeStats();
    reachAt(d / (1 + 2 * h));  // beyond (1 + h) × the reach: locked
    rig.see(id, bit);
    const bool lockedCoarse = !isFine(rig, id, o) && subCube(rig, id, o).locked;
    reachAt(d / (1 + h / 2));  // beyond the reach, within (1 + h) × it: still locked
    rig.see(id, bit);
    const bool stillLocked = !isFine(rig, id, o) && subCube(rig, id, o).locked;
    reachAt(d * (1 + h / 2));  // inside: unlocked, seen, fine
    rig.see(id, bit);
    const bool fineInside = isFine(rig, id, o) && !subCube(rig, id, o).locked;
    reachAt(d / (1 + h / 2));  // just beyond again: the hysteresis keeps it fine
    rig.see(id, bit);
    const bool fineHeld = isFine(rig, id, o);
    reachAt(d / (1 + 2 * h));  // well beyond: coarse
    rig.see(id, bit);
    const bool coarseAgain = !isFine(rig, id, o) && subCube(rig, id, o).locked;
    const SurveyorDraw::SubCubeStats after = rig.view.subCubeStats();
    rig.update(vp);
    rig.install();
    rig.flags();
    CHECK(lockedCoarse && stillLocked && fineInside && fineHeld && coarseAgain);
    CHECK(after.coarsened == before.coarsened && after.backoffs == before.backoffs);
    std::printf("  states, fine reach: a sub-cube %.0f units out, seen: coarse beyond %s, held beyond the reach %s, fine inside %s, held fine beyond it %s, coarse past (1 + h) %s; %ld timeouts, %ld backoffs counted\n",
                d, lockedCoarse ? "yes" : "no", stillLocked ? "yes" : "no", fineInside ? "yes" : "no", fineHeld ? "yes" : "no",
                coarseAgain ? "yes" : "no", after.coarsened - before.coarsened, after.backoffs - before.backoffs);
}

// (Octree step 6a) a made-up frame of one pixel whose ray runs from the
// camera toward `dir` (unit): clip → camera-relative, the pixel's point on
// the near plane at dir × near (as the renderer's invViewProj gives it).
glm::mat4 oneRay(const glm::dvec3& dir) {
    glm::mat4 m(0.0f);
    m[3] = glm::vec4(glm::vec3(dir * seen::kSampleNear), 1.0f);
    return m;
}

// Case 32 (octree step 6a): a seen sample on the 2D in the reach requests
// the 3D node containing its point (Why::Sample2D); one on the 2D outside
// the reach, nothing.
void caseStatesSample2D(Rig& rig, const WorldPos& vp) {
    rig.settle(vp);
    const Terrain& t = rig.view.terrain();
    constexpr std::uint8_t kInReach2D = SurveyorDraw::kTerrain2D | SurveyorDraw::kTerrainInReach;
    int tried = 0, took = 0, made = 0;
    const int before = rig.surveyor.madeBy()[static_cast<std::size_t>(Why::Sample2D)];
    for (double r = 200.0; r <= 900.0 && tried < 4; r += 100.0)
        for (int a = 0; a < 16 && tried < 4; ++a) {
            const double ang = a * 3.14159265358979 / 8.0;
            const double x = vp.x + r * std::cos(ang), y = vp.y + r * std::sin(ang), z = rig.view.standingHeight(x, y) - 0.5;
            const auto cell = [](double v) { return static_cast<std::int64_t>(std::floor(v)); };
            if (t.cubes().plannedAt(cell(x), cell(y), cell(z)).answer != PlannedAnswer::Pending) continue;
            // The drawn column node over it, in the reach.
            std::optional<TerrainNodeId> col;
            for (TerrainNodeId id : rig.drawnNodes) {
                const TerrainNode& n = t.node(id);
                const double x0 = static_cast<double>(n.box.min.x), y0 = static_cast<double>(n.box.min.y);
                if (n.box.kind == NodeKind::Column && x >= x0 && x < x0 + sizeOf(n) && y >= y0 && y < y0 + sizeOf(n)) col = id;
            }
            if (!col || (rig.view.terrainKind(*col) & kInReach2D) != kInReach2D || rig.view.itemsOf(*col).empty()) continue;
            ++tried;
            const glm::dvec3 d = glm::dvec3(x, y, z) - glm::dvec3(vp.x, vp.y, vp.z);
            const double dist = glm::length(d);
            rig.view.requestFromSamples(vp, oneRay(d / dist), 1, 1, {seen::Sample{0, 0, rig.view.itemsOf(*col).front() + 1, dist}}, rig.now);
            took += rig.view.sampleStats().found2D;
            rig.settle(vp);
            made += t.cubes().plannedAt(cell(x), cell(y), cell(z)).answer != PlannedAnswer::Pending ? 1 : 0;
        }
    const int byWhy = rig.surveyor.madeBy()[static_cast<std::size_t>(Why::Sample2D)] - before;
    CHECK(tried > 0 && took == tried && made == tried && byWhy > 0);
    std::printf("  states, 2D samples: %d points on the in-reach 2D with their 3D unmade, %d requested, %d made (%d chunks by 2D samples)\n",
                tried, took, made, byWhy);
}

// Case 33 (octree step 6a): a seen sample on drawn 3D walks its ray from
// the camera to just before its point and requests the first unmade cell
// (Why::Sample3D; a hidden 2D hill's, or air in front: the slow fix).
void caseStatesSample3D(Rig& rig, const WorldPos& vp) {
    rig.settle(vp);
    // Far 3D, the ground between it and the camera left unmade: the ground
    // 500 units out asked for, in a few directions.
    for (int a = 0; a < 8; ++a) {
        const double ang = a * 3.14159265358979 / 4.0, x = vp.x + 500.0 * std::cos(ang), y = vp.y + 500.0 * std::sin(ang);
        (void)rig.surveyor.want(static_cast<std::int64_t>(std::floor(x)), static_cast<std::int64_t>(std::floor(y)),
                                    static_cast<std::int64_t>(std::floor(rig.view.standingHeight(x, y) - 0.5)), Why::Sample3D, rig.now);
    }
    rig.settle(vp);
    const Terrain& t = rig.view.terrain();
    int candidates = 0, took = 0;
    const int before = rig.surveyor.madeBy()[static_cast<std::size_t>(Why::Sample3D)];
    const std::vector<TerrainNodeId> drawn = rig.drawnNodes;  // settle rewrites the rig's
    for (TerrainNodeId id : drawn) {
        const TerrainNode& n = t.node(id);
        if (n.box.kind != NodeKind::Cube || rig.view.itemsOf(id).empty() || candidates >= 3) continue;
        const double h = sizeOf(n) / 2.0;
        const glm::dvec3 p(static_cast<double>(n.box.min.x) + h, static_cast<double>(n.box.min.y) + h, static_cast<double>(n.box.min.z) + h);
        const glm::dvec3 d = p - glm::dvec3(vp.x, vp.y, vp.z);
        const double dist = glm::length(d);
        const std::optional<WalkEnd> e = t.cubes().firstAlong(vp, d, dist - 1.0);
        if (!e || e->state != CellPass::Want) continue;  // nothing unmade in front
        ++candidates;
        rig.view.requestFromSamples(vp, oneRay(d / dist), 1, 1, {seen::Sample{0, 0, rig.view.itemsOf(id).front() + 1, dist}}, rig.now);
        took += rig.view.sampleStats().found3D;
        rig.settle(vp);
    }
    const int byWhy = rig.surveyor.madeBy()[static_cast<std::size_t>(Why::Sample3D)] - before;
    CHECK(candidates > 0 && took == candidates && byWhy > 0);
    std::printf("  states, 3D samples: %d samples on drawn 3D with an unmade cell before them, %d requested (%d chunks by 3D samples)\n", candidates,
                took, byWhy);
}

// The background sweep (octree step 6d). Its directions:
// unit, the same from the same seed, weighted toward the horizon when still
// (more than a uniform sphere's half within 30° of it) and, moving, mostly
// within 30° of the motion. Its requests: the lowest priority, built only
// when nothing else is wanted; a signal naming a sweep's node takes it over
// (the claim's reason); the sweep's share of the wanted set capped. Then in
// a view: a settled ground, swept for a few seconds, has the sweep make
// chunks, each tagged, none untagged, four rays a frame.
void testSweep() {
    // The directions.
    std::uint64_t a = 7, b = 7;
    bool same = true, unitLength = true;
    int low = 0, follows = 0;
    constexpr int kRays = 4000;
    const glm::dvec3 still(0.0), moving(30.0, 0.0, 0.0);
    for (int i = 0; i < kRays; ++i) {
        const glm::dvec3 d = Surveyor::sweepDirection(a, still);
        same = same && d == Surveyor::sweepDirection(b, still);
        unitLength = unitLength && std::abs(glm::length(d) - 1.0) < 1e-9;
        low += std::abs(d.z) < 0.5 ? 1 : 0;
    }
    std::uint64_t c = 99;
    for (int i = 0; i < kRays; ++i) {
        const glm::dvec3 d = Surveyor::sweepDirection(c, moving);
        unitLength = unitLength && std::abs(glm::length(d) - 1.0) < 1e-9;
        follows += d.x >= std::cos(Surveyor::kSweepCone) - 1e-9 ? 1 : 0;
    }
    CHECK(same && unitLength);
    CHECK(low > 0.65 * kRays && low < 0.8 * kRays);  // the squared sine's 0.71, a uniform sphere's 0.5
    CHECK(follows > 0.6 * kRays);  // at 30 units a second, 0.7 follow the motion (and a few others fall in the cone)
    // The requests.
    SurveyorRules rules;
    rules.rungRadius = 96.0;
    Surveyor viewSurveyor("signal test", rules);
    SurveyorDraw& view = viewSurveyor.enableDrawing(registry(), 1);
    const WorldPos vp = groundViewpoint("signal test");
    (void)view.update(vp);
    const Terrain& t = view.terrain();
    auto chunkOf = [](double v) { return static_cast<std::int64_t>(std::floor(v / 64.0)) * 64; };
    const std::int64_t cx = chunkOf(vp.x), cy = chunkOf(vp.y), cz = chunkOf(vp.z);
    std::vector<std::array<std::int64_t, 3>> unmade;  // chunk-sized, unmade, in the plan, near
    for (int dz = -4; dz <= 4; ++dz)
        for (int dy = -4; dy <= 4; ++dy)
            for (int dx = -4; dx <= 4; ++dx) {
                const std::array<std::int64_t, 3> p{cx + 64 * dx, cy + 64 * dy, cz + 64 * dz};
                const PlannedAt l = t.cubes().plannedAt(p[0] + 32, p[1] + 32, p[2] + 32);
                if (l.answer == PlannedAnswer::Pending && l.box.log2Size == cartographer::kChunkLog2) unmade.push_back(p);
            }
    CHECK(unmade.size() > TerrainBuilder::kMaxSweepRequests + 1);
    if (unmade.size() <= TerrainBuilder::kMaxSweepRequests + 1) return;
    // Its share of the wanted set.
    int taken = 0;
    for (const auto& p : unmade) taken += viewSurveyor.want(p[0] + 32, p[1] + 32, p[2] + 32, Why::Sweep, 0.0) ? 1 : 0;
    CHECK(taken == static_cast<int>(TerrainBuilder::kMaxSweepRequests) && t.requestCount() == TerrainBuilder::kMaxSweepRequests);
    viewSurveyor.expire(TerrainBuilder::kRequestExpiry + 1.0);
    CHECK(t.requestCount() == 0);
    // Lowest priority: two chunks far apart, the nearer the sweep's, the farther a seen sample's;
    // one build step makes the sample's first. Then a sweep's node a request names too is
    // made for that request.
    std::array<std::int64_t, 3> nearOne = unmade.front(), farOne = unmade.front();
    double nearest = 1e30, farthest = -1.0;
    for (const auto& p : unmade) {
        const double d = glm::length(glm::dvec3(static_cast<double>(p[0]) - vp.x, static_cast<double>(p[1]) - vp.y, static_cast<double>(p[2]) - vp.z));
        if (d < nearest) nearest = d, nearOne = p;
        if (d > farthest) farthest = d, farOne = p;
    }
    CHECK(viewSurveyor.want(nearOne[0] + 32, nearOne[1] + 32, nearOne[2] + 32, Why::Sweep, 0.0));
    CHECK(viewSurveyor.want(farOne[0] + 32, farOne[1] + 32, farOne[2] + 32, Why::Sample3D, 0.0));
    const int sweepsBefore = viewSurveyor.madeBy()[static_cast<std::size_t>(Why::Sweep)], sample3DBefore = viewSurveyor.madeBy()[static_cast<std::size_t>(Why::Sample3D)];
    for (int i = 0; i < 40 && viewSurveyor.madeBy()[static_cast<std::size_t>(Why::Sample3D)] == sample3DBefore; ++i) (void)view.update(vp, 1e-9, 1e-9);
    CHECK(viewSurveyor.madeBy()[static_cast<std::size_t>(Why::Sample3D)] == sample3DBefore + 1 && viewSurveyor.madeBy()[static_cast<std::size_t>(Why::Sweep)] == sweepsBefore);
    CHECK(t.cubes().plannedAt(nearOne[0] + 32, nearOne[1] + 32, nearOne[2] + 32).answer == PlannedAnswer::Pending);  // still waiting
    // (Settled says nothing of the sweep's work from v0.2.35: it is
    // background, so this waits for its node itself.)
    for (int i = 0; i < 40 && viewSurveyor.madeBy()[static_cast<std::size_t>(Why::Sweep)] == sweepsBefore; ++i) (void)view.update(vp);
    CHECK(viewSurveyor.madeBy()[static_cast<std::size_t>(Why::Sweep)] == sweepsBefore + 1);  // and then made
    // A signal naming a sweep's node takes it over: tagged by the signal.
    std::optional<std::array<std::int64_t, 3>> again;
    for (const auto& p : unmade)
        if (t.cubes().plannedAt(p[0] + 32, p[1] + 32, p[2] + 32).answer == PlannedAnswer::Pending && p != nearOne && p != farOne) again = p;
    CHECK(again.has_value());
    if (again) {
        const int sweeps = viewSurveyor.madeBy()[static_cast<std::size_t>(Why::Sweep)], faces = viewSurveyor.madeBy()[static_cast<std::size_t>(Why::Sample2D)];
        CHECK(viewSurveyor.want((*again)[0] + 32, (*again)[1] + 32, (*again)[2] + 32, Why::Sweep, 100.0));
        CHECK(viewSurveyor.want((*again)[0] + 32, (*again)[1] + 32, (*again)[2] + 32, Why::Sample2D, 100.1) && t.requestCount() == 1);
        for (int i = 0; i < 40 && !view.settled(); ++i) (void)view.update(vp);
        CHECK(viewSurveyor.madeBy()[static_cast<std::size_t>(Why::Sweep)] == sweeps && viewSurveyor.madeBy()[static_cast<std::size_t>(Why::Sample2D)] == faces + 1);
    }
    // In a view: swept for 300 frames at four rays a frame.
    Rig rig("states test", upgradeRules());
    const WorldPos at = groundViewpoint("states test");
    rig.settle(at);
    const int before = rig.surveyor.madeBy()[static_cast<std::size_t>(Why::Sweep)];
    int rays = 0, found = 0;
    for (int f = 0; f < 300; ++f) {
        rig.surveyor.sweep(at, rig.now);
        rays += rig.surveyor.sweepStats().rays;
        found += rig.surveyor.sweepStats().found;
        rig.update(at);
        rig.install();
        rig.flags();
    }
    rig.settle(at);
    const int made = rig.surveyor.madeBy()[static_cast<std::size_t>(Why::Sweep)] - before;
    CHECK(rays == 4 * 300 && found > 0 && made > 0);
    CHECK(rig.surveyor.madeBy()[static_cast<std::size_t>(Why::Untagged)] == 0);
    std::printf("  sweep: %d rays, %d found an unmade cell, %d chunks made by the sweep in 300 frames; directions %d%% within 30° of the horizon still\n",
                rays, found, made, 100 * low / kRays);
}

// The sweep's line-of-sight (octree step 6d). A node's
// occupancy: one bit per 2×2×2 block of its Brick, set where any cell is
// solid (water and air don't count), a uniform Brick all or none; a segment
// through it blocked exactly where it crosses a set block. Then in a view:
// the walk down from the camera is blocked by the ground it stands on (the
// plain walk passes into what lies under it), the walk up reaches the first
// unmade cell, none of the cells it asks for lie buried, and a want survives
// the plan splitting its node (a want is a point, resolved against the plan
// when the build looks).
void testSweepWalk() {
    namespace terra = cartographer::terra;
    // The grid: a stone wall two blocks thick across a Brick (cells 20 to 23
    // in x), a pool of water beside it.
    auto brick = makePaletteBrick<cartographer::WorldgenMaterial>(2);
    const std::uint32_t air = brick->append(cartographer::kWorldgenAir), stone = brick->append(terra::kStone), water = brick->append(terra::kWater);
    for (int z = 0; z < 64; ++z)
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x)
                brick->setIndex(static_cast<std::uint32_t>(brickCellIndex(x, y, z)), x >= 20 && x < 24 ? stone : (x >= 40 && x < 48 ? water : air));
    const occupancy::Grid g = occupancy::build(*brick);
    int solidBlocks = 0;
    for (int z = 0; z < 32; ++z)
        for (int y = 0; y < 32; ++y)
            for (int x = 0; x < 32; ++x) solidBlocks += g.solid(x, y, z) ? 1 : 0;
    CHECK(solidBlocks == 2 * 32 * 32 && g.solid(10, 3, 3) && g.solid(11, 31, 0) && !g.solid(9, 3, 3) && !g.solid(12, 3, 3) && !g.solid(21, 3, 3));
    // A segment across the wall is blocked; one short of it, past it, along it or inside the water isn't.
    CHECK(occupancy::blocked(g, {0.5, 5.5, 5.5}, {31.5, 5.5, 5.5}));
    CHECK(!occupancy::blocked(g, {0.5, 5.5, 5.5}, {9.9, 5.5, 5.5}));
    CHECK(!occupancy::blocked(g, {12.1, 5.5, 5.5}, {31.5, 5.5, 5.5}));
    CHECK(!occupancy::blocked(g, {5.5, 0.0, 5.5}, {5.5, 32.0, 5.5}));
    CHECK(occupancy::blocked(g, {5.5, 5.5, 5.5}, {16.5, 20.5, 25.5}));   // slanting through it
    CHECK(!occupancy::blocked(g, {-10.0, 5.5, 5.5}, {-1.0, 5.5, 5.5}));  // wholly outside the box
    CHECK(occupancy::blocked(g, {-10.0, 5.5, 5.5}, {40.0, 5.5, 5.5}));   // clipped to it first
    occupancy::Grid none, all;
    all.bits.fill(~std::uint64_t{0});
    CHECK(!occupancy::blocked(none, {0, 0, 0}, {32, 32, 32}) && occupancy::blocked(all, {0, 0, 0}, {1, 1, 1}) && !none.any() && all.any());
    const UniformBrick<cartographer::WorldgenMaterial> sea(terra::kWater), rock(terra::kStone), sky(cartographer::kWorldgenAir);
    CHECK(!occupancy::build(sea).any() && !occupancy::build(sky).any() && occupancy::build(rock).solid(31, 31, 31));
    // In a view.
    SurveyorRules rules;
    rules.rungRadius = 96.0;
    Surveyor viewSurveyor("signal test", rules);
    SurveyorDraw& view = viewSurveyor.enableDrawing(registry(), 1);
    const WorldPos vp = groundViewpoint("signal test");
    (void)view.update(vp);
    const Terrain& tr = view.terrain();
    // Every drawn chunk has an occupancy; a node with no Brick has none.
    int drawnWith = 0, drawnWithout = 0;
    {
        std::vector<TerrainNodeId> stack(tr.cubes().roots().begin(), tr.cubes().roots().end());
        while (!stack.empty()) {
            const TerrainNode& n = tr.node(stack.back());
            stack.pop_back();
            if (!n.isLeaf()) {
                for (TerrainNodeId c : n.children()) stack.push_back(c);
            } else if (n.classified() && n.meshed() && n.box.kind == NodeKind::Cube) {
                (n.occupancy() ? drawnWith : drawnWithout) += 1;
            }
        }
    }
    CHECK(drawnWith > 0);
    std::printf("  sweep walk: %d made nodes with an occupancy, %d without (uniform bricks)\n", drawnWith, drawnWithout);
    const std::optional<WalkEnd> down = tr.cubes().firstVisibleAlong(vp, {0.0, 0.0, -1.0}, 1024.0);
    CHECK(down && down->state == CellPass::Blocked);
    const std::optional<WalkEnd> plain = tr.cubes().firstAlong(vp, {0.0, 0.0, -1.0}, 1024.0);
    // The samples' walk passes made ground (a pixel's ray has seen through it); it ends Blocked
    // only at a certain solid chunk, which hides what is behind it.
    CHECK(!plain || plain->state != CellPass::Blocked ||
          tr.node(tr.cubes().plannedAt(plain->at.x + 32, plain->at.y + 32, plain->at.z + 32).node).content() == cartographer::Content::Solid);
    const std::optional<WalkEnd> up = tr.cubes().firstVisibleAlong(vp, {0.0, 0.0, 1.0}, 1024.0);
    CHECK(up && up->state == CellPass::Want && static_cast<double>(up->at.z) > vp.z - 64.0);
    // Over the sweep's own rays: the cells asked for, the ground's height below them.
    {
        std::uint64_t rng = 2024;
        int plainBuried = 0, plainAsks = 0, visBuried = 0, visAsks = 0, blockedEnds = 0;
        auto buried = [&](const ChunkMin& c) { return static_cast<double>(c.z) + 64.0 < viewSurveyor.heightAt(static_cast<double>(c.x) + 32.0, static_cast<double>(c.y) + 32.0) - 64.0; };
        for (int i = 0; i < 300; ++i) {
            const glm::dvec3 d = Surveyor::sweepDirection(rng, {0.0, 0.0, 0.0});
            if (const auto e = tr.cubes().firstAlong(vp, d, 1024.0); e && e->state == CellPass::Want) ++plainAsks, plainBuried += buried(e->at) ? 1 : 0;
            if (const auto e = tr.cubes().firstVisibleAlong(vp, d, 1024.0)) {
                if (e->state == CellPass::Want) ++visAsks, visBuried += buried(e->at) ? 1 : 0;
                blockedEnds += e->state == CellPass::Blocked ? 1 : 0;
            }
        }
        std::printf("  sweep walks, 300 rays: plain %d asks (%d buried); stopping at what is made %d (%d buried), %d blocked\n", plainAsks,
                    plainBuried, visAsks, visBuried, blockedEnds);
        CHECK(visBuried == 0 && blockedEnds > 0 && visAsks < plainAsks);
    }
    // A want survives its node being split: a coarse unmade leaf wanted at a
    // point, then split as the Surveyor would, and the build makes the child
    // holding the point, tagged as asked.
    std::optional<std::array<std::int64_t, 3>> point;
    for (std::int64_t dz = -768; dz <= 768 && !point; dz += 128)
        for (std::int64_t dy = -768; dy <= 768 && !point; dy += 128)
            for (std::int64_t dx = -768; dx <= 768 && !point; dx += 128) {
                const std::int64_t x = static_cast<std::int64_t>(vp.x) + dx, y = static_cast<std::int64_t>(vp.y) + dy, z = static_cast<std::int64_t>(vp.z) + dz;
                const PlannedAt l = tr.cubes().plannedAt(x, y, z);
                if (l.answer == PlannedAnswer::Pending && l.box.log2Size >= 7 && l.box.log2Size <= 9 && isCoarse(tr.node(l.node).detail()))
                    point = std::array<std::int64_t, 3>{x, y, z};
            }
    CHECK(point.has_value());
    if (point) {
        const auto [x, y, z] = *point;
        const PlannedAt before = tr.cubes().plannedAt(x, y, z);
        CHECK(viewSurveyor.want(x, y, z, Why::Sample3D, 0.0) && tr.requestCount() == 1);
        // The plan splits it (a rung nearer): the node an inner one (Full), each
        // child's detail its size's.
        Terrain& shape = SurveyorTestAccess::trees(viewSurveyor);  // tree-level setup
        const ChildIds& set = shape.addChildren(before.node);
        shape.want(before.node, Detail::Full);
        for (TerrainNodeId c : set) {
            const int l2 = tr.node(c).box.log2Size;
            shape.want(c, l2 == cartographer::kChunkLog2 ? Detail::Full : l2 == 7 ? Detail::Coarse2 : l2 == 8 ? Detail::Coarse4 : Detail::Coarse8);
        }
        const PlannedAt after = tr.cubes().plannedAt(x, y, z);
        CHECK(after.answer == PlannedAnswer::Pending && after.box.log2Size == before.box.log2Size - 1);
        const int sample3DBefore = viewSurveyor.madeBy()[static_cast<std::size_t>(Why::Sample3D)];
        for (int i = 0; i < 200 && tr.cubes().plannedAt(x, y, z).answer == PlannedAnswer::Pending; ++i) (void)viewSurveyor.build(1e-9, 1e-9);
        CHECK(tr.cubes().plannedAt(x, y, z).answer != PlannedAnswer::Pending);
        CHECK(viewSurveyor.madeBy()[static_cast<std::size_t>(Why::Sample3D)] == sample3DBefore + 1 && viewSurveyor.madeBy()[static_cast<std::size_t>(Why::Untagged)] == 0);
        std::printf("  sweep walk: a want at a point in a %lld-unit leaf survived its split: the %lld-unit child made, tagged by the want\n",
                    static_cast<long long>(std::int64_t{1} << before.box.log2Size), static_cast<long long>(std::int64_t{1} << after.box.log2Size));
    }
}

// Seam caps (octree step 5; design/terrain-states.md, "Sub-cubes"): on a
// made-up Brick whose ground is 20 cells deep except in the upper half
// along one axis, where it is 9, and the same turned onto each axis: caps
// exactly where a coarse cell is solid beside fine air across an internal
// octant plane, the same count whichever axis the step lies on.
void testSeamCaps() {
    using cartographer::WorldgenMaterial;
    int counts[3] = {0, 0, 0};
    bool right = true;
    for (int axis = 0; axis < 3; ++axis) {
        // `up` is the depth axis, `step` the one the depth changes along.
        const int up = (axis + 2) % 3, step = axis;
        std::vector<WorldgenMaterial> cells(kBrickCells, cartographer::kWorldgenAir);
        for (int z = 0; z < 64; ++z)
            for (int y = 0; y < 64; ++y)
                for (int x = 0; x < 64; ++x) {
                    const int c[3] = {x, y, z};
                    const int depth = c[step] >= 32 ? 9 : 20;
                    if (c[up] < depth) cells[brickCellIndex(x, y, z)] = cartographer::terra::kStone;
                }
        const auto fine = cartographer::buildBrick(cells);
        const std::vector<WorldgenMaterial> coarse = sub_cubes::downsample(*fine);
        WorldMesh m;
        sub_cubes::addCaps(m, *fine, coarse, [](WorldgenMaterial, int face) { return static_cast<std::uint32_t>(face); });
        counts[axis] = static_cast<int>(m.quads.size());
        for (const std::uint64_t raw : m.quads) {
            const quad::Quad q = quad::unpack(raw);
            right = right && q.cell[up] == 4;  // coarse 4 holds fine 8 (solid) and 9 (air) past the step
        }
    }
    // Across the step's plane, the deep side's cells (16 rows of 32 a side
    // ... 32 of them) face the shallow side's air at fine 9; across the other
    // in-plane octant plane, the shallow half's cells face it both ways (16
    // × 2).
    CHECK(right && counts[0] == 64 && counts[1] == 64 && counts[2] == 64);
    std::printf("  seam caps: %d, %d, %d caps with the step along x, y, z (all at the coarse layer holding fine air)\n", counts[0], counts[1],
                counts[2]);
    // Fine caps (step 5b's point sampling: coarse may be air where fine is
    // solid): a roof, solid from 41 cells up in the upper half along one
    // axis and from 30 in the lower, turned onto each axis. Point sampled,
    // the coarse roof over 41 starts at 42, so fine 41 is solid over coarse
    // air: capped on the fine mesh where the fine cell across is solid too,
    // across the step's plane from the low roof's side (64 cells) and across
    // the other in-plane octant plane within the 41 roof, both ways (32 × 2).
    int fineCounts[3] = {0, 0, 0}, coarseCounts[3] = {0, 0, 0};
    bool fineRight = true;
    for (int axis = 0; axis < 3; ++axis) {
        const int up = (axis + 2) % 3, step = axis;
        std::vector<WorldgenMaterial> cells(kBrickCells, cartographer::kWorldgenAir);
        for (int z = 0; z < 64; ++z)
            for (int y = 0; y < 64; ++y)
                for (int x = 0; x < 64; ++x) {
                    const int c[3] = {x, y, z};
                    if (c[up] >= (c[step] >= 32 ? 41 : 30)) cells[brickCellIndex(x, y, z)] = cartographer::terra::kStone;
                }
        const auto fine = cartographer::buildBrick(cells);
        const std::vector<WorldgenMaterial> coarse = sub_cubes::downsample(*fine);
        WorldMesh f, cm;
        sub_cubes::addFineCaps(f, *fine, coarse, [](WorldgenMaterial, int face) { return static_cast<std::uint32_t>(face); });
        sub_cubes::addCaps(cm, *fine, coarse, [](WorldgenMaterial, int face) { return static_cast<std::uint32_t>(face); });
        fineCounts[axis] = static_cast<int>(f.quads.size());
        coarseCounts[axis] = static_cast<int>(cm.quads.size());
        for (const std::uint64_t raw : f.quads) fineRight = fineRight && quad::unpack(raw).cell[up] == 41;
    }
    CHECK(fineRight && fineCounts[0] == 128 && fineCounts[1] == 128 && fineCounts[2] == 128);
    CHECK(coarseCounts[0] == 0 && coarseCounts[1] == 0 && coarseCounts[2] == 0);
    std::printf("  seam caps, fine: %d, %d, %d caps under a roof at 41 with the step along x, y, z (all at fine 41); %d, %d, %d coarse\n",
                fineCounts[0], fineCounts[1], fineCounts[2], coarseCounts[0], coarseCounts[1], coarseCounts[2]);
}

// Case 16 and invariant 7: nothing solid above the surface: a classified
// cube node directly above a Certain Air node of its size is air too.
void caseStatesAirAbove(Rig& rig, const WorldPos& vp) {
    const Terrain& t = rig.view.terrain();
    std::map<std::tuple<std::int64_t, std::int64_t, std::int64_t, int>, TerrainNodeId> byBox;
    for (TerrainNodeId r : t.cubes().roots()) {
        std::vector<TerrainNodeId> stack{r};
        while (!stack.empty()) {
            const TerrainNode& n = t.node(stack.back());
            byBox[{n.box.min.x, n.box.min.y, n.box.min.z, n.box.log2Size}] = stack.back();
            stack.pop_back();
            if (!n.isLeaf())
                for (TerrainNodeId c : n.children()) stack.push_back(c);
        }
    }
    // The node above each Certain Air node asked for (most of the octree
    // above the ground is never made), then the map rebuilt.
    for (int pass = 0; pass < 4; ++pass) {
        for (const auto& [key, id] : byBox) {
            const TerrainNode& n = t.node(id);
            if (!n.certain() || n.content() != Content::Air) continue;
            const auto& [x, y, z, l] = key;
            const std::int64_t h = std::int64_t{1} << (l - 1);
            (void)rig.surveyor.want(x + h, y + h, z + 3 * h, Why::Sample3D, rig.now);
        }
        rig.settle(vp);
        byBox.clear();
        for (TerrainNodeId r : t.cubes().roots()) {
            std::vector<TerrainNodeId> stack{r};
            while (!stack.empty()) {
                const TerrainNode& n = t.node(stack.back());
                byBox[{n.box.min.x, n.box.min.y, n.box.min.z, n.box.log2Size}] = stack.back();
                stack.pop_back();
                if (!n.isLeaf())
                    for (TerrainNodeId c : n.children()) stack.push_back(c);
            }
        }
    }
    int pairs = 0, bad = 0, unproven = 0;
    for (const auto& [key, id] : byBox) {
        const TerrainNode& n = t.node(id);
        if (!n.certain() || n.content() != Content::Air) continue;
        const auto& [x, y, z, l] = key;
        const auto above = byBox.find({x, y, z + (std::int64_t{1} << l), l});
        if (above == byBox.end() || !t.node(above->second).classified()) continue;
        ++pairs;
        const TerrainNode& a = t.node(above->second);
        if (a.content() != Content::Air) ++bad;
        else if (!a.proven()) ++unproven;
    }
    CHECK(pairs > 0 && bad == 0);
    std::printf("  states, air above: %d Certain Air nodes with a made node above, %d of those not air, %d air not yet proven\n",
                pairs, bad, unproven);
}

// The F1 terrain tab's memory table (v0.2.18 c; SurveyorDraw::memory)
// against a walk of its own through the view's public reads: per tree and
// size, the live nodes, their records and occupancy, the sub-cube meshes
// under each cube node, fine and coarse, and every render item (counted 1
// byte each by the stand-in renderer), probes included.
void caseTerrainMemory(Rig& rig, const WorldPos& vp) {
    // Some sub-cubes seen, so some are fine.
    int seenNodes = 0;
    for (TerrainNodeId id = 0; id < static_cast<TerrainNodeId>(rig.view.terrain().nodeSlots()) && seenNodes < 20; ++id)
        if (rig.view.terrain().node(id).live && rig.view.subCubes(id)) rig.see(id, 0xff), ++seenNodes;
    rig.settle(vp);
    const SurveyorDraw::SubCubeStats st = rig.view.subCubeStats();
    CHECK(st.held == 0);  // nothing held: a walk of the drawn sub-cubes sees every mesh
    const SurveyorDraw::Memory m = rig.view.memory([](std::uint32_t) { return std::uint64_t{1}; });
    std::map<std::pair<int, int>, SurveyorDraw::MemoryRow> want;
    auto meshBytes = [](const WorldMesh& w) { return 8 * (w.quads.size() + w.translucentQuads.size() + w.cutoutQuads.size()); };
    std::uint64_t items = 0;
    for (TerrainNodeId id = 0; id < static_cast<TerrainNodeId>(rig.view.terrain().nodeSlots()); ++id) {
        const TerrainNode& n = rig.view.terrain().node(id);
        if (!n.live) continue;
        SurveyorDraw::MemoryRow& r = want[{n.box.kind == NodeKind::Column ? 0 : 1, n.box.log2Size}];
        ++r.nodes;
        r.recordBytes += sizeof(TerrainNode);
        r.occupancyBytes += n.occupancy() ? sizeof(*n.occupancy()) : 0;
        if (const auto sc = rig.view.subCubes(id))
            for (const SurveyorDraw::SubCube& c : sc) r.fineBytes += meshBytes(c.fine), r.coarseBytes += meshBytes(c.coarse);
        items += rig.view.itemsOf(id).size();
    }
    bool rows = m.rows.size() == want.size();
    std::uint64_t vram = 0, fine = 0;
    int probes = 0;
    for (const SurveyorDraw::MemoryRow& r : m.rows) {
        const auto it = want.find({r.kind == NodeKind::Column ? 0 : 1, r.log2Size});
        rows = rows && it != want.end() && it->second.nodes == r.nodes && it->second.recordBytes == r.recordBytes &&
               it->second.occupancyBytes == r.occupancyBytes && it->second.fineBytes == r.fineBytes &&
               it->second.coarseBytes == r.coarseBytes;
        vram += r.vram, probes += r.probes, fine += r.fineBytes;
    }
    CHECK(rows);
    CHECK(probes == st.probes && vram == items + static_cast<std::uint64_t>(st.probes));
    CHECK(fine > 0 && m.slabBytes == rig.view.terrain().bytes() && m.keyRegions > 0 && m.keyBytes > 0);
    // Largest first within each tree, the 2D's rows before the 3D's.
    bool ordered = true;
    for (std::size_t i = 1; i < m.rows.size(); ++i) {
        const auto& a = m.rows[i - 1];
        const auto& b = m.rows[i];
        ordered = ordered && (a.kind == b.kind ? a.log2Size > b.log2Size : a.kind == NodeKind::Column);
    }
    CHECK(ordered);
    std::printf("  memory table: %zu rows, %d probes, %llu items, %.1f KiB of fine meshes\n", m.rows.size(), probes,
                static_cast<unsigned long long>(items), static_cast<double>(fine) / 1024.0);
}

// v0.2.31 f: the terrain built by free-running workers (three, pulling on
// their own while the build registers and installs) has the inline
// executor's data at every node both made (the world records, box by box:
// data and meshes), the ranked order and a random one; settled from one
// viewpoint, they made the same nodes too. Workers' results land as they
// finish, so nothing about the order is checked.
void testFreeRunningBuild() {
    // (v0.2.32 b) The random order's run is driven through the Surveyor's
    // actor: its turns on the urgent worker beside the pool's.
    auto record = [](bool free, std::optional<std::uint64_t> seed) {
        Surveyor s("free test");
        SurveyorDraw& view = s.enableDrawing(registry(), 1);
        s.setRecordingWorld(true);
        if (seed) s.setRandomGoalOrder(*seed);
        if (free) s.useDispenser();
        std::optional<SurveyorActor> actor;
        if (free && seed) actor.emplace(view);
        const WorldPos vp = groundViewpoint("free test");
        bool settled = false;
        for (int i = 0; i < 40000 && !settled; ++i) {
            if (actor) {
                // As the frame thread does free-running (v0.2.32 c): what has
                // finished taken, the next mail posted, never waiting; the
                // frame's height queries beside the turns; now and then a
                // hold, reading the trees and the draw between turns.
                for (const SurveyorActor::Done& d : actor->take()) settled = d.output.report.settled;
                SurveyorDraw::Mail mail;
                mail.viewpoint = vp;
                mail.draw = false;
                mail.frame = i;
                actor->post(std::move(mail));
                (void)view.standingHeight(vp.x + i % 97, vp.y);
                if (i % 50 == 0) {
                    const SurveyorActor::Hold hold(*actor);
                    (void)view.treesDigest();
                    (void)view.memory([](std::uint32_t) { return std::uint64_t{0}; });
                }
            } else {
                (void)view.update(vp);
                settled = view.settled();
            }
            if (free && !settled) std::this_thread::sleep_for(std::chrono::microseconds(500));
        }
        // Each made node's line by its box (the record's first six fields),
        // read between turns.
        std::optional<SurveyorActor::Hold> hold;
        if (actor) hold.emplace(*actor);
        std::map<std::string, std::string> nodes;
        std::istringstream in(s.worldRecord({}));
        for (std::string line; std::getline(in, line);) {
            if (line.rfind("node ", 0) != 0) continue;
            std::size_t at = 0;
            for (int f = 0; f < 6 && at != std::string::npos; ++f) at = line.find(' ', at + 1);
            nodes[line.substr(0, at)] = at == std::string::npos ? "" : line.substr(at);
        }
        return std::pair{settled, nodes};
    };
    const auto [inlineSettled, inlineNodes] = record(false, std::nullopt);
    const dispenser::Run run(dispenser::Mode::Free, 3);
    for (const std::optional<std::uint64_t> seed : {std::optional<std::uint64_t>{}, std::optional<std::uint64_t>{2026122701u}}) {
        const auto [settled, nodes] = record(true, seed);
        int both = 0, differ = 0, onlyOne = 0;
        for (const auto& [box, line] : nodes) {
            const auto it = inlineNodes.find(box);
            if (it == inlineNodes.end()) ++onlyOne;
            else ++both, differ += it->second == line ? 0 : 1;
        }
        for (const auto& [box, line] : inlineNodes) onlyOne += nodes.count(box) ? 0 : 1;
        CHECK(inlineSettled && settled && both > 0 && differ == 0 && onlyOne == 0);
        std::printf("  free-running (%s): 3 workers, %d nodes made by both, %d with other data, %d made by one only\n",
                    seed ? "a random order, through the Surveyor's actor" : "ranked", both, differ, onlyOne);
    }
}

// v0.2.32 b: the Surveyor's turns through its actor on the urgent worker,
// in lockstep (the build's pulls handed to the pool's worker by the
// baton), are the inline turns: frame by frame the same uploads and draw
// delta, the trees the same at the end. A pause for some frames: the
// actor's wait gives nothing and keeps the mail, merged with the next, as
// the inline side merges its mail by hand; then a resume.
void testSurveyorActor() {
    struct Frame {
        std::vector<std::tuple<std::uint32_t, std::uint64_t, std::size_t>> uploads;
        SurveyorDraw::DrawDelta delta;
        bool ran = false;
    };
    constexpr int kFrames = 240, kPauseFrom = 100, kPauseTo = 110;
    auto drive = [&](bool actorSide, std::vector<Frame>& frames) {
        SurveyorRules rules;
        rules.rungRadius = 96.0;  // a small sphere: the test's cost
        Surveyor s("actor test", rules);
        s.setFixedRequestMs(1.0);
        SurveyorDraw& view = s.enableDrawing(registry(), 1);
        if (actorSide) s.useDispenser();
        std::optional<SurveyorActor> actor;
        if (actorSide) actor.emplace(view);
        const WorldPos vp = groundViewpoint("actor test");
        std::map<std::uint32_t, std::uint64_t> installed;
        std::vector<std::pair<std::uint32_t, std::uint64_t>> reported;
        std::optional<SurveyorDraw::Mail> held;  // the inline side's mail kept while paused
        for (int i = 0; i < kFrames; ++i) {
            const bool paused = i >= kPauseFrom && i < kPauseTo;
            if (actorSide && i == kPauseFrom) dispenser::intend(dispenser::Intention::Pause), dispenser::service();
            if (actorSide && i == kPauseTo) dispenser::intend(dispenser::Intention::Resume), dispenser::service();
            SurveyorDraw::Mail mail;
            mail.viewpoint = {vp.x + i * 1.5, vp.y, vp.z};
            mail.budgetMs = 4.0;
            mail.now = i / 60.0;
            mail.installs = std::exchange(reported, {});
            if (i > 0) mail.sweep = std::pair{mail.viewpoint, mail.now.value_or(0.0)};
            if (i == kPauseFrom) {  // new rules in a paused frame's mail: kept by the merge
                SurveyorRules wider = rules;
                wider.rungRadius = 128.0;
                mail.rules = wider;
            }
            std::optional<SurveyorDraw::Output> out;
            if (actorSide) {
                actor->post(std::move(mail));
                std::vector<SurveyorActor::Done> outs = actor->wait();
                CHECK(outs.size() <= 1);  // lockstep: the one turn handed over, or none (paused)
                if (!outs.empty()) out = std::move(outs.front().output);
            } else {
                if (held) held->merge(std::move(mail));
                else held = std::move(mail);
                if (!paused) out = view.turn(std::exchange(held, std::nullopt).value());
            }
            Frame f;
            f.ran = out.has_value();
            if (out) {
                for (const SurveyorDraw::Upload& u : out->uploads) {
                    f.uploads.emplace_back(u.item, u.version, u.mesh.quads.size());
                    std::uint64_t& v = installed[u.item];
                    if (u.version > v) v = u.version, reported.emplace_back(u.item, u.version);
                }
                f.delta = std::move(out->delta);
            }
            frames.push_back(std::move(f));
        }
        return s.trees().treesDigest();
    };
    std::vector<Frame> inlineFrames, actorFrames;
    const std::uint64_t inlineTrees = drive(false, inlineFrames);
    std::uint64_t actorTrees = 0;
    {
        const dispenser::Run run(/*lockstep=*/true);
        actorTrees = drive(true, actorFrames);
    }
    int differ = 0, pausedRan = 0;
    for (int i = 0; i < kFrames; ++i) {
        const Frame &a = inlineFrames[static_cast<std::size_t>(i)], &b = actorFrames[static_cast<std::size_t>(i)];
        if (i >= kPauseFrom && i < kPauseTo) pausedRan += b.ran ? 1 : 0;
        if (a.ran != b.ran || a.uploads != b.uploads || a.delta.drawn != b.delta.drawn || a.delta.chunkFlags != b.delta.chunkFlags ||
            a.delta.kinds != b.delta.kinds)
            ++differ;
    }
    CHECK(differ == 0 && pausedRan == 0 && inlineTrees == actorTrees);
    std::printf("  the Surveyor's actor (lockstep): %d frames, %d differing from inline turns, %d turns while paused; the trees %s\n",
                kFrames, differ, pausedRan, inlineTrees == actorTrees ? "equal" : "DIFFERENT");
}

void runLockstepTests() {
    testLockstepBuild();
    testSurveyorActor();
    testFreeRunningBuild();
}

// The settled "states test" scene with the 3D filled (v0.2.26 b: several
// things tested per built terrain, what matters being that some test fails
// on a regression): the cases that only observe it
// first, then those that ask for more of it (seen octants, air above, the
// memory table's seen sub-cubes), then the one that moves the viewpoint
// (intent). Each case's checks hold of any settled scene of these rules.
void testStatesFilledScene() {
    Rig rig("states test", stateRules());
    const WorldPos vp = groundViewpoint("states test");
    rig.settle(vp);
    rig.fill3D(vp);
    TIMED([&] { caseStatesBoth(rig, vp); });
    TIMED([&] { caseStatesTwoDAndThreeD(rig, vp); });
    TIMED([&] { caseStatesSeenOctants(rig); });
    TIMED([&] { caseStatesAirAbove(rig, vp); });
    TIMED([&] { caseTerrainMemory(rig, vp); });
    TIMED([&] { caseStatesIntent(rig, vp); });
}

// The settled "states test" scene (v0.2.26 b): the cases that start from it
// run in turn on one rig, each settled back at the viewpoint first, each on
// a node no earlier case took (drawnCubeNode). Those that move away come
// after the upgrades (eviction moves 400,000 away: the scene is made again
// after it), and those that run the clock on by minutes last. A case's
// checks hold of the scene as the cases before it leave it.
void testStatesSettledScene() {
    Rig rig("states test", stateRules());
    const WorldPos vp = groundViewpoint("states test");
    rig.settle(vp);
    TIMED([&] { caseStatesUpgradeCandidates(rig, vp); });
    rig.settle(vp);
    TIMED([&] { caseStatesLeftToFeedback(rig, vp); });
    rig.settle(vp);
    TIMED([&] { caseStatesSeenAfterRetreat(rig, vp); });
    rig.settle(vp);
    TIMED([&] { caseStatesRetreat(rig, vp); });
    rig.settle(vp);
    TIMED([&] { caseStatesEvictHeld(rig, vp); });
    rig.settle(vp);
    TIMED([&] { caseStatesOctantNodes(rig, vp); });
    rig.settle(vp);
    TIMED([&] { caseStatesPointQuery(rig, vp); });
    rig.settle(vp);
    TIMED([&] { caseStatesOneRung(rig, vp); });
    rig.settle(vp);
    TIMED([&] { caseStatesUpgradeDowngrade(rig, vp); });

    rig.settle(vp);
    TIMED([&] { caseStatesMergeBack(rig, vp); });
    rig.settle(vp);
    TIMED([&] { caseStatesSwapPerOctant(rig, vp); });
    rig.settle(vp);
    TIMED([&] { caseStatesWithdrawnUnderHeld(rig, vp); });
    rig.settle(vp);
    TIMED([&] { caseStatesMergedSetDropped(rig, vp); });
    rig.settle(vp);
    TIMED([&] { caseStatesWithdrawnResultDropped(rig, vp); });
    rig.settle(vp);
    TIMED([&] { caseStatesWithdrawAll(rig, vp); });
    rig.settle(vp);
    TIMED([&] { caseReplanScore(rig, vp); });
    rig.settle(vp);
    TIMED([&] { caseStatesCoarseFirst(rig, vp); });
    rig.settle(vp);
    TIMED([&] { caseStatesSample2D(rig, vp); });
    rig.settle(vp);
    TIMED([&] { caseStatesSample3D(rig, vp); });
    rig.settle(vp);
    TIMED([&] { caseStatesRetiring(rig, vp); });
    rig.settle(vp);
    TIMED([&] { caseStatesTileBack(rig, vp); });
    rig.settle(vp);
    TIMED([&] { caseStatesBelow2D(rig, vp); });
    rig.settle(vp);
    TIMED([&] { caseStatesFineReach(rig, vp); });
    rig.settle(vp);
    TIMED([&] { caseStatesCoarsen(rig, vp); });
    rig.settle(vp);
    TIMED([&] { caseStatesBackoff(rig, vp); });
}

// Each runner in two parts for ctest's parallel runs (v0.2.26: ctest -j
// runs them side by side; 0, both): the settled scene, then the rest.
void runTerrainStatesTests(int part) {
    // Covered elsewhere: 12 by testSolidChunks; 13 by testWaterBoxes; 14 by
    // testView (beyondDrawn).
    if (part != 2) TIMED(testStatesSettledScene);
    if (part != 1) {
        TIMED(testStatesFilledScene);
        TIMED(testStatesAboveGround);
        TIMED(testStatesBeyondReach);
        TIMED(testLockstepBuild);
        TIMED(testSeenFoldOverEmpty);
        TIMED(testTurnAsPieces);
        TIMED(testSurveyorActor);
        TIMED(testFreeRunningBuild);
        TIMED(testSeamCaps);
    }
    std::printf("  states: %d expected failures (each a case still to fix)\n", check::expected());
}

// In two parts of about equal time (v0.2.26), split before testProbes.
void runTerrainTreeTests(int part) {
    if (part != 2) {
        TIMED(testTree);
        TIMED(testIndexes);
        TIMED(testFatalChecks);
        TIMED(testQuadtree);
        TIMED(testColumnMesh);
        TIMED(testColumnSurface);
        TIMED(testFarSurfaceSkirts);
        TIMED(testFarTolerance);
        TIMED(testSlopeNormals);
        TIMED(testSeamNormals);
        TIMED(testMeshExtent);
        TIMED(testOctree);
        TIMED(testHysteresis);
        TIMED(testView);
        TIMED(testGroundAlong);
        TIMED(testBelow2D);
        TIMED(testSignals);
        TIMED(testRegisteredAtOnce);
        TIMED(testRequestCap);
        TIMED(testSweep);
        TIMED(testSweepWalk);
    }
    if (part != 1) {
        TIMED(testProbes);
        TIMED(testRungs);
        TIMED(testHighAbove);
        TIMED(testCoarseBricks);
        TIMED(testCoarseSignals);
        TIMED(testMotion);
        TIMED(testWaterBoxes);
        TIMED(testSeaDive);
        TIMED(testUnderground);
        TIMED(testSolidChunks);
        TIMED(testUnseenProbes);
        TIMED(testFrontierProbes);
        TIMED(testTwoDProbeKind);
    }
}

// beacon_tests --time-far-field (Release): the quadtree alone (no 3D, no
// cap) out to the view radius for a few viewpoints (versions.md v0.2.12:
// measure the 2D layer alone first).
void timeFarField() {
    SurveyorRules rules;
    rules.threeD = false;
    struct Spot {
        const char* name;
        WorldPos at;
    };
    Surveyor probeSurveyor("lantern");
    const Terrain& probe = probeSurveyor.trees();
    std::map<TerrainNodeId, RootSamples> rootSamples;
    const WorldPos land = landViewpoint(probeSurveyor, &rootSamples);
    // A coast: a root sample on land next to one at sea.
    WorldPos coast = land;
    {
        const RootSamples& rd = rootSamples.at(probe.columns().roots().front());
        const cartographer::TerrainInputs in{rd.box, rd.fields};
        const cartographer::Grid& top = *rd.top;
        bool found = false;
        for (int j = 20; j < 110 && !found; ++j)
            for (int i = 20; i < 110 && !found; ++i)
                if (cartographer::surfaceAt(in, i, j) > 5.0 && cartographer::surfaceAt(in, i + 1, j) < -5.0) {
                    const auto p = top.position(i, j);
                    coast = {static_cast<double>(p[0]) + 512.0, static_cast<double>(p[1]) + 0.5, 2.0};
                    found = true;
                }
        CHECK(found);
    }
    const Spot spots[] = {{"land, inside a root", land}, {"a coast", coast}, {"a root corner", {0.5, 0.5, 2.0}}};
    for (const Spot& sp : spots) {
        Surveyor s("lantern");
        const Terrain& t = s.trees();
        s.setRules(rules);
        s.setViewpoint(sp.at);
        BuildStats b;
        const PlanStats st = planAndBuild(s, &b);
        std::printf("%s, at (%.0f, %.0f, %.0f):\n", sp.name, sp.at.x, sp.at.y, sp.at.z);
        std::printf("  %zu roots, %d nodes; marking out %.2f ms; building %.0f ms in %d requests; tree memory %.1f KiB (%zu B a node)\n",
                    t.columns().roots().size(), nodeCount(t, NodeKind::Column), st.milliseconds, b.milliseconds, b.requests,
                    static_cast<double>(t.bytes()) / 1024.0, sizeof(TerrainNode));
        // The same plan again: every probe from the cache.
        const PlanStats again = s.plan();
        std::printf("  height lookups: %d, %d from the cache (again: %d, %d from the cache, marking out %.2f ms)\n", st.heightLookups, st.heightHits,
                    again.heightLookups, again.heightHits, again.milliseconds);
        std::printf("  node size  requests  ms/request\n");
        for (auto it = b.bySize.rbegin(); it != b.bySize.rend(); ++it)
            std::printf("  %9lld  %8d  %10.2f\n", static_cast<long long>(std::int64_t{1} << it->first), it->second.requests,
                        it->second.requests ? it->second.milliseconds / it->second.requests : 0.0);
    }
}

// The drawn view at far-field.json's camera (v0.2.15 step b, the far
// field's baseline): the view built in full (the 3D only its eager seed:
// the signals need a GPU), then each drawn node's quads, by kind and by
// distance band (to the node's square at z = 0). The 2D is blocks out to
// the handover (1,024) at `blockSpacingMax` 4, the default, or to 2,048 at
// 8; triangles beyond (step d). Bytes: 8 a quad in the mesh pool.
void timeDrawnFarField(std::int64_t blockSpacingMax) {
    const WorldPos vp = kFarFieldCamera;
    SurveyorRules rules;
    rules.blockSpacingMax = blockSpacingMax;
    Surveyor viewSurveyor(kFarFieldSeed, rules);
    SurveyorDraw& view = viewSurveyor.enableDrawing(registry(), 1);
    struct Size {
        std::size_t quads = 0, triangles = 0, bytes = 0;
    };
    std::map<std::uint32_t, Size> sizes;  // by item, its latest mesh's
    std::map<std::uint32_t, std::uint64_t> installed;
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 400; ++i) {
        for (const SurveyorDraw::Upload& u : view.update(vp)) {
            const WorldMesh& m = u.mesh;
            const MeshDescriptor d{.counts = {static_cast<std::uint32_t>(m.quads.size()), static_cast<std::uint32_t>(m.translucentQuads.size()),
                                              static_cast<std::uint32_t>(m.cutoutQuads.size()),
                                              static_cast<std::uint32_t>(m.surfaceAppearances.size()),
                                              static_cast<std::uint32_t>(m.surfaceVertices.size()),
                                              static_cast<std::uint32_t>(m.surfaceIndices.size())}};
            sizes[u.item] = {m.quads.size() + m.cutoutQuads.size() + m.translucentQuads.size(), m.surfaceIndices.size() / 3,
                             static_cast<std::size_t>(d.words() * 8)};
            installed[u.item] = std::max(installed[u.item], u.version);
        }
        if (view.settled()) break;
    }
    const double buildMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::vector<TerrainNodeId> drawn;
    (void)view.drawFlags(
        [&](std::uint32_t item) {
            const auto it = installed.find(item);
            return it == installed.end() ? std::uint64_t{0} : it->second;
        },
        &drawn);
    struct Band {
        const char* name;
        double upTo;
        int nodes = 0;
        Size size;
    };
    auto add = [](Size& to, const Size& s) {
        to.quads += s.quads;
        to.triangles += s.triangles;
        to.bytes += s.bytes;
    };
    Band bands[] = {{"2D within 1,024", 1024.0}, {"2D 1,024 to 2,048", 2048.0}, {"2D 2,048 to 8,192", 8192.0}, {"2D 8,192 to 32,768", 32768.0},
                    {"2D beyond 32,768", std::numeric_limits<double>::infinity()}};
    std::map<int, std::pair<int, Size>> bySize;  // 2D beyond 2,048: node size → nodes, sizes
    int nodes3D = 0;
    Size size3D;
    for (TerrainNodeId id : drawn) {
        const TerrainNode& n = view.terrain().node(id);
        Size q;
        for (std::uint32_t item : view.itemsOf(id)) add(q, sizes[item]);
        if (n.box.kind == NodeKind::Cube) {
            ++nodes3D;
            add(size3D, q);
            continue;
        }
        const double size = static_cast<double>(std::int64_t{1} << n.box.log2Size);
        const double dx = std::max({0.0, static_cast<double>(n.box.min.x) - vp.x, vp.x - static_cast<double>(n.box.min.x) - size});
        const double dy = std::max({0.0, static_cast<double>(n.box.min.y) - vp.y, vp.y - static_cast<double>(n.box.min.y) - size});
        const double d = std::sqrt(dx * dx + dy * dy + vp.z * vp.z);
        for (Band& b : bands)
            if (d < b.upTo) {
                ++b.nodes;
                add(b.size, q);
                break;
            }
        if (d >= 2048.0) {
            ++bySize[n.box.log2Size].first;
            add(bySize[n.box.log2Size].second, q);
        }
    }
    auto mib = [](std::size_t bytes) { return static_cast<double>(bytes) / (1024.0 * 1024.0); };
    std::printf("the drawn view at far-field.json's camera, blocks to spacing %lld (built in %.0f ms; the 3D its eager seed only):\n",
                static_cast<long long>(blockSpacingMax), buildMs);
    std::printf("  %-20s %6s %10s %10s %9s\n", "", "nodes", "quads", "triangles", "MiB");
    Size all2D;
    for (const Band& b : bands) {
        std::printf("  %-20s %6d %10zu %10zu %9.2f\n", b.name, b.nodes, b.size.quads, b.size.triangles, mib(b.size.bytes));
        add(all2D, b.size);
    }
    std::printf("  %-20s %6d %10zu %10zu %9.2f\n", "3D (eager)", nodes3D, size3D.quads, size3D.triangles, mib(size3D.bytes));
    std::printf("  2D in all: %zu quads, %zu triangles, %.2f MiB; 2D meshing %.0f ms\n", all2D.quads, all2D.triangles,
                mib(all2D.bytes), view.stats().meshMs);
    std::printf("  CPU: the tree %.2f MiB (%zu column roots)\n", mib(view.terrain().bytes()), view.terrain().columns().roots().size());
    std::printf("  2D beyond 2,048 by node size (a far surface's tolerance from its nearest drawn distance):\n"
                "  %9s %6s %10s %10s %9s %9s %9s\n", "size", "nodes", "quads", "triangles", "KiB/node", "nearest", "tolerance");
    const double px = view.surveyor().rules().farPixels;
    for (const auto& [log2, nq] : bySize)
        std::printf("  %9lld %6d %10zu %10zu %9.1f %9.0f %9.2f\n", static_cast<long long>(std::int64_t{1} << log2), nq.first,
                    nq.second.quads, nq.second.triangles, static_cast<double>(nq.second.bytes) / 1024.0 / nq.first,
                    far_tolerance::nearestDrawn(log2, view.surveyor().rules().levelRule(), blockSpacingMax), far_tolerance::forNode(log2, view.surveyor().rules().levelRule(), px, blockSpacingMax));
}

// beacon_tests --assess-cracks (Release; octree tuning, the 2D's gaps): at
// a camera (far-field.json's by default), the drawn far surfaces' borders against their
// neighbours': where two nodes share a border, how far the heights of their
// border polylines disagree at any vertex of either, and the larger of
// their tolerances. A crack opens where one is higher than the other, so
// the skirt that hides it must reach the disagreement.
CrackReport assessCracks(const std::string& seedOrEmpty, const WorldPos& at, bool print) {
    const std::string seed = seedOrEmpty.empty() ? std::string(kFarFieldSeed) : seedOrEmpty;
    const WorldPos vp = seedOrEmpty.empty() ? kFarFieldCamera : at;
    SurveyorRules rules;
    Surveyor viewSurveyor(seed, rules);
    SurveyorDraw& view = viewSurveyor.enableDrawing(registry(), 1);
    std::map<std::uint32_t, WorldMesh> meshes;  // by item, the latest
    std::map<std::uint32_t, std::uint64_t> installed;
    for (int i = 0; i < 400; ++i) {
        for (SurveyorDraw::Upload& u : view.update(vp)) {
            installed[u.item] = std::max(installed[u.item], u.version);
            meshes[u.item] = std::move(u.mesh);
        }
        if (view.settled()) break;
    }
    std::vector<TerrainNodeId> drawn;
    (void)view.drawFlags(
        [&](std::uint32_t item) {
            const auto it = installed.find(item);
            return it == installed.end() ? std::uint64_t{0} : it->second;
        },
        &drawn);
    // A far surface's border: (position along it in units, height) by vertex.
    struct Edge {
        std::vector<std::pair<double, double>> pts;  // the border's top vertices
        double depth = 0.0;                          // its skirt's, 0 for none
    };
    struct Node {
        NodeBox box;
        double tolerance = 0.0;
        Edge edge[4];  // x = 0, x = 64, y = 0, y = 64
    };
    std::vector<Node> nodes;
    const SurveyorRules& r = view.surveyor().rules();
    for (TerrainNodeId id : drawn) {
        const TerrainNode& tn = view.terrain().node(id);
        if (tn.box.kind != NodeKind::Column) continue;
        const std::vector<std::uint32_t> items = view.itemsOf(id);
        if (items.size() != 1) continue;
        const WorldMesh& m = meshes[items[0]];
        if (m.surfaceVertices.empty()) continue;  // blocks
        Node nd;
        nd.box = tn.box;
        nd.tolerance = far_tolerance::forNode(tn.box.log2Size, r.levelRule(), r.farPixels, r.blockSpacingMax);
        const double s = static_cast<double>((std::int64_t{1} << tn.box.log2Size) / 64);
        // A border vertex and its skirt's copy share x and y: the higher is
        // the top, and the largest drop to a lower copy the edge's depth.
        std::map<std::pair<int, int>, std::pair<double, double>> span;  // (x, y) -> highest, lowest
        for (std::uint64_t raw : m.surfaceVertices) {
            const surface::Vertex v = surface::unpack(raw);
            const double z = m.origin.z + v.height * surface::kHeightStep;
            auto [it, fresh] = span.try_emplace({v.x, v.y}, z, z);
            if (!fresh) it->second = {std::max(it->second.first, z), std::min(it->second.second, z)};
        }
        for (const auto& [xy, hl] : span) {
            const auto [x, y] = xy;
            const bool on[4] = {x == 0, x == 64, y == 0, y == 64};
            for (int e = 0; e < 4; ++e) {
                if (!on[e]) continue;
                const double along = e < 2 ? static_cast<double>(tn.box.min.y) + y * s : static_cast<double>(tn.box.min.x) + x * s;
                nd.edge[e].pts.push_back({along, hl.first});
                nd.edge[e].depth = std::max(nd.edge[e].depth, hl.first - hl.second);
            }
        }
        for (Edge& e : nd.edge) std::sort(e.pts.begin(), e.pts.end());
        nodes.push_back(std::move(nd));
    }
    auto heightAt = [](const Edge& e, double p) {
        const auto hi = std::lower_bound(e.pts.begin(), e.pts.end(), std::pair{p, -1e30});
        if (hi == e.pts.begin()) return hi->second;
        if (hi == e.pts.end()) return e.pts.back().second;
        const auto lo = hi - 1;
        const double t = hi->first == lo->first ? 0.0 : (p - lo->first) / (hi->first - lo->first);
        return lo->second + t * (hi->second - lo->second);
    };
    struct Row {
        int pairs = 0;
        double worst = 0.0, worstRatio = 0.0;
        int over[5] = {0, 0, 0, 0, 0};  // pairs whose disagreement exceeds 0.5, 1, 2, 3, 4 tolerances
    };
    std::map<std::pair<int, int>, Row> rows;  // by the two nodes' sizes (smaller first)
    struct Need {
        int pairs = 0;
        double tolerance = 0.0, worstAbove = 0.0, worstK = 0.0;
    };
    int borders = 0, uncovered = 0;  // each direction of each shared border; those a skirt leaves open
    double worstUncovered = 0.0;
    std::map<std::pair<int, int>, Need> needs;  // by a node's size and its neighbour's relation (-1 finer, 0 same, 1 coarser)
    // Nodes on either side of a vertical line x = X (a's right edge, b's left)
    // or a horizontal y = Y: the border's overlap.
    for (std::size_t a = 0; a < nodes.size(); ++a)
        for (std::size_t b = 0; b < nodes.size(); ++b) {
            if (a == b) continue;
            const NodeBox &A = nodes[a].box, &B = nodes[b].box;
            const std::int64_t sa = std::int64_t{1} << A.log2Size, sb = std::int64_t{1} << B.log2Size;
            for (int axis = 0; axis < 2; ++axis) {
                // axis 0: A's x = 64 edge on B's x = 0 edge; axis 1: the y edges.
                const std::int64_t aAt = (axis == 0 ? A.min.x : A.min.y) + sa, bAt = axis == 0 ? B.min.x : B.min.y;
                if (aAt != bAt) continue;
                const std::int64_t a0 = axis == 0 ? A.min.y : A.min.x, b0 = axis == 0 ? B.min.y : B.min.x;
                const std::int64_t lo = std::max(a0, b0), hi = std::min(a0 + sa, b0 + sb);
                if (lo >= hi) continue;
                const Edge& ea = nodes[a].edge[axis == 0 ? 1 : 3];
                const Edge& eb = nodes[b].edge[axis == 0 ? 0 : 2];
                double worst = 0.0;
                for (const Edge* e : {&ea, &eb})
                    for (const auto& [p, z] : e->pts) {
                        if (p < static_cast<double>(lo) || p > static_cast<double>(hi)) continue;
                        worst = std::max(worst, std::abs(heightAt(ea, p) - heightAt(eb, p)));
                    }
                const double tol = std::max(nodes[a].tolerance, nodes[b].tolerance);
                // The depth a skirt on a's border needs: the most a stands
                // above b there, against a's own tolerance (and its spacing).
                double above = 0.0;
                for (const Edge* e : {&ea, &eb})
                    for (const auto& [p, z] : e->pts) {
                        if (p < static_cast<double>(lo) || p > static_cast<double>(hi)) continue;
                        above = std::max(above, heightAt(ea, p) - heightAt(eb, p));
                    }
                // Where a stands above b by more than a's skirt reaches: a crack
                // left open.
                ++borders;
                if (above > ea.depth + 1e-9) {
                    ++uncovered;
                    worstUncovered = std::max(worstUncovered, above - ea.depth);
                }
                Need& need = needs[{A.log2Size, B.log2Size < A.log2Size ? -1 : B.log2Size > A.log2Size ? 1 : 0}];
                need.tolerance = nodes[a].tolerance;
                ++need.pairs;
                need.worstAbove = std::max(need.worstAbove, above);
                need.worstK = std::max(need.worstK, above / nodes[a].tolerance);
                Row& row = rows[{std::min(A.log2Size, B.log2Size), std::max(A.log2Size, B.log2Size)}];
                ++row.pairs;
                row.worst = std::max(row.worst, worst);
                row.worstRatio = std::max(row.worstRatio, worst / tol);
                for (int k = 0; k < 5; ++k) row.over[k] += worst > tol * (k < 2 ? 0.5 * (k + 1) : k) ? 1 : 0;
            }
        }
    if (!print) return {nodes.size(), borders, uncovered, worstUncovered};
    std::printf("the drawn far surfaces' shared borders at (%.1f, %.1f, %.1f) (%zu far surfaces):\n", vp.x, vp.y, vp.z, nodes.size());
    std::printf("  %7s %7s %6s %9s %11s   pairs over 0.5 1 2 3 4 x the larger tolerance\n", "size", "size", "pairs", "worst", "worst/tol");
    int total = 0;
    int over[5] = {0, 0, 0, 0, 0};
    for (const auto& [key, row] : rows) {
        std::printf("  %7lld %7lld %6d %9.2f %11.2f   %d %d %d %d %d\n", static_cast<long long>(std::int64_t{1} << key.first),
                    static_cast<long long>(std::int64_t{1} << key.second), row.pairs, row.worst, row.worstRatio, row.over[0], row.over[1],
                    row.over[2], row.over[3], row.over[4]);
        total += row.pairs;
        for (int k = 0; k < 5; ++k) over[k] += row.over[k];
    }
    std::printf("  all: %d pairs; over 0.5 1 2 3 4 tolerances: %d %d %d %d %d\n", total, over[0], over[1], over[2], over[3], over[4]);
    std::printf("  skirts: %d of %d borders (each direction) left open, by at most %.2f units\n", uncovered, borders, worstUncovered);
    std::printf("  the depth a skirt on a node's border needs (the most it stands above a neighbour), by its size and the neighbour:\n");
    std::printf("  %7s %9s %6s %9s %9s %9s %9s %9s\n", "size", "neighbour", "pairs", "tolerance", "spacing", "needs", "needs/tol", "needs/sp");
    for (const auto& [key, nd] : needs)
        std::printf("  %7lld %9s %6d %9.2f %9lld %9.2f %9.2f %9.2f\n", static_cast<long long>(std::int64_t{1} << key.first),
                    key.second < 0 ? "finer" : key.second > 0 ? "coarser" : "same", nd.pairs, nd.tolerance,
                    static_cast<long long>((std::int64_t{1} << key.first) / 64), nd.worstAbove, nd.worstK,
                    nd.worstAbove / static_cast<double>((std::int64_t{1} << key.first) / 64));
    return {nodes.size(), borders, uncovered, worstUncovered};
}

// beacon_tests --assess-on-demand (Release; v0.2.15 step e, an assessment,
// nothing built): at far-field.json's camera, the 2D alone (as
// --time-far-field), every far surface leaf's grid kept, and per node size:
//   - the samples its grid holds (with the apron) against those a top-down
//     bisection sampling on demand would read: every midpoint it tests, the
//     mesh's vertices, and their normals' four neighbours;
//   - triangles and the true error (the most the grid strays from a final
//     triangle, at any sample it covers) of step d's exact bound against
//     the classic midpoint-only test (split while the long edge's midpoint
//     strays from the edge by more than the tolerance; crack-free by
//     forcing the splits a split needs), at the node's tolerance and at a
//     half and a quarter of it;
//   - the build time of the sibling sets made of far leaves alone (what
//     sampling on demand could shorten).
void assessOnDemand() {
    constexpr int kCells = cartographer::kGridSamples, kSide = kCells + 1, kLevels = 13;
    constexpr int kApron = cartographer::kApron2D;
    const WorldPos vp = kFarFieldCamera;
    SurveyorRules rules;
    rules.threeD = false;
    Surveyor sv(kFarFieldSeed);
    const Terrain& t = sv.trees();
    std::map<TerrainNodeId, cartographer::ColumnTop> tops;
    sv.setVisitor([&](TerrainNodeId id, const cartographer::NodeData& d) {
        if (d.top() && d.box().log2Size < cartographer::kRootLog2 && d.top()->top.spacing() > rules.blockSpacingMax)
            tops.insert_or_assign(id, *d.top());
    });
    sv.setRules(rules);
    sv.setViewpoint(vp);
    BuildStats b;
    (void)planAndBuild(sv, &b);

    struct Tri {
        int ax, ay, bx, by, cx, cy;
        int mid() const { return (ax + bx) / 2 + kSide * ((ay + by) / 2); }
        Tri left() const { return {cx, cy, ax, ay, (ax + bx) / 2, (ay + by) / 2}; }
        Tri right() const { return {bx, by, cx, cy, (ax + bx) / 2, (ay + by) / 2}; }
    };
    // Every triangle of the bisection by level, with its parent's index.
    std::vector<std::vector<Tri>> levels(kLevels);
    std::vector<std::vector<int>> parentOf(kLevels);
    levels[0] = {{0, 0, kCells, kCells, kCells, 0}, {kCells, kCells, 0, 0, 0, kCells}};
    parentOf[0] = {-1, -1};
    for (std::size_t l = 1; l < kLevels; ++l)
        for (std::size_t k = 0; k < levels[l - 1].size(); ++k) {
            levels[l].push_back(levels[l - 1][k].left());
            levels[l].push_back(levels[l - 1][k].right());
            parentOf[l].push_back(static_cast<int>(k));
            parentOf[l].push_back(static_cast<int>(k));
        }

    struct Result {
        std::size_t triangles = 0;
        double worst = 0.0;  // the true error over the tolerance, worst node
        std::size_t samples = 0;
    };
    struct Row {
        int nodes = 0, leafSets = 0;
        std::size_t gridSamples = 0;
        Result exact;
        Result classic[3];
    };
    std::map<int, Row> rows;
    const WorldgenTranslation tr(cartographer::terra::palette(), testStates());
    const double scales[3] = {1.0, 0.5, 0.25};

    for (const auto& [id, top] : tops) {
        const TerrainNode& node = t.node(id);
        if (!node.isLeaf() || !node.live) continue;
        const int n = top.top.size()[0];
        auto z = [&](int i, int j) { return static_cast<double>(top.surface[static_cast<std::size_t>(i + kApron + n * (j + kApron))]); };
        const double tol = far_tolerance::forNode(node.box.log2Size, rules.levelRule(), rules.farPixels, rules.blockSpacingMax);
        // The most the grid strays from a triangle, at the samples it covers.
        auto trueError = [&](const Tri& tr3) {
            const double za = z(tr3.ax, tr3.ay), zb = z(tr3.bx, tr3.by), zc = z(tr3.cx, tr3.cy);
            const int area = (tr3.bx - tr3.ax) * (tr3.cy - tr3.ay) - (tr3.by - tr3.ay) * (tr3.cx - tr3.ax);
            double e = 0.0;
            for (int y = std::min({tr3.ay, tr3.by, tr3.cy}); y <= std::max({tr3.ay, tr3.by, tr3.cy}); ++y)
                for (int x = std::min({tr3.ax, tr3.bx, tr3.cx}); x <= std::max({tr3.ax, tr3.bx, tr3.cx}); ++x) {
                    const int wa = (tr3.bx - x) * (tr3.cy - y) - (tr3.by - y) * (tr3.cx - x);
                    const int wb = (tr3.cx - x) * (tr3.ay - y) - (tr3.cy - y) * (tr3.ax - x);
                    const int wc = area - wa - wb;
                    if (area > 0 ? (wa < 0 || wb < 0 || wc < 0) : (wa > 0 || wb > 0 || wc > 0)) continue;
                    e = std::max(e, std::abs(z(x, y) - (wa * za + wb * zb + wc * zc) / area));
                }
            return e;
        };
        // The mesh of a set of split midpoints (closed: a split's parents'
        // splits included): its leaves' count, worst true error, and the
        // samples its vertices and their normals read.
        auto meshOf = [&](const std::vector<char>& split, std::vector<char>& read) {
            std::size_t count = 0;
            double worst = 0.0;
            auto walk = [&](int l, std::size_t k, auto&& self) -> void {
                const Tri& tr3 = levels[static_cast<std::size_t>(l)][k];
                if (l < kLevels - 1 && split[static_cast<std::size_t>(tr3.mid())]) {
                    self(l + 1, 2 * k, self);
                    self(l + 1, 2 * k + 1, self);
                    return;
                }
                ++count;
                worst = std::max(worst, trueError(tr3));
                for (auto [x, y] : {std::pair{tr3.ax, tr3.ay}, std::pair{tr3.bx, tr3.by}, std::pair{tr3.cx, tr3.cy}})
                    for (auto [dx, dy] : {std::pair{0, 0}, std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}})
                        read[static_cast<std::size_t>((x + dx + kApron) + n * (y + dy + kApron))] = 1;
            };
            walk(0, 0, walk);
            walk(0, 1, walk);
            return std::pair{count, worst};
        };
        Row& row = rows[node.box.log2Size];
        ++row.nodes;
        row.gridSamples += static_cast<std::size_t>(n * n);
        {
            const WorldMesh m = meshColumnSurface(node.box, top, tr, testStates(), tol);
            row.exact.triangles += m.surfaceIndices.size() / 3;
        }
        for (int c = 0; c < 3; ++c) {
            const double tc = tol * scales[c];
            std::vector<char> split(static_cast<std::size_t>(kSide * kSide), 0), read(static_cast<std::size_t>(n * n), 0);
            // Top-down: test each reached triangle's midpoint.
            auto test = [&](int l, std::size_t k, auto&& self) -> void {
                if (l >= kLevels - 1) return;
                const Tri& tr3 = levels[static_cast<std::size_t>(l)][k];
                const int m = tr3.mid();
                read[static_cast<std::size_t>((m % kSide + kApron) + n * (m / kSide + kApron))] = 1;
                if (std::abs(z(m % kSide, m / kSide) - 0.5 * (z(tr3.ax, tr3.ay) + z(tr3.bx, tr3.by))) <= tc) return;
                split[static_cast<std::size_t>(m)] = 1;
                self(l + 1, 2 * k, self);
                self(l + 1, 2 * k + 1, self);
            };
            test(0, 0, test);
            test(0, 1, test);
            // Forced splits: a split midpoint needs both triangles sharing
            // its long edge reached, so their parents split; fine to coarse.
            for (std::size_t l = kLevels - 2; l >= 1; --l)
                for (std::size_t k = 0; k < levels[l].size(); ++k)
                    if (split[static_cast<std::size_t>(levels[l][k].mid())])
                        split[static_cast<std::size_t>(levels[l - 1][static_cast<std::size_t>(parentOf[l][k])].mid())] = 1;
            const auto [count, worst] = meshOf(split, read);
            row.classic[c].triangles += count;
            row.classic[c].worst = std::max(row.classic[c].worst, worst / tol);
            for (char r : read) row.classic[c].samples += r ? 1 : 0;
        }
    }
    // Sibling sets whose four nodes are all far leaves.
    for (const auto& [id, top] : tops) {
        const TerrainNode& node = t.node(id);
        if (!node.isLeaf() || !node.live || node.isRoot()) continue;
        const TerrainNode& parent = t.node(node.parent);
        if (parent.children().front() != id) continue;  // once a set
        bool all = true;
        for (TerrainNodeId c : parent.children()) all = all && t.node(c).isLeaf() && tops.count(c) != 0;
        if (all) ++rows[node.box.log2Size].leafSets;
    }

    std::printf("sampling on demand at far-field.json's camera, the 2D alone: %zu far leaves; built in %.0f ms, %d requests\n",
                [&] {
                    std::size_t k = 0;
                    for (const auto& [l, r] : rows) k += static_cast<std::size_t>(r.nodes);
                    return k;
                }(),
                b.milliseconds, b.requests);
    std::printf("  %6s %5s %7s %8s | %9s | %-27s | %-27s | %-27s | %5s %8s\n", "size", "nodes", "grid", "tolerance", "exact tris",
                "classic at 1: tris worst read", "at 1/2: tris worst read", "at 1/4: tris worst read", "sets", "sets ms");
    double setMs = 0.0;
    for (const auto& [log2, r] : rows) {
        // (A root's children come with the root's own request: not counted.)
        const auto it = b.bySize.find(log2 + 1);
        const double msPer = log2 + 1 >= cartographer::kRootLog2 || it == b.bySize.end() || it->second.requests == 0
                                 ? 0.0
                                 : it->second.milliseconds / it->second.requests;
        setMs += msPer * r.leafSets;
        std::printf("  %6lld %5d %7zu %8.2f | %9zu |", static_cast<long long>(std::int64_t{1} << log2), r.nodes, r.gridSamples / static_cast<std::size_t>(r.nodes),
                    far_tolerance::forNode(log2, rules.levelRule(), rules.farPixels, rules.blockSpacingMax), r.exact.triangles);
        for (const Result& c : r.classic)
            std::printf(" %9zu %6.2f %8zu  |", c.triangles, c.worst, c.samples / static_cast<std::size_t>(r.nodes));
        std::printf(" %5d %8.0f\n", r.leafSets, msPer * r.leafSets);
    }
    std::printf("  (grid and read: samples a node; worst: the classic test's worst true error over the tolerance; sets: sibling sets of far leaves alone, their requests' time)\n");
    std::printf("  far-leaf sets' time %.0f ms of %.0f (a root's children not counted: they come with its request)\n", setMs, b.milliseconds);
}

// beacon_tests --time-replan (Release): the in-game view as the camera moves
// in a straight line at a few speeds, 60 frames a second, 4 ms of building a
// frame (app.cpp's budget), meshing included. Per frame that did anything:
// the time in update() (marking out, building, meshing).
void timeReplan() {
    struct Speed {
        const char* name;
        double unitsPerSecond;
    };
    const Speed speeds[] = {{"walking (free fly, 4 u/s)", 4.0}, {"fast (free fly x4, 16 u/s)", 16.0},
                            {"flying (64 u/s)", 64.0}, {"fast flying (256 u/s)", 256.0}};
    const WorldPos start = groundViewpoint("lantern");
    for (const Speed& sp : speeds) {
        Surveyor viewSurveyor("lantern");
        SurveyorDraw& view = viewSurveyor.enableDrawing(registry(), 1);
        WorldPos vp = start;
        (void)view.update(vp);
        const double seconds = 1600.0 / sp.unitsPerSecond < 60.0 ? 1600.0 / sp.unitsPerSecond : 60.0;
        const int frames = static_cast<int>(seconds * 60.0);
        int busy = 0, plans = 0, requests = 0, merges = 0, unsettled = 0;
        std::size_t meshes = 0, retired = 0;
        double total = 0, worst = 0, worstPlan = 0, planMs = 0;
        long lookups = 0, hits = 0;
        std::vector<double> times;
        for (int f = 0; f < frames; ++f) {
            vp.x += sp.unitsPerSecond / 60.0;
            const auto t0 = std::chrono::steady_clock::now();
            (void)view.update(vp, 4.0);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            const SurveyorDraw::Stats& st = view.stats();
            unsettled += view.settled() ? 0 : 1;
            if (!st.planned && st.build.requests == 0) continue;
            if (std::getenv("BEACON_REPLAN_TRACE"))
                std::printf("    frame %d: %s%d requests, %d merges, %zu meshes, %.2f ms (marking out %.2f, building %.2f, meshing %.2f)\n", f,
                            st.planned ? "marked out; " : "", st.build.requests, st.plan.merges, st.items, ms, st.plan.milliseconds,
                            st.build.milliseconds, st.meshMs + st.chunkMeshMs);
            ++busy;
            plans += st.planned ? 1 : 0;
            requests += st.build.requests;
            merges += st.plan.merges;
            meshes += st.items;
            retired += st.retired;
            total += ms;
            worst = std::max(worst, ms);
            if (st.planned) {
                worstPlan = std::max(worstPlan, st.plan.milliseconds);
                planMs += st.plan.milliseconds;
                lookups += st.plan.heightLookups;
                hits += st.plan.heightHits;
            }
            times.push_back(ms);
        }
        std::sort(times.begin(), times.end());
        const double median = times.empty() ? 0.0 : times[times.size() / 2];
        std::printf("%s, %.0f units in %.0f s (%d frames):\n", sp.name, sp.unitsPerSecond * seconds, seconds, frames);
        std::printf("  %d frames busy (%d marked out; %d frames with work left), %d requests, %d merges, %zu meshes made, %zu retired\n",
                    busy, plans, unsettled, requests, merges, meshes, retired);
        std::printf("  update(): median %.2f ms, worst %.2f ms, mean over all frames %.3f ms; marking out at worst %.2f ms\n", median,
                    worst, total / frames, worstPlan);
        std::printf("  marking out: %.2f ms a plan on average; height lookups %ld, %ld from the cache (%.1f%%)\n", plans > 0 ? planMs / plans : 0.0,
                    lookups, hits, lookups > 0 ? 100.0 * static_cast<double>(hits) / static_cast<double>(lookups) : 0.0);
    }
}

// beacon_tests --time-swaps [h] (Release; v0.2.16 step a): mesh swapping
// from motion. At ground-3d.json's camera and seed, the view built
// and settled, then walked back and forth along x at 4 units a second,
// each trip of `span` units out and back, settling at each end; the
// meshes made and retired per round trip after the first (a viewer who
// keeps crossing the same boundaries), for spans either side of the
// replanning distance. With h ≥ 0, SurveyorRules::hysteresis is set to it.
void timeSwaps(double hysteresis) {
    const WorldPos start = kGround3dCamera;
    for (const double span : {24.0, 48.0, 96.0, 192.0}) {
        SurveyorRules rules;
        if (hysteresis >= 0.0) rules.hysteresis = hysteresis;
        Surveyor viewSurveyor(kGround3dSeed, rules);
        SurveyorDraw& view = viewSurveyor.enableDrawing(registry(), 1);
        WorldPos vp = start;
        std::size_t made = 0, retired = 0;
        int merges = 0, splits = 0;
        bool counting = false;
        const auto step = [&] {
            (void)view.update(vp);
            if (!counting) return;
            made += view.stats().items;
            retired += view.stats().retired;
            merges += view.stats().plan.merges;
            splits += view.stats().plan.childrenAdded;
        };
        const auto settle = [&] {
            for (int i = 0; i < 400 && !view.settled(); ++i) step();
        };
        step();
        settle();
        constexpr int kTrips = 6;
        for (int trip = 0; trip < kTrips; ++trip) {
            for (int dir : {+1, -1}) {
                const int frames = static_cast<int>(span / 4.0 * 60.0);
                counting = trip > 0;
                for (int f = 0; f < frames; ++f) {
                    vp.x += dir * 4.0 / 60.0;
                    step();
                }
                settle();
            }
        }
        const double n = kTrips - 1;
        const std::size_t nodes = view.terrain().liveNodes();
        std::printf("span %5.0f: per round trip %6.1f meshes made, %6.1f retired; %5.1f merges, %5.1f splits; at the end %zu nodes, %.0f KiB\n",
                    span, static_cast<double>(made) / n, static_cast<double>(retired) / n, merges / n, splits / n, nodes,
                    static_cast<double>(view.terrain().bytes()) / 1024.0);
    }
}

// beacon_tests --time-draw-pass (Release; v0.2.16 step b3): the draw pass
// at ground-3d.json's camera and seed, settled with everything
// installed, then standing still and walking at 4 units a second (an
// update and every upload installed each frame): drawFlags (the kept
// state) against drawFlagsFull (the state worked out every frame, as
// before b3), in microseconds a frame.
void timeDrawPass() {
    const WorldPos start = kGround3dCamera;
    Surveyor viewSurveyor(kGround3dSeed);
    SurveyorDraw& view = viewSurveyor.enableDrawing(registry(), 1);
    std::map<std::uint32_t, std::uint64_t> installed;
    const SurveyorDraw::Installed inst = [&](std::uint32_t item) {
        const auto it = installed.find(item);
        return it == installed.end() ? std::uint64_t{0} : it->second;
    };
    WorldPos vp = start;
    auto step = [&] {
        for (const SurveyorDraw::Upload& u : view.update(vp)) installed[u.item] = std::max(installed[u.item], u.version);
    };
    for (int i = 0; i < 4000; ++i) {
        step();
        if (view.settled()) break;
    }
    (void)view.drawFlags(inst);
    std::vector<TerrainNodeId> drawn;
    (void)view.drawFlagsFull(inst, &drawn);
    std::size_t items = 0;
    for (TerrainNodeId id : drawn) items += view.itemsOf(id).size();
    auto time = [&](const char* what, bool walking, bool full) {
        double total = 0.0, worst = 0.0;
        constexpr int kFrames = 600;
        for (int f = 0; f < kFrames; ++f) {
            if (walking) {
                vp.x += 4.0 / 60.0;
                step();
            }
            const auto t0 = std::chrono::steady_clock::now();
            if (full) (void)view.drawFlagsFull(inst);
            else (void)view.drawFlags(inst);
            const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
            total += us;
            worst = std::max(worst, us);
        }
        std::printf("  %-34s mean %8.1f us, worst %8.1f us\n", what, total / kFrames, worst);
    };
    std::printf("draw pass at ground-3d.json's camera: %zu nodes drawn, %zu items\n", drawn.size(), items);
    time("standing, worked out every frame", false, true);
    time("standing, kept", false, false);
    time("walking, worked out every frame", true, true);
    time("walking, kept", true, false);
}

// beacon_tests --time-held (Release; v0.2.16 b4): what holding costs in
// mesh bytes (as the mesh pool stores them: 8 a quad, a far surface's
// vertices 8, indices 2, appearances 4). At ground-3d.json's camera and
// seed, settled, then walked 300 units at 8 a second, every upload
// installed each frame, the draw pass each frame. Per frame: the bytes of
// every live item, of those drawn, and of the meshes that only exist because of a swap
// in progress (a split node still holding its own, and retiring nodes
// still drawn); the standing figures, and the walk's peaks.
void timeHeld() {
    const WorldPos start = kGround3dCamera;
    Surveyor viewSurveyor(kGround3dSeed);
    SurveyorDraw& view = viewSurveyor.enableDrawing(registry(), 1);
    std::map<std::uint32_t, std::uint64_t> installed;
    std::map<std::uint32_t, std::size_t> bytes;  // each item's latest mesh
    const SurveyorDraw::Installed inst = [&](std::uint32_t item) {
        const auto it = installed.find(item);
        return it == installed.end() ? std::uint64_t{0} : it->second;
    };
    WorldPos vp = start;
    std::vector<TerrainNodeId> drawn;
    auto frame = [&] {
        for (const SurveyorDraw::Upload& u : view.update(vp)) {
            installed[u.item] = std::max(installed[u.item], u.version);
            const WorldMesh& m = u.mesh;
            bytes[u.item] = 8 * (m.quads.size() + m.translucentQuads.size() + m.cutoutQuads.size()) + 8 * m.surfaceVertices.size() +
                            2 * m.surfaceIndices.size() + 4 * m.surfaceAppearances.size();
        }
        (void)view.drawFlags(inst, &drawn);
    };
    struct Tally {
        double all = 0, drawn = 0, swapping = 0;
    };
    auto tally = [&] {
        Tally t;
        const Terrain& tr = view.terrain();
        const std::set<TerrainNodeId> on(drawn.begin(), drawn.end());
        auto sizeOfItems = [&](TerrainNodeId id) {
            double b = 0;
            for (std::uint32_t item : view.itemsOf(id)) b += static_cast<double>(bytes[item]);
            return b;
        };
        auto walk = [&](const auto& roots) {  // either tree's roots
            std::vector<TerrainNodeId> stack(roots.begin(), roots.end());
            while (!stack.empty()) {
                const TerrainNodeId id = stack.back();
                stack.pop_back();
                const TerrainNode& n = tr.node(id);
                const double b = sizeOfItems(id);
                t.all += b;
                if (on.count(id)) t.drawn += b;
                if (n.box.kind == NodeKind::Cube && ((!n.isLeaf() && b > 0) || (n.detail() == Detail::None && on.count(id)))) t.swapping += b;
                if (!n.isLeaf())
                    for (TerrainNodeId c : n.children()) stack.push_back(c);
            }
        };
        walk(tr.columns().roots());
        walk(tr.cubes().roots());
        return t;
    };
    for (int i = 0; i < 4000; ++i) {
        frame();
        if (view.settled()) break;
    }
    for (int i = 0; i < 8; ++i) frame();
    const Tally still = tally();
    const auto kib = [](double b) { return b / 1024.0; };
    std::printf("held meshes at ground-3d.json's camera (KiB): all %.0f, drawn %.0f, a swap's %.0f\n", kib(still.all), kib(still.drawn),
                kib(still.swapping));
    Tally peak;
    int swapFrames = 0;
    for (int f = 0; f < 2250; ++f) {
        vp.x += 8.0 / 60.0;
        frame();
        const Tally t = tally();
        peak.all = std::max(peak.all, t.all);
        peak.drawn = std::max(peak.drawn, t.drawn);
        peak.swapping = std::max(peak.swapping, t.swapping);
        swapFrames += t.swapping > 0 ? 1 : 0;
    }
    std::printf("walking 300 units, peaks (KiB): all %.0f, drawn %.0f, a swap's %.0f (%d of 2250 frames with a swap in progress)\n",
                kib(peak.all), kib(peak.drawn), kib(peak.swapping), swapFrames);
}

// How each made chunk's four sides meet the chunk column beside it: its
// highest made chunk at the same height, higher, lower, or no chunk there.
// A measurement for the seams.
void seamReport(const Terrain& t) {
    std::map<std::pair<std::int64_t, std::int64_t>, std::set<std::int64_t>> chunkZ;
    for (const auto& [id, under] : chunkLeaves(t))
        if (t.node(id).classified()) chunkZ[{t.node(id).box.min.x, t.node(id).box.min.y}].insert(t.node(id).box.min.z);
    int same = 0, higher = 0, lower = 0, none = 0;
    for (const auto& [xy, zs] : chunkZ)
        for (const std::int64_t z : zs)
            for (const auto& [dx, dy] : {std::pair{kChunk, std::int64_t{0}}, {-kChunk, 0}, {0, kChunk}, {0, -kChunk}}) {
                const auto it = chunkZ.find({xy.first + dx, xy.second + dy});
                if (it == chunkZ.end()) ++none;
                else if (it->second.count(z)) ++same;
                else (*it->second.rbegin() > z ? higher : lower)++;
            }
    std::printf("  chunk sides: %d beside a chunk at the same height, %d beside a higher column, %d beside a lower one, %d beside none\n",
                same, higher, lower, none);
}

// beacon_tests --time-3d (Release): the view's trees at far-field.json's
// spot, marked out and built in full, nothing meshed: requests by size,
// chunks made, and the data kept while building at most.
void time3D() {
    struct Spot {
        const char* name;
        const char* seed;
        WorldPos at;
    };
    const Spot spots[] = {{"far-field.json's camera", kFarFieldSeed, kFarFieldCamera},
                          {"ground-3d.json's camera", kGround3dSeed, kGround3dCamera},
                          {"mountains.json's camera", kMountainsSeed, kMountainsCamera}};
    for (const Spot& sp : spots) {
        Surveyor s(sp.seed);
        const Terrain& t = s.trees();

        s.setViewpoint(sp.at);
        const PlanStats st = s.plan();
        const BuildStats b2 = s.build(std::numeric_limits<double>::infinity(), 0.0);
        const BuildStats b3 = s.build();
        int made = 0;
        checkOctree(t, &made);
        std::printf("%s (%.0f, %.0f, %.0f):\n", sp.name, sp.at.x, sp.at.y, sp.at.z);
        std::printf("  marked out in %.2f ms: %d column nodes, %d cube nodes in %zu cube roots\n", st.milliseconds,
                    nodeCount(t, NodeKind::Column), nodeCount(t, NodeKind::Cube), t.cubes().roots().size());
        std::printf("  2D: %.0f ms in %d requests; 3D: %.0f ms in %d requests, %d chunks made\n", b2.milliseconds, b2.requests,
                    b3.milliseconds, b3.requests, made);
        std::printf("  tree %.1f KiB\n", static_cast<double>(t.bytes()) / 1024.0);
        std::printf("  node size  requests  ms/request\n");
        for (auto it = b3.bySize.rbegin(); it != b3.bySize.rend(); ++it)
            std::printf("  %9lld  %8d  %10.2f\n", static_cast<long long>(std::int64_t{1} << it->first), it->second.requests,
                        it->second.requests ? it->second.milliseconds / it->second.requests : 0.0);
        seamReport(t);
    }
    // Per rung (v0.2.14 step b): the nearest coarse leaves of each, made
    // directly (not yet by the build: step c), with their requests, time
    // and quads.
    {
        const WorldPos vp = kFarFieldCamera;
        Surveyor viewSurveyor(kFarFieldSeed);
        SurveyorDraw& view = viewSurveyor.enableDrawing(registry(), 1);
        (void)view.update(vp);
        const auto leaves = coarseLeaves(view.terrain(), vp, 16);
        std::printf("coarse rungs at far-field.json's camera (the 16 nearest leaves of each, made directly):\n");
        std::printf("  rung    leaves made  requests  ms     ms/leaf  quads    quads/leaf\n");
        const char* names[] = {"2-unit", "4-unit", "8-unit"};
        for (std::size_t r = 0; r < 3; ++r) {
            int requests = 0, made = 0;
            double ms = 0;
            std::size_t quads = 0;
            for (TerrainNodeId id : leaves[r]) {
                for (const SurveyorDraw::Upload& u : view.makeLeaf(id)) quads += u.mesh.quads.size() + u.mesh.translucentQuads.size();
                requests += view.stats().build.requests;
                ms += view.stats().build.milliseconds;
                made += view.terrain().node(id).classified() && !view.itemsOf(id).empty();
            }
            std::printf("  %-7s %2zu (%2d drawn)  %8d  %6.0f  %7.1f  %7zu  %10.0f\n", names[r], leaves[r].size(), made, requests, ms,
                        made ? ms / made : 0.0, quads, made ? static_cast<double>(quads) / made : 0.0);
        }
    }
}

// The standing height (SurveyorDraw::standingHeight: the ground, or the
// sea's top) at each point, a line each: for placing scenario cameras.
void printStandingHeights(const std::string& seed, const std::vector<std::pair<double, double>>& points) {
    Surveyor viewSurveyor(seed);
    SurveyorDraw& view = viewSurveyor.enableDrawing(registry(), 1);
    for (const auto& [x, y] : points) std::printf("%.1f %.1f %.1f\n", x, y, view.standingHeight(x, y));
}

// beacon_tests --diag-3d (Release): the view's trees at far-field.json's and
// ground-3d.json's cameras, built in full, the chunks read back: per made
// chunk, its cell columns with nothing but air or water (the surface below
// it), and its mean top against the 2D's over the same chunk column.
void diag3D() {
    for (const auto& [seed, vp] : {std::pair<const char*, WorldPos>{kFarFieldSeed, kFarFieldCamera},
                                   std::pair<const char*, WorldPos>{kGround3dSeed, kGround3dCamera}}) {
        Surveyor s(seed);
        const Terrain& t = s.trees();
        struct Chunk3 {
            NodeBox box;
            int below = 0;
            double meanTop = 0;
            int withSurface = 0;
        };
        std::map<TerrainNodeId, Chunk3> chunks;
        s.setVisitor([&](TerrainNodeId id, const cartographer::NodeData& d) {
            const auto* b = d.brick();
            if (!b || d.box().log2Size != cartographer::kChunkLog2) return;
            Chunk3 c{d.box()};
            double sum = 0;
            for (int j = 0; j < 64; ++j)
                for (int i = 0; i < 64; ++i) {
                    int top = -1;
                    for (int k = 63; k >= 0 && top < 0; --k) {
                        const auto m = b->at(static_cast<std::uint32_t>(brickCellIndex(i, j, k)));
                        if (m != cartographer::kWorldgenAir && !cartographer::terra::isWater(m)) top = k;
                    }
                    if (top < 0) ++c.below;
                    else {
                        sum += static_cast<double>(d.box().min.z + top + 1);
                        ++c.withSurface;
                    }
                }
            c.meanTop = c.withSurface ? sum / c.withSurface : 0;
            chunks[id] = c;
        });

        s.setViewpoint(vp);
        BuildStats b;
        (void)planAndBuild(s, &b);
        std::printf("camera (%.0f, %.0f, %.0f): %zu chunks made\n", vp.x, vp.y, vp.z, chunks.size());
        // Per chunk column: cell columns with no surface in any made chunk of it.
        std::map<std::pair<std::int64_t, std::int64_t>, std::vector<const Chunk3*>> byColumn;
        for (const auto& [id, c] : chunks)
            if (t.node(id).live && t.node(id).classified() && t.node(id).box == c.box) byColumn[{c.box.min.x, c.box.min.y}].push_back(&c);
        int columns = 0, chunksLive = 0;
        for (const auto& [xy, cs] : byColumn) {
            ++columns;
            chunksLive += static_cast<int>(cs.size());
        }
        std::printf("  %d chunk columns with chunks, %d chunks (%.2f a column)\n", columns, chunksLive,
                    columns ? static_cast<double>(chunksLive) / columns : 0.0);
        std::printf("  chunk (x, y, z)          dist  cells open  3D mean top  2D top (node size)\n");
        for (const auto& [xy, cs] : byColumn)
            for (const Chunk3* c : cs) {
                const TerrainNodeId leaf = columnLeafAt(t, static_cast<double>(c->box.min.x) + 32.0, static_cast<double>(c->box.min.y) + 32.0);
                const TerrainNode& cn = t.node(leaf);
                const double dist = std::hypot(static_cast<double>(c->box.min.x + 32) - vp.x, static_cast<double>(c->box.min.y + 32) - vp.y);
                std::printf("  (%6lld, %6lld, %4lld)  %5.0f  %10d  %11.1f  %6.0f..%-6.0f (%d)\n", static_cast<long long>(c->box.min.x),
                            static_cast<long long>(c->box.min.y), static_cast<long long>(c->box.min.z), dist, c->below, c->meanTop,
                            cn.surface().low, cn.surface().high, 1 << cn.box.log2Size);
            }
    }
}
