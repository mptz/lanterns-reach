// The Surveyor's builder (src/terrain_build.h; attic/surveyor-overhaul.md
// stage 4b): moved from the trees with the goal actors and the wants'
// policy.
#include "terrain_build.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cmath>
#include <limits>
#include <thread>

#include "fatal.h"
#include "occupancy.h"
#include "profiling.h"
#include "dispenser_frame.h"
#include "dispenser_lifecycle.h"
#include "surveyor_draw.h"
#include "worker_marker.h"
#include "terrain_source.h"

using namespace cartographer;

namespace {

std::int64_t sizeOf(const NodeBox& b) { return std::int64_t{1} << b.log2Size; }

bool footprintContains(const NodeBox& outer, const NodeBox& inner) {
    const std::int64_t s = sizeOf(outer);
    return inner.min.x >= outer.min.x && inner.min.x < outer.min.x + s && inner.min.y >= outer.min.y &&
           inner.min.y < outer.min.y + s;
}

// A cube inside another (by its minimum corner: both aligned, the inner no larger).
bool cubeContains(const NodeBox& outer, const NodeBox& inner) {
    const std::int64_t s = sizeOf(outer);
    return footprintContains(outer, inner) && inner.min.z >= outer.min.z && inner.min.z < outer.min.z + s;
}

double boxDistance(const WorldPos& p, const NodeBox& b, bool flat) {
    const double s = static_cast<double>(sizeOf(b));
    const double x0 = static_cast<double>(b.min.x), y0 = static_cast<double>(b.min.y), z0 = static_cast<double>(b.min.z);
    const double dx = std::max({x0 - p.x, 0.0, p.x - x0 - s});
    const double dy = std::max({y0 - p.y, 0.0, p.y - y0 - s});
    const double dz = flat ? 0.0 : std::max({z0 - p.z, 0.0, p.z - z0 - s});
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// One request's cost, by its node's kind and size: the time it took, or a
// fixed cost (a run on a fixed clock, TerrainBuilder::setFixedRequestMs).
void countRequest(BuildStats& stats, const NodeBox& box, double ms) {
    stats.milliseconds += ms;
    stats.bySize[box.log2Size].requests++;
    stats.bySize[box.log2Size].milliseconds += ms;
    ++stats.requests;
    (box.kind == NodeKind::Column ? stats.columnRequests : stats.cubeRequests)++;
}

}  // namespace

std::vector<std::string> TerrainBuilder::validate() const {
    std::vector<std::string> out;
    // The goal actors' marks and list (v0.2.21 b): every list entry is a
    // registered goal actor not withdrawn, and the mark on its target if
    // the target is alive; every mark names an entry of the list for its
    // target; at most one mark per target (by construction: one field).
    {
        std::set<std::pair<std::uint32_t, std::uint32_t>> listed;
        for (SlabHandle h : outstanding_) {
            if (!requestGoals_.alive(h)) {
                out.emplace_back("in flight: an entry naming a freed goal actor");
                continue;
            }
            const TerrainRequest& g = requestGoals_.get(h);
            listed.insert({h.index, h.generation});
            if (g.withdrawn() || g.state() == GoalState::Unregistered) out.emplace_back("in flight: an entry withdrawn or unregistered");
            if (g.state() == GoalState::Completed || g.state() == GoalState::Abandoned) continue;
            // Each node it makes, alive, carries its mark (one gone, or
            // reset by a merge, the entry is withdrawn at the next pass).
            const std::vector<NodeRef> targets = g.kind == TerrainRequest::Kind::Children ? g.made : std::vector<NodeRef>{g.target};
            for (const NodeRef& r : targets)
                if (t_.alive(r) && !(t_.node(r.id).inFlight == h)) out.emplace_back("in flight: a node its entry makes without its mark");
        }
        // Every mark names an entry of the list that makes that node.
        for (std::uint32_t i = 0; i < t_.nodeSlots(); ++i) {
            const SlabHandle h = t_.node(i).inFlight;
            if (!h.valid()) continue;
            if (!t_.node(i).live) {
                out.emplace_back("in flight: a freed node with a mark");
                continue;
            }
            if (!listed.count({h.index, h.generation})) {
                out.emplace_back("in flight: a mark not in the list");
                continue;
            }
            const TerrainRequest& g = requestGoals_.get(h);
            bool names = g.kind != TerrainRequest::Kind::Children && g.target.id == i;
            for (const NodeRef& r : g.made) names = names || (r.id == i && t_.alive(r));
            if (!names) out.emplace_back("in flight: a mark naming a goal actor that doesn't make the node");
        }
    }
    // The goal source's counts by state (v0.2.25 a) against the lists: those
    // registered and not yet freed, summed; Pending and Running only in
    // flight; Completed and Abandoned also retired, awaiting their grace
    // period, so at least as many as listed.
    // The lists read and the counts taken under GoalSource's mutex, so
    // free-running workers' transitions can't fall between (v0.2.31).
    {
        std::array<std::size_t, 5> listed{};
        const GoalSource::Counts c = goals_.countsWith([&] {
            for (const std::vector<SlabHandle>* list : {&outstanding_, &finished_})
                for (SlabHandle h : *list)
                    if (requestGoals_.alive(h)) ++listed[static_cast<std::size_t>(requestGoals_.get(h).state())];
        });
        const auto count = [&](GoalState s) { return c.byState[static_cast<std::size_t>(s)]; };
        std::size_t sum = 0;
        for (GoalState s : {GoalState::Pending, GoalState::Running, GoalState::Completed, GoalState::Abandoned}) sum += count(s);
        if (sum != c.registered) out.emplace_back("goal counts: by state, not summing to those registered");
        for (GoalState s : {GoalState::Pending, GoalState::Running})
            if (count(s) != listed[static_cast<std::size_t>(s)]) out.emplace_back(std::string("goal counts: ") + goalStateName(s) + " not as listed");
        for (GoalState s : {GoalState::Completed, GoalState::Abandoned})
            if (count(s) < listed[static_cast<std::size_t>(s)]) out.emplace_back(std::string("goal counts: fewer ") + goalStateName(s) + " than listed");
        if (c.runnable > count(GoalState::Pending)) out.emplace_back("goal counts: more runnable than pending");
    }
    return out;
}

void TerrainBuilder::useDispenser(DispenserNode parent) {
    FATAL_UNLESS(!dispenser_, "the build's source registered twice");
    goals_.registerWith(parent);
    dispenser_ = true;
}

TerrainBuilder::~TerrainBuilder() {
    if (dispenser_) goals_.deregister();
    // Its cleanups retired and not yet run free into its slab: run first
    // (nothing of its source is in flight now; two attempts normally).
    ClientTurn turn;
    for (int i = 0; i < 8 && goals_.retiredOut() > 0; ++i) {
        dispenser::reclaim();
        (void)goals_.freeReturned(turn);  // handed back once past their grace period: freed here (v0.2.31)
    }
    FATAL_UNLESS(goals_.retiredOut() == 0, "the build destroyed with its goal actors' cleanups still pending");
    // The goal actors still out, withdrawn and freed (each exactly once).
    std::vector<GoalActor*> all;
    for (SlabHandle h : outstanding_) all.push_back(&requestGoals_.get(h));
    for (SlabHandle h : finished_) all.push_back(&requestGoals_.get(h));
    for (GoalActor* g : all)
        if (!g->withdrawn()) goals_.withdraw(turn, *g);
    GoalCleanup cleanup(goals_, [this](GoalActor& g) { requestGoals_.free(static_cast<TerrainRequest&>(g).self); }, /*now=*/true);
    for (GoalActor* g : all) cleanup.add(*g);
}

std::string TerrainRequest::describe() const {
    const char* k = kind == Kind::Root ? "root" : kind == Kind::Mesh ? "mesh" : "children";
    return std::string("terrain ") + k + " " + std::to_string(q.box.min.x) + " " + std::to_string(q.box.min.y) + " " +
           std::to_string(q.box.min.z) + " 2^" + std::to_string(q.box.log2Size);
}

void TerrainRequest::runTurn(GoalTurn&) {
    // Generation and the pure half of meshing: nothing of the tree is read.
    const auto t0 = std::chrono::steady_clock::now();
    data = builder->source_.generate(q).release();
    FATAL_UNLESS(data.size() == atRung.size(), "a request's result not the nodes it was registered for");
    for (std::size_t k = 0; k < data.size(); ++k) {
        const NodeData& d = data[k];
        meshes.push_back(meshInputs ? meshTerrainNode(d, atRung[k], *meshInputs) : NodeMeshes{});
        // A draw node's occupancy, for the sweep (octree step 6d).
        occupancy.push_back(d.box().kind == NodeKind::Cube && atRung[k] && d.brick()
                                ? std::make_shared<const occupancy::Grid>(occupancy::build(*d.brick()))
                                : nullptr);
    }
    ms = builder->fixedRequestMs_ ? *builder->fixedRequestMs_
                                  : std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    ran = true;
}

bool TerrainBuilder::sweepOnlyWant(TerrainNodeId id, const std::set<Key>& swapping) const {
    if (t_.node(id).eager()) return false;
    const TerrainWant* w = t_.wantAt(id);
    return w && w->why == Why::Sweep && !swapping.count(key(t_.node(id).box));
}

bool TerrainBuilder::idle() const {
    // Exact, not cached (stage 3f, in place of idle_): nothing in flight,
    // wants resolved, and nothing the build would register: no 2D candidate,
    // no 3D one. The sweep's work doesn't count (v0.2.35): it is background,
    // fed by rays every frame, so it never ends; the plan's being done is.
    if (t_.requestsStale() || !t_.orphanWants().empty()) return false;
    for (SlabHandle h : outstanding_)
        if (!requestGoals_.get(h).sweep) return false;
    if (!candidates2D().empty()) return false;
    const Candidates3D c = candidates3D();
    for (TerrainNodeId id : c.wanted)
        if (!sweepOnlyWant(id, c.swapping)) return false;
    return true;
}

void TerrainBuilder::resolveRequests() {
    t_.clearRequestsStale();
    // Every want, by the box of the node that held it, in that order (as the
    // table was), placed on the node the plan now has at its point.
    std::map<Key, TerrainWant> all = t_.takeOrphanWants();
    const std::vector<TerrainNodeId> holders = t_.indexed(TreeIndex::Wanted);
    for (TerrainNodeId id : holders) {
        all.emplace(key(t_.node(id).box), *t_.wantAt(id));
        t_.setWant(id, std::nullopt);
    }
    for (const auto& [k, r] : all) {
        const PlannedAt p = t_.cubes().plannedAt(r.point[0], r.point[1], r.point[2]);
        if (p.answer != PlannedAnswer::Pending) continue;  // made since, or the plan no longer wants it
        TerrainWant* held = t_.wantFor(p.node);
        if (!held) {
            t_.setWant(p.node, r);
            continue;
        }
        // Two wants for the node the plan now has: the stronger reason, the later renewal.
        TerrainWant& m = *held;
        if (m.why == Why::Sweep && r.why != Why::Sweep) m.why = r.why;
        m.seen = std::max(m.seen, r.seen);
        m.first = std::min(m.first, r.first);
    }
}

bool TerrainBuilder::request(std::int64_t x, std::int64_t y, std::int64_t z, Why why, double now) {
    const PlannedAt p = t_.cubes().plannedAt(x, y, z);
    if (p.answer != PlannedAnswer::Pending) return false;
    if (TerrainWant* w = t_.wantFor(p.node)) {
        w->seen = now;
        if (w->why == Why::Sweep && why != Why::Sweep) w->why = why;  // a signal wants it too: its priority
        return true;
    }
    if (t_.requestCount() >= kMaxRequests) return false;
    if (why == Why::Sweep) {
        std::size_t sweeping = 0;
        for (TerrainNodeId id : t_.indexed(TreeIndex::Wanted)) sweeping += t_.wantAt(id)->why == Why::Sweep ? 1 : 0;
        for (const auto& [k2, r] : t_.orphanWants()) sweeping += r.why == Why::Sweep ? 1 : 0;
        if (sweeping >= maxSweepRequests()) return false;
    }
    t_.setWant(p.node, TerrainWant{why, now, {x, y, z}});
    return true;
}

void TerrainBuilder::expireRequests(double now) {
    const std::vector<TerrainNodeId> holders = t_.indexed(TreeIndex::Wanted);
    for (TerrainNodeId id : holders)
        if (now - t_.wantAt(id)->seen > kRequestExpiry) t_.setWant(id, std::nullopt);
    t_.dropOrphanWantsIf([&](const Key&, const TerrainWant& w) { return now - w.seen > kRequestExpiry; });
}

bool TerrainBuilder::childrenCurrent(const TerrainRequest& g) const {
    if (!t_.alive(g.target) || t_.node(g.target.id).isLeaf()) return false;
    for (const NodeRef& r : g.made)
        if (!t_.alive(r) || !(t_.node(r.id).inFlight == g.self)) return false;
    return true;
}

SlabHandle TerrainBuilder::makerOf(TerrainNodeId id) const { return t_.node(id).inFlight; }

SlabHandle TerrainBuilder::registerRequest(TerrainRequest::Kind kind, TerrainNodeId target, SlabHandle dep, GoalPriority rank,
                                    const NodeBox& rankBox, const std::function<void(TerrainRequest&)>& fill) {
    const SlabHandle h = requestGoals_.emplace();
    TerrainRequest& g = requestGoals_.get(h);
    g.self = h;
    g.builder = this;
    g.kind = kind;
    g.target = t_.ref(target);
    g.sweep = sweepStep_;
    g.sweepChain = sweepStep_ ? sweepChain_ : 0;
    g.rankBox = rankBox;
    if (draw_) g.meshInputs.emplace(draw_->meshInputs());
    // Everything its turn reads set before it is registered: from then a
    // free-running worker may pull it (v0.2.31).
    fill(g);
    ClientTurn turn;
    GoalActor* deps[] = {dep.valid() ? &requestGoals_.get(dep) : nullptr};
    goals_.registerGoal(turn, g, std::span<GoalActor* const>(deps, dep.valid() ? 1 : 0), rank);
    outstanding_.push_back(h);
    return h;
}

SlabHandle TerrainBuilder::registerRoot(TerrainNodeId id, SlabHandle dep, GoalPriority rank, const NodeBox& rankBox) {
    const TerrainNode& n = t_.node(id);
    FATAL_UNLESS(n.isRoot() && !n.classified() && !n.inFlight.valid(), "a root registered made, or twice");
    // Every column request is the 2D's, whatever it leads to.
    if (n.box.kind == NodeKind::Column) rank = Rank::k2D;
    const SlabHandle h = registerRequest(TerrainRequest::Kind::Root, id, dep, rank, n.box.kind == NodeKind::Column ? n.box : rankBox,
                                         [&](TerrainRequest& g) {
                                             g.q = Request{Dimension::Terra, n.box};
                                             // A root drawn whole (unsplit, at its rung's size: octree,
                                             // unified nodes) is meshed from its own Brick, so the
                                             // request builds one.
                                             if (n.box.kind == NodeKind::Cube) g.q.coarseBricks = n.isLeaf() && isCoarse(n.detail());
                                             g.atRung = {n.atRungSize()};
                                         });
    t_.setMark(id, h);
    return h;
}

SlabHandle TerrainBuilder::registerMesh(TerrainNodeId id, GoalPriority rank) {
    const TerrainNode& n = t_.node(id);
    FATAL_UNLESS(n.classified() && n.atRungSize() && !n.meshed() && !n.inFlight.valid(),
                 "meshing a node not classified at its rung's size, meshed, or already in flight");
    const SlabHandle h = registerRequest(TerrainRequest::Kind::Mesh, id, {}, rank, n.box, [&](TerrainRequest& g) {
        g.q = Request{Dimension::Terra, n.box, Produce::Node};
        g.q.coarseBricks = isCoarse(n.detail());
        g.atRung = {true};
    });
    t_.setMark(id, h);
    return h;
}

SlabHandle TerrainBuilder::registerChildren(TerrainNodeId id, std::uint32_t mask, SlabHandle dep, GoalPriority rank,
                                     const NodeBox& rankBox) {
    const TerrainNode& n = t_.node(id);
    FATAL_UNLESS((n.classified() ? !n.certain() : dep.valid()) && !n.isLeaf(),
                 "making the children of a node not made (or being made), certain or without them");
    if (n.box.kind == NodeKind::Column) rank = Rank::k2D;
    std::vector<NodeRef> made;
    const SlabHandle h = registerRequest(TerrainRequest::Kind::Children, id, dep, rank, rankBox, [&](TerrainRequest& g) {
        g.q = Request{Dimension::Terra, n.box, Produce::Children};
        g.q.childMask = mask;
        g.mask = mask;
        // Coarse Bricks when a child being made is a coarse leaf (v0.2.14
        // step b). The request then builds them for every child above chunk
        // size it makes, so an inner sibling may get one it doesn't need.
        const ChildIds& kids = n.children();
        for (std::size_t k = 0; k < kids.size(); ++k) {
            if (mask && !(mask & (1u << k))) continue;
            const TerrainNode& c = t_.node(kids[k]);
            FATAL_UNLESS(!c.inFlight.valid(), "a child registered while another goal actor makes it");
            if (c.isLeaf() && isCoarse(c.detail())) g.q.coarseBricks = true;
            g.atRung.push_back(c.atRungSize());
            g.made.push_back(t_.ref(kids[k]));
        }
        made = g.made;
    });
    for (const NodeRef& r : made) t_.setMark(r.id, h);
    return h;
}

double TerrainBuilder::rankCost(const TerrainRequest& g) const {
    return boxDistance(rankFocus_, g.rankBox, g.rankBox.kind == NodeKind::Column);
}

bool TerrainBuilder::runOne(BuildStats& stats, bool cube) {
    // Ranked against the focus as it is now (v0.2.22 a): the class, then
    // the nearest; cube requests only while the 3D's share allows.
    const auto allowed = [cube](const GoalActor& x) {
        return cube || static_cast<const TerrainRequest&>(x).q.box.kind == NodeKind::Column;
    };
    lastRunSweep_ = false;
    GoalActor* a = nullptr;
    if (dispenser_) {
        // Through the Dispenser (v0.2.23 b): it pulls the best runnable goal
        // actor the budget allows, as the source ranks them, and runs its turn.
        const std::optional<dispenser::Ran> ran = dispenser::runOne(Budget{allowed});
        if (!ran) return false;
        a = ran->goal;
    } else {
        // The inline executor (tests): the same pull and turn, here.
        a = randomOrder_ ? goals_.pullRandom(*randomOrder_, allowed)
                         : goals_.pull([this](const GoalActor& x) { return rankCost(static_cast<const TerrainRequest&>(x)); }, allowed);
        if (!a) return false;
        const worker::Turn turn;  // the marker, as the Dispenser sets it (v0.2.23 d)
        goals_.run(*a);
    }
    TerrainRequest& g = static_cast<TerrainRequest&>(*a);
    countRequest(stats, g.q.box, g.ms);
    lastRunSweep_ = g.sweep;
    lastRunCube_ = g.q.box.kind == NodeKind::Cube;
    return true;
}

void TerrainBuilder::unmark(const TerrainRequest& g) {
    const std::vector<NodeRef> targets = g.kind == TerrainRequest::Kind::Children ? g.made : std::vector<NodeRef>{g.target};
    for (const NodeRef& r : targets)
        if (r.id < t_.nodeSlots() && t_.node(r.id).inFlight == g.self) t_.setMark(r.id, {});
}

bool TerrainBuilder::freeRunning() const { return dispenser_ && dispenser::freeRunning(); }

void TerrainBuilder::installCompleted(BuildStats& stats) {
    installWithin(stats, freeRunning() ? installBudgetMs() : std::numeric_limits<double>::infinity());
}

void TerrainBuilder::installWithin(BuildStats& stats, double budgetMs) {
    // Free-running workers: each request's cost counted as it lands, run
    // or not installed (inline and lockstep: as it ran, in runOne).
    const bool countHere = freeRunning();
    double spent = 0.0;
    int installed = 0;
    // In registration order, so a parent's result lands before its children's.
    for (std::size_t i = 0; i < outstanding_.size();) {
        const SlabHandle h = outstanding_[i];
        TerrainRequest& g = requestGoals_.get(h);
        const GoalState st = g.state();
        if (st == GoalState::Pending || st == GoalState::Running) {
            ++i;
            continue;
        }
        // Checked against its marks, then unmarked. One withdrawn after it
        // completed (v0.2.22 c: the plan stopped wanting it while it ran,
        // which only workers allow) is dropped, its surface extremes kept.
        if (st == GoalState::Completed) {
            if (installed > 0 && spent >= budgetMs) break;  // the rest next frame, still in order
            const auto t0 = std::chrono::steady_clock::now();
            if (g.withdrawn()) dropResult(g, stats);
            else installResult(g, stats);
            const auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
            stats.installUs.push_back(static_cast<std::uint32_t>(us));
            spent += fixedRequestMs_ ? kFixedInstallMs : static_cast<double>(us) / 1000.0;
            ++installed;
        }
        if (countHere && g.ran) {
            countRequest(stats, g.q.box, g.ms);
        }
        unmark(g);
        outstanding_.erase(outstanding_.begin() + static_cast<std::ptrdiff_t>(i));
        finished_.push_back(h);
    }
    retireFinished();
}

void TerrainBuilder::retireFinished() {
    // A goal actor is retired once nothing Pending depends on it: withdrawing
    // it sooner would abandon its dependents by the cascade.
    ClientTurn turn;
    GoalCleanup cleanup(goals_, [this](GoalActor& g) { requestGoals_.free(static_cast<TerrainRequest&>(g).self); });
    for (std::size_t i = 0; i < finished_.size();) {
        TerrainRequest& g = requestGoals_.get(finished_[i]);
        if (goals_.hasDependents(g)) {
            ++i;
            continue;
        }
        if (!g.withdrawn()) goals_.withdraw(turn, g);  // once each (withdrawn already: by the plan, v0.2.22 b)
        cleanup.add(g);
        finished_.erase(finished_.begin() + static_cast<std::ptrdiff_t>(i));
    }
}

void TerrainBuilder::dropResult(TerrainRequest& g, BuildStats& stats) {
    // Its target changed or went while it was out: nothing installed, but
    // what it found of the surface is still true.
    for (const NodeData& d : g.data) t_.recordExtremes(d.box(), d.surface());
    ++stats.dropped;
    stats.droppedMs += g.ms;
}

void TerrainBuilder::recordData(TerrainNodeId id, const NodeData& d) {
    if (!recording_) return;
    const NodeDataDigest digest = digestOf(d);
    // Its data before (a re-mesh, made again from the same request): the same,
    // the request being a pure function (else a conflict inside the run).
    const NodeDataDigest* before = t_.node(id).dataDigest();
    if (const char* part = before ? firstDifference(*before, digest) : nullptr) {
        const NodeBox& b = t_.node(id).box;
        char line[200];
        std::snprintf(line, sizeof line, "%s node log2 %d at %lld %lld %lld made again with another %s", b.kind == NodeKind::Cube ? "cube" : "column",
                      b.log2Size, static_cast<long long>(b.min.x), static_cast<long long>(b.min.y), static_cast<long long>(b.min.z), part);
        dataConflicts_.emplace_back(line);
    }
    t_.setDataDigest(id, digest);
}

void TerrainBuilder::deliver(TerrainNodeId id, NodeData& d, NodeMeshes&& m) {
    if (draw_) draw_->installMeshes(id, d, std::move(m));
    else if (visitor_) visitor_(id, d);
}

void TerrainBuilder::installResult(TerrainRequest& g, BuildStats& stats) {
    if (!t_.alive(g.target)) return dropResult(g, stats);
    const TerrainNodeId id = g.target.id;
    const TerrainNode& n = t_.node(id);
    switch (g.kind) {
        case TerrainRequest::Kind::Root:
            if (n.classified()) return dropResult(g, stats);
            if (n.box.kind == NodeKind::Column) {
                t_.columns().installRoot(t_.column(id), g.data[0].surface());
                recordData(id, g.data[0]);
                deliver(id, g.data[0], std::move(g.meshes[0]));
                return;
            }
            if (n.atRungSize() != g.atRung[0] || (n.isLeaf() && isCoarse(n.detail())) != g.q.coarseBricks) return dropResult(g, stats);
            install(id, g.data[0], std::move(g.meshes[0]), g.occupancy[0], stats);
            return;
        case TerrainRequest::Kind::Mesh:
            if (!n.classified() || !n.atRungSize() || n.meshed() || isCoarse(n.detail()) != g.q.coarseBricks) return dropResult(g, stats);
            install(id, g.data[0], std::move(g.meshes[0]), g.occupancy[0], stats);
            return;
        case TerrainRequest::Kind::Children: {
            if (!childrenCurrent(g) || !n.classified() || n.certain()) return dropResult(g, stats);
            bool coarse = false;
            for (std::size_t k = 0; k < g.made.size(); ++k) {
                const TerrainNode& c = t_.node(g.made[k].id);
                FATAL_UNLESS(k < g.data.size() && g.data[k].box() == c.box, "a request's data not in its children's order");
                if (c.classified() || c.atRungSize() != g.atRung[k]) return dropResult(g, stats);
                coarse = coarse || (c.isLeaf() && isCoarse(c.detail()));
            }
            if (coarse != g.q.coarseBricks) return dropResult(g, stats);
            for (std::size_t k = 0; k < g.made.size(); ++k)
                install(g.made[k].id, g.data[k], std::move(g.meshes[k]), g.occupancy[k], stats);
            return;
        }
    }
}

void TerrainBuilder::install(TerrainNodeId c, NodeData& d, NodeMeshes&& m, std::shared_ptr<const occupancy::Grid> occ, BuildStats& stats) {
    // The trees' transition (classified, meshed, the extremes, certified);
    // then what the build keeps of it: its counts, its want, its reason.
    const bool remesh = t_.install(c, d, std::move(occ));
    recordData(c, d);
    const TerrainNode& n = t_.node(c);
    ++stats.nodesMade;
    if (remesh && t_.wantFor(c)) t_.setWant(c, std::nullopt);
    if (remesh) t_.setUnseen(c, false);  // meshed again for a replacement or a merge: wanted drawn
    if (n.box.log2Size == kChunkLog2 && d.brick()) ++stats.chunksMade;
    if (n.atDrawSize() && !remesh) {
        // What wanted it (the claim check: every leaf made has a reason).
        const TerrainWant* w = t_.wantFor(c);
        const Why why = n.eager() ? Why::Eager : w ? w->why : swapping_.count(key(n.box)) ? Why::Swap : Why::Untagged;
        swapping_.erase(key(n.box));
        t_.setUnseen(c, why == Why::Sweep);
        ++madeBy_[static_cast<std::size_t>(why)];
        if (!madeEver_.insert(key(n.box)).second) ++remade_;
        if (w) {
            if (madeWaits_.size() < kMaxMadeWaits)
                madeWaits_.push_back(static_cast<std::uint64_t>(
                    std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - w->first).count()));
            t_.setWant(c, std::nullopt);
        }
    }
    deliver(c, d, std::move(m));
}

std::vector<std::pair<TerrainNodeId, std::uint32_t>> TerrainBuilder::candidates2D() const {
    // Every column root unmade and not being made (mask 0), and the made
    // nodes with children left to make, from the index of unmade column
    // nodes (stage 2d): a parent counts if it and every node above it are
    // made and not certain, and nothing is making its children; by box (an
    // order no walk decides). One finder for the build and for idle().
    std::vector<std::pair<TerrainNodeId, std::uint32_t>> roots, sets;
    for (TerrainNodeId r : t_.columns().roots())
        if (!t_.node(r).classified() && !t_.node(r).inFlight.valid()) roots.push_back({r, 0});
    std::set<TerrainNodeId> parents;
    for (TerrainNodeId c : t_.indexed(TreeIndex::Make2D)) parents.insert(t_.node(c).parent);
    for (TerrainNodeId id : parents) {
        const TerrainNode& n = t_.node(id);
        bool reachable = true;
        for (TerrainNodeId a = id;; a = t_.node(a).parent) {
            reachable = reachable && t_.node(a).classified() && !t_.node(a).certain();
            if (!reachable || t_.node(a).isRoot()) break;
        }
        if (!reachable) continue;
        const ChildIds& kids = n.children();
        std::uint32_t mask = 0;
        for (std::size_t k = 0; k < kids.size(); ++k)
            if (t_.node(kids[k]).detail() != Detail::None && !t_.node(kids[k]).classified() && !t_.node(kids[k]).inFlight.valid())
                mask |= 1u << k;  // each child no one is making (v0.2.22 b: a set may be made by several)
        if (mask) sets.push_back({id, mask});
    }
    std::sort(sets.begin(), sets.end(), [&](const auto& a, const auto& b) { return key(t_.node(a.first).box) < key(t_.node(b.first).box); });
    roots.insert(roots.end(), sets.begin(), sets.end());
    return roots;
}

bool TerrainBuilder::plan2D() {
    // Every column root unmade, and every made node's children left to
    // make, registered (v0.2.22 a); the pull takes the nearest first.
    bool any = false;
    for (const auto& [id, mask] : candidates2D()) {
        if (mask == 0) {
            registerRoot(id, {}, Rank::k2D, t_.node(id).box);
        } else {
            const std::uint32_t all = (1u << t_.node(id).children().size()) - 1;
            registerChildren(id, mask == all ? 0 : mask, {}, Rank::k2D, t_.node(id).box);
        }
        any = true;
    }
    return any;
}

TerrainBuilder::Candidates3D TerrainBuilder::candidates3D() const {
    // The leaves wanted: unmade drawable leaves of any rung that are eager,
    // or that a request (sample, probe, sweep) wants, not under a certain
    // node; and what completes a swap (v0.2.16 b4), since a held node draws
    // its area, so no request lands there: the unmade draw nodes under a
    // split node still holding its meshes (an upgrade), and a downgrade's
    // replacement. One finder for the build and for idle() (stage 3f).
    Candidates3D out;
    std::vector<TerrainNodeId>& wanted = out.wanted;
    // From the indexes (stage 2d), in place of a walk: a candidate counts
    // if no ancestor is certain and its cube root's column root is made
    // (the 2D's first); `heldAbove`, whether a split node above it still
    // holds its meshes.
    auto reachable = [&](TerrainNodeId id, bool& heldAbove) {
        heldAbove = false;
        TerrainNodeId a = id;
        while (!t_.node(a).isRoot()) {
            a = t_.node(a).parent;
            if (t_.node(a).certain()) return false;
            heldAbove = heldAbove || t_.node(a).meshed();
        }
        const TerrainNodeId col = t_.columns().rootUnder(t_.node(a).box);
        return col != kNoTerrainNode && t_.node(col).classified();
    };
    bool heldAbove = false;
    for (TerrainNodeId id : t_.indexed(TreeIndex::Replace3D)) {
        // A downgrade's replacement (v0.2.16 b4): at its rung's size, its
        // children all retiring and some of them drawn; meshed now, so they
        // are held until it is drawn.
        if (!reachable(id, heldAbove)) continue;
        const TerrainNode& n = t_.node(id);
        bool retiring = true, drawnBelow = false;
        std::vector<TerrainNodeId> below(n.children().begin(), n.children().end());
        for (TerrainNodeId c : n.children()) retiring = retiring && t_.node(c).detail() == Detail::None;
        while (retiring && !drawnBelow && !below.empty()) {
            const TerrainNode& b = t_.node(below.back());
            below.pop_back();
            drawnBelow = b.drawn();
            if (!b.isLeaf())
                for (TerrainNodeId c : b.children()) below.push_back(c);
        }
        if (retiring && drawnBelow) wanted.push_back(id);
    }
    for (TerrainNodeId id : t_.indexed(TreeIndex::Make3D)) {
        // An unmade (or unmeshed) draw leaf, wanted if eager, requested, or,
        // under a held node, an upgrade's seen child (octree step 5: the
        // others get probes).
        if (!reachable(id, heldAbove)) continue;
        const TerrainNode& n = t_.node(id);
        const bool requested = t_.wantAt(id) != nullptr;
        const bool swap = heldAbove && !n.eager() && !requested && t_.seenChild(id);
        if (n.eager() || requested || swap) {
            if (swap) out.swapping.insert(key(n.box));
            wanted.push_back(id);
        }
    }
    return out;
}

bool TerrainBuilder::plan3D(BuildStats& stats, Candidates3D found) {
    // The leaves wanted: unmade drawable leaves of any rung that are eager,
    // or that a request (sample, probe, sweep) wants, not under a certain node; the
    // eager ones first (the Surveyor's must-load).
    // Also wanted (v0.2.16 b4): what completes a swap, since a held node
    // draws its area, so no request lands there: the unmade draw nodes
    // under a split node still holding its meshes (an upgrade), and a
    // downgrade's replacement (below).
    // The swap's wants are found again each call (a swap abandoned, its parent
    // merged or retiring, leaves none behind to tag a later node of that box).
    swapping_ = std::move(found.swapping);
    const std::vector<TerrainNodeId>& wanted = found.wanted;
    if (wanted.empty()) return false;
    // The sweep's requests last (octree step 6d): nothing else wanted, or
    // nothing else left to make.
    auto sweepOnly = [&](TerrainNodeId id) { return sweepOnlyWant(id, swapping_); };
    bool anyOther = false;
    for (TerrainNodeId id : wanted) anyOther = anyOther || !sweepOnly(id);
    // Every wanted node but the sweep's registered (v0.2.22 a), eager and
    // then nearest first, so the first chain into a set carries the
    // siblings the others lead to. The sweep's only while nothing else is
    // wanted, as many chains as leave the pool a worker for the plan's work
    // (v0.2.35: sweepLimit; inline and in lockstep one chain), nearest first.
    std::vector<std::pair<TerrainNodeId, double>> order;
    for (TerrainNodeId id : wanted) {
        if (anyOther && sweepOnly(id)) continue;
        order.push_back({id, boxDistance(focus_, t_.node(id).box, false)});
    }
    // Eager first, then the nearest, then by box: an order no walk decides
    // (overhaul stage 2d: the build reads indexes, which have none).
    std::sort(order.begin(), order.end(), [&](const auto& a, const auto& b) {
        if (t_.node(a.first).eager() != t_.node(b.first).eager()) return t_.node(a.first).eager();
        if (a.second != b.second) return a.second < b.second;
        return key(t_.node(a.first).box) < key(t_.node(b.first).box);
    });
    if (!anyOther) {
        const int room = sweepLimit() - sweepChainsOut();
        if (room <= 0) return false;
        order.resize(std::min(order.size(), static_cast<std::size_t>(room)));
    }
    bool any = false;
    sweepStep_ = !anyOther;
    for (const auto& [id, d] : order) {
        (void)d;
        const TerrainNode& n = t_.node(id);
        const GoalPriority rank = n.eager() ? Rank::kEager : sweepStep_ ? Rank::kSweep : Rank::kSignal;
        if (sweepStep_) ++sweepChain_;  // each of the sweep's chains its own
        if (n.classified()) {
            if (n.inFlight.valid()) continue;  // being meshed
            // Held meshes (octree step 5): reinstalled by the view, no request.
            t_.setMeshed(id, true);
            if (draw_ && draw_->reinstall(id)) {
                if (t_.wantFor(id)) t_.setWant(id, std::nullopt);
                ++stats.reinstalled;
                any = true;
                continue;
            }
            t_.setMeshed(id, false);
            registerMesh(id, rank);
            any = true;
            continue;
        }
        // A swap's child is made alone (one request each, nearest first, so
        // the frame's budget spreads them); the eager and requested leaves
        // with the siblings that lead to other wanted ones.
        const bool swapOnly = swapping_.count(key(n.box)) > 0;
        any = makeToward(id, swapOnly ? std::vector<TerrainNodeId>{} : wanted, rank) || any;
    }
    sweepStep_ = false;
    return any;
}

bool TerrainBuilder::makeToward(TerrainNodeId leaf, const std::vector<TerrainNodeId>& wanted, GoalPriority rank) {
    const NodeBox& leafBox = t_.node(leaf).box;
    // The column root under it first (the cube work waits for the 2D's
    // root: its surface bounds).
    if (const TerrainNodeId col = t_.columns().rootUnder(leafBox); col != kNoTerrainNode && !t_.node(col).classified()) {
        if (makerOf(col).valid()) return false;
        registerRoot(col, {}, Rank::k2D, t_.node(col).box);
        return true;
    }
    // The chain from its topmost unmade ancestor down to it, registered at
    // once: each link makes the next node down with the siblings that lead
    // to wanted leaves too, and depends on the link above (coarse to fine by
    // the dependencies; v0.2.21 b). A link already out is attached to, and
    // ranked by this leaf if it is nearer (v0.2.22 a).
    std::vector<TerrainNodeId> path;  // the leaf, up to its root
    for (TerrainNodeId a = leaf;; a = t_.node(a).parent) {
        path.push_back(a);
        if (t_.node(a).isRoot()) break;
    }
    const double leafD = boxDistance(focus_, leafBox, false);
    bool any = false;
    SlabHandle above;  // the goal actor making the node above (none: it is classified)
    for (auto it = path.rbegin(); it != path.rend(); ++it) {
        const TerrainNodeId a = *it;
        if (t_.node(a).classified()) {
            above = {};
            continue;
        }
        if (const SlabHandle m = makerOf(a); m.valid()) {
            TerrainRequest& g = requestGoals_.get(m);
            if (g.state() == GoalState::Pending && g.rankBox.kind == NodeKind::Cube && leafD < rankCost(g)) {
                ClientTurn turn;  // a pull may be ranking it (v0.2.31)
                goals_.update(turn, [&] { g.rankBox = leafBox; });
            }
            above = m;
            continue;
        }
        if (t_.node(a).isRoot()) {
            above = registerRoot(a, {}, rank, leafBox);
            any = true;
            continue;
        }
        const TerrainNodeId p = t_.node(a).parent;
        // It and the siblings leading to other wanted leaves, of those no
        // goal actor is making (each child carries its maker's mark, v0.2.22
        // b): a set partly out gets a second request beside the first.
        std::uint32_t mask = 0;
        const std::vector<TerrainNodeId>& kids = t_.node(p).children();
        for (std::size_t k = 0; k < kids.size(); ++k) {
            if (t_.node(kids[k]).classified() || t_.node(kids[k]).inFlight.valid()) continue;
            if (kids[k] == a) mask |= 1u << k;
            for (TerrainNodeId w : wanted)
                if (cubeContains(t_.node(kids[k]).box, t_.node(w).box)) {
                    mask |= 1u << k;
                    break;
                }
        }
        above = registerChildren(p, mask, above, rank, leafBox);
        any = true;
    }
    return any;
}

bool TerrainBuilder::stillWanted(const TerrainRequest& g, const std::set<TerrainNodeId>& leadsTo,
                                 const std::set<TerrainNodeId>& wanted) const {
    const bool column = g.q.box.kind == NodeKind::Column;
    switch (g.kind) {
        case TerrainRequest::Kind::Root:
            // The 2D's roots are all wanted while unmade; a cube root while a
            // wanted leaf is in it.
            return t_.alive(g.target) && !t_.node(g.target.id).classified() && (column || leadsTo.count(g.target.id) > 0);
        case TerrainRequest::Kind::Mesh:
            return t_.alive(g.target) && wanted.count(g.target.id) > 0;
        case TerrainRequest::Kind::Children: {
            if (!childrenCurrent(g) || t_.node(g.target.id).certain()) return false;
            if (column) return true;  // the 2D's sets: wanted while split
            for (const NodeRef& r : g.made)
                if (leadsTo.count(r.id)) return true;
            return false;
        }
    }
    return false;
}

void TerrainBuilder::withdraw(TerrainRequest& g, BuildStats& stats) {
    // Withdrawn (Pending: Abandoned at once, with every Pending dependent by
    // the cascade); then everything Abandoned is unmarked and settled, so
    // the pass can register again where it is still wanted, and freed
    // through the cleanup once nothing depends on it (retireFinished).
    {
        ClientTurn turn;
        goals_.withdraw(turn, g);
    }
    ++stats.withdrawn;
    for (std::size_t i = 0; i < outstanding_.size();) {
        TerrainRequest& a = requestGoals_.get(outstanding_[i]);
        if (a.state() != GoalState::Abandoned) {
            ++i;
            continue;
        }
        if (&a != &g) ++stats.abandoned;
        unmark(a);
        finished_.push_back(outstanding_[i]);
        outstanding_.erase(outstanding_.begin() + static_cast<std::ptrdiff_t>(i));
    }
}

void TerrainBuilder::withdrawUnwanted(const Candidates3D& found, BuildStats& stats) {
    // The wanted leaves and every node above them: what a goal actor may
    // lead to and still be wanted.
    const std::set<TerrainNodeId> wanted(found.wanted.begin(), found.wanted.end());
    std::set<TerrainNodeId> leadsTo;
    for (TerrainNodeId w : found.wanted)
        for (TerrainNodeId a = w; leadsTo.insert(a).second && !t_.node(a).isRoot();) a = t_.node(a).parent;
    // Found first, then withdrawn: a withdrawal changes the list.
    std::vector<SlabHandle> unwanted;
    for (SlabHandle h : outstanding_) {
        const TerrainRequest& g = requestGoals_.get(h);
        if (g.state() == GoalState::Pending && !g.withdrawn() && !stillWanted(g, leadsTo, wanted)) unwanted.push_back(h);
    }
    for (SlabHandle h : unwanted) {
        // Abandoned by an earlier one's cascade: settled with it already.
        TerrainRequest& g = requestGoals_.get(h);
        if (g.state() == GoalState::Pending && !g.withdrawn()) withdraw(g, stats);
    }
    if (!unwanted.empty()) retireFinished();
}

bool TerrainBuilder::makeLeaf(TerrainNodeId leaf, BuildStats& stats) {
    
    for (int guard = 0; guard < 32 && !t_.node(leaf).classified(); ++guard) {
        // A certain ancestor ends it: nothing below to make.
        for (TerrainNodeId a = leaf; !t_.node(a).isRoot();) {
            a = t_.node(a).parent;
            if (t_.node(a).certain()) return false;
        }
        makeToward(leaf, {}, Rank::kSignal);
        // Run inline to the end (free-running workers: waited for), then
        // installed (parents first).
        if (freeRunning()) {
            const auto out = [&] {
                for (SlabHandle h : outstanding_)
                    if (const GoalState st = requestGoals_.get(h).state(); st == GoalState::Pending || st == GoalState::Running) return true;
                return false;
            };
            while (out()) awaitWorkers();
            installWithin(stats, std::numeric_limits<double>::infinity());
            continue;
        }
        while (runOne(stats)) {
        }
        installCompleted(stats);
    }
    return t_.node(leaf).classified();
}

bool TerrainBuilder::registerWanted(BuildStats& stats) {
    // What is no longer wanted is withdrawn first (v0.2.22 b), so the pass
    // registers against what is left.
    Candidates3D found = candidates3D();
    withdrawUnwanted(found, stats);
    bool any = plan2D();
    // The 3D waits for the 2D's roots under it (makeToward), not for the
    // whole 2D: the pull ranks the 2D's first.
    any = plan3D(stats, std::move(found)) || any;
    return any;
}

BuildStats TerrainBuilder::build(double budgetMs, double budget3DMs) {
    
    ZoneScopedN("terrain.build");
    std::size_t handedBack = 0;
    const auto handBack0 = std::chrono::steady_clock::now();
    {
        ClientTurn turn;  // cleanups past their grace period handed back: freed in our turn (v0.2.31)
        handedBack = goals_.freeReturned(turn);
    }
    const auto handBackUs = static_cast<std::uint32_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - handBack0).count());
    if (t_.requestsStale()) resolveRequests();
    BuildStats stats = freeRunning() ? buildFree(budgetMs) : buildInline(budgetMs, budget3DMs);
    stats.handedBack = static_cast<int>(handedBack);
    stats.handBackUs = handBackUs;
    return stats;
}

BuildStats TerrainBuilder::buildInline(double budgetMs, double budget3DMs) {
    BuildStats stats;
    // The inline executor (v0.2.21 f) over registration from the plan
    // (v0.2.22 a): what has completed is installed before anything more
    // runs; a pass registers everything wanted that has no goal actor, at
    // the start and again whenever nothing allowed is runnable (installs
    // lead to more); the best runnable goal actor runs within the budget, a
    // cube request only within the 3D's share.
    double ms3D = 0.0;
    bool passDue = true;
    for (;;) {
        installCompleted(stats);
        if (stats.milliseconds >= budgetMs) break;
        const bool passed = passDue;
        bool registered = false;
        if (passDue) {
            registered = registerWanted(stats);
            passDue = false;
        }
        const double before = stats.milliseconds;
        if (runOne(stats, ms3D < budget3DMs)) {
            if (lastRunCube_) ms3D += stats.milliseconds - before;
            if (lastRunSweep_) break;  // the sweep's one request a call (inline and lockstep: the frame waits on requests)
            continue;
        }
        // Nothing allowed ran. A pass that found nothing new ends the call
        // (what's left, if anything, is past the 3D's share); otherwise
        // plan again, since installs may have led to more.
        if (passed && !registered) {
            break;
        }
        passDue = true;
    }
    sweepStep_ = false;
    stats.idle = idle();
    return stats;
}

BuildStats TerrainBuilder::buildFree(double budgetMs) {
    // Free-running workers (v0.2.31 d): what is wanted registered, once a
    // call (the step installed what had landed first); workers pull it,
    // ranked against the published viewpoint. At startup (no budget), the
    // 2D made in full before returning: its results installed as they land
    // and the pass run again (installs lead to more), as the inline call
    // made it.
    BuildStats stats;
    (void)registerWanted(stats);
    if (std::isinf(budgetMs))
        while (columnsOut()) {
            awaitWorkers();
            installWithin(stats, std::numeric_limits<double>::infinity());
            (void)registerWanted(stats);
        }
    stats.idle = idle();
    return stats;
}

void TerrainBuilder::awaitWorkers() {
    dispenser::offline();  // the calling thread's (the frame thread, or the urgent worker in the Surveyor's turn): the wait holds nothing shared
    std::this_thread::sleep_for(std::chrono::microseconds(200));
    dispenser::online();
}

std::size_t TerrainBuilder::awaitingInstall() const {
    std::size_t n = 0;
    for (SlabHandle h : outstanding_) n += requestGoals_.get(h).state() == GoalState::Completed ? 1 : 0;
    return n;
}

int TerrainBuilder::sweepLimit() const {
    // Free-running: a worker kept for the plan's work, since a sweep request
    // running can't be cut short (at least one chain). Otherwise one.
    return freeRunning() ? std::max(1, dispenser::workers() - 1) : 1;
}

double TerrainBuilder::installBudgetMs() const {
    return kInstallBudgetMs * std::max(1, dispenser::workers() / 2);
}

int TerrainBuilder::sweepChainsOut() const {
    std::set<int> chains;
    for (SlabHandle h : outstanding_) {
        const TerrainRequest& g = requestGoals_.get(h);
        const GoalState st = g.state();
        if (g.sweep && (st == GoalState::Pending || st == GoalState::Running)) chains.insert(g.sweepChain);
    }
    return static_cast<int>(chains.size());
}

bool TerrainBuilder::columnsOut() const {
    for (SlabHandle h : outstanding_)
        if (requestGoals_.get(h).q.box.kind == NodeKind::Column) return true;
    return false;
}
