// The terrain trees (terrain_tree.h).

#include "terrain_tree.h"

#include "hash.h"

#include <algorithm>
#include <cstring>
#include <cstdio>
#include <chrono>
#include <cmath>
#include <limits>
#include <variant>

#include "cartographer/terra_toy.h"
#include "fatal.h"
#include "occupancy.h"
#include "profiling.h"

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
// fixed cost (a run on a fixed clock, Terrain::setFixedRequestMs).
void countRequest(BuildStats& stats, const NodeBox& box, double ms) {
    stats.milliseconds += ms;
    stats.bySize[box.log2Size].requests++;
    stats.bySize[box.log2Size].milliseconds += ms;
    ++stats.requests;
    (box.kind == NodeKind::Column ? stats.columnRequests : stats.cubeRequests)++;
}

WorldSeed seedOf(const std::string& seed) {
    const auto s = WorldSeed::fromString(seed);
    FATAL_UNLESS(s.has_value(), "a world seed that isn't ASCII (normalisation is undecided)");
    return *s;
}


}  // namespace

Terrain::Terrain(const std::string& seed) : deriver_(seedOf(seed), Dimension::Terra) {
    cart_.setRegenerationInterval(0);  // the tree's own checks are its tests; timings stay clean
}

Terrain::~Terrain() {
    // The goal actors still out, withdrawn and freed (each exactly once).
    ClientTurn turn;
    std::vector<GoalActor*> all;
    for (SlabHandle h : inFlight_) all.push_back(&requestGoals_.get(h));
    for (SlabHandle h : settled_) all.push_back(&requestGoals_.get(h));
    for (GoalActor* g : all)
        if (!g->withdrawn()) goals_.withdraw(turn, *g);
    GoalCleanup cleanup(goals_, [this](GoalActor& g) { requestGoals_.free(static_cast<TerrainRequest&>(g).self); });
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
    data = terrain->generate(q).release();
    FATAL_UNLESS(data.size() == atRung.size(), "a request's result not the nodes it was registered for");
    for (std::size_t k = 0; k < data.size(); ++k) {
        const NodeData& d = data[k];
        meshes.push_back(terrain->mesher_ ? terrain->mesher_(d, atRung[k]) : NodeMeshes{});
        // A draw node's occupancy, for the sweep (octree step 6d).
        occupancy.push_back(d.box().kind == NodeKind::Cube && atRung[k] && d.brick()
                                ? std::make_shared<const occupancy::Grid>(occupancy::build(*d.brick()))
                                : nullptr);
    }
    ms = terrain->fixedRequestMs_ ? *terrain->fixedRequestMs_
                                  : std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

Result Terrain::generate(const Request& q) {
    // The tree's inline executor stands in for a goal actor's turn until
    // the Dispenser (versions.md, Stand-ins in v0.2).
    const EntryScope turn;
    for (int attempt = 0; attempt < 2; ++attempt) {
        auto out = cart_.generate(q);
        if (auto* r = std::get_if<Result>(&out)) return std::move(*r);
        // A missing key is a fact, not a wait: derive it, as the server does,
        // and reissue the request unchanged.
        for (const KeyId& k : std::get<NeedsKeys>(out).keys) cart_.giveKey(k, deriver_.derive(k));
    }
    fatal("the Cartographer still needs keys after they were given");
}

double Terrain::heightAt(double x, double y) {
    const EntryScope turn;
    for (int attempt = 0; attempt < 2; ++attempt) {
        auto out = cart_.estimateSurface(x, y, kHeightWavelength);
        if (const double* h = std::get_if<double>(&out)) return *h;
        for (const KeyId& k : std::get<NeedsKeys>(out).keys) cart_.giveKey(k, deriver_.derive(k));
    }
    fatal("the Cartographer still needs keys after they were given");
}

std::size_t Terrain::SquareHash::operator()(const Square& q) const {
    const std::uint64_t h = (static_cast<std::uint64_t>(q.x) * 0x9E3779B97F4A7C15ull) ^ static_cast<std::uint64_t>(q.y);
    return static_cast<std::size_t>(h ^ (h >> 31));
}

void Terrain::recordExtremes(const NodeBox& b, const cartographer::SurfaceBounds& s) {
    if (!s.exact || b.log2Size != kChunkLog2) return;
    Square q{b.min.x >> kChunkLog2, b.min.y >> kChunkLog2};
    if (!extremes_[0].emplace(q, Extremes{s.low, s.high}).second) return;  // known (the same at every height)
    for (std::size_t level = 1; level < extremes_.size(); ++level) {
        const Square up{q.x >> 1, q.y >> 1};
        Extremes e{std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()};
        for (std::int64_t j = 0; j < 2; ++j)
            for (std::int64_t i = 0; i < 2; ++i) {
                const auto it = extremes_[level - 1].find({2 * up.x + i, 2 * up.y + j});
                if (it == extremes_[level - 1].end()) return;  // a quarter still unknown
                e = {std::min(e.lo, it->second.lo), std::max(e.hi, it->second.hi)};
            }
        extremes_[level][up] = e;
        q = up;
    }
}

// A certain-water cube leaf is drawn as one box of water, whatever its size
// against its rung's, so it counts as meshed (invariant 1: installed means
// meshed). It becomes a leaf by being proven or by a merge after it was
// made as a split node, which `meshed` (set at install, from the rung's size)
// didn't know then.
void Terrain::meshAsWaterBox(TerrainNodeId id) {
    TerrainNode& n = nodes_[id];
    if (n.box.kind == cartographer::NodeKind::Cube && n.classified() && n.certain() && n.content() == cartographer::Content::Water && n.isLeaf()) {
        n.setMeshed(true);
        touch(id);
        dirty3D(id);
    }
}

void Terrain::certify(TerrainNodeId id) {
    TerrainNode& n = nodes_[id];
    if (!n.uniform() || n.proven() || n.box.kind != NodeKind::Cube || !cartographer::terra::kNothingSolidAboveSurface) return;
    const int level = n.box.log2Size - kChunkLog2;
    if (level < 0 || level >= static_cast<int>(extremes_.size())) return;
    const auto it = extremes_[static_cast<std::size_t>(level)].find({n.box.min.x >> n.box.log2Size, n.box.min.y >> n.box.log2Size});
    if (it == extremes_[static_cast<std::size_t>(level)].end()) return;
    // A cell is solid only below the surface at its column, so a box whose
    // bottom is at or above the footprint's highest surface holds none:
    // air above sea level, water wholly below it.
    const double z0 = static_cast<double>(n.box.min.z), z1 = z0 + static_cast<double>(std::int64_t{1} << n.box.log2Size);
    if (z0 < it->second.hi) return;
    if (z0 >= cartographer::terra::kSeaLevel) n.certifyAs(cartographer::Content::Air);
    else if (z1 <= cartographer::terra::kSeaLevel) n.certifyAs(cartographer::Content::Water);
    else return;
    const Op op(*this);
    touch(id);
    dirty3D(id);
    meshAsWaterBox(id);
}


bool Terrain::inIndex(TreeIndex k, const TerrainNode& n) const {
    if (k == TreeIndex::Wanted) return n.live && n.want_.has_value();
    if (!n.live || n.detail() == Detail::None) return false;
    switch (k) {
        case TreeIndex::Make3D: return n.box.kind == NodeKind::Cube && n.atDrawSize() && !n.uniform() && !(n.classified() && n.meshed());
        case TreeIndex::Replace3D:
            return n.box.kind == NodeKind::Cube && !n.isLeaf() && n.atRungSize() && n.classified() && !n.meshed() && !n.uniform();
        case TreeIndex::Make2D: return n.box.kind == NodeKind::Column && !n.isRoot() && !n.classified();
        case TreeIndex::Wanted: return false;  // above
        case TreeIndex::OwesProbe:
            return n.box.kind == NodeKind::Cube && n.atDrawSize() && !n.classified() && !n.eager() &&
                   stratumOf(n.box) == Stratum::Underground && exposed(n.box);
    }
    return false;
}

bool Terrain::exposed(const NodeBox& b) const {
    auto seeThrough = [&](std::int64_t x, std::int64_t y, std::int64_t z) {
        const PlannedAt at = plannedAt(x, y, z);
        return at.answer == PlannedAnswer::Empty ||
               (at.answer == PlannedAnswer::Drawn && nodes_[at.node].content() != cartographer::Content::Solid);
    };
    const std::int64_t x = b.min.x, y = b.min.y, z = b.min.z, s = std::int64_t{1} << b.log2Size;
    const std::int64_t cells = std::max<std::int64_t>(1, s >> kChunkLog2), step = s / cells;
    for (std::int64_t i = 0; i < cells; ++i)
        for (std::int64_t j = 0; j < cells; ++j) {
            const std::int64_t u = i * step + step / 2, v = j * step + step / 2;
            if (seeThrough(x - 1, y + u, z + v) || seeThrough(x + s, y + u, z + v) || seeThrough(x + u, y - 1, z + v) ||
                seeThrough(x + u, y + s, z + v) || seeThrough(x + u, y + v, z - 1) || seeThrough(x + u, y + v, z + s))
                return true;
        }
    return false;
}

void Terrain::dirty3D(TerrainNodeId id) {
    const NodeBox& b = nodes_[id].box;
    if (b.kind != NodeKind::Cube) return;
    const std::int64_t s = std::int64_t{1} << b.log2Size;
    dirty_.push_back({{b.min.x - 1, b.min.y - 1, b.min.z - 1}, {b.min.x + s + 1, b.min.y + s + 1, b.min.z + s + 1}});
}

void Terrain::dirtyColumn(TerrainNodeId id) {
    const NodeBox& b = nodes_[id].box;
    if (b.kind != NodeKind::Column) return;
    const std::int64_t s = std::int64_t{1} << b.log2Size;
    constexpr std::int64_t kAll = std::int64_t{1} << 40;
    dirty_.push_back({{b.min.x, b.min.y, -kAll}, {b.min.x + s, b.min.y + s, kAll}});
}

template <typename F>
void Terrain::forLeavesIn(const Region& r, F&& f) const {
    auto meets = [&](const NodeBox& b) {
        const std::int64_t s = std::int64_t{1} << b.log2Size;
        return b.min.x < r.max[0] && b.min.x + s > r.min[0] && b.min.y < r.max[1] && b.min.y + s > r.min[1] && b.min.z < r.max[2] &&
               b.min.z + s > r.min[2];
    };
    std::vector<TerrainNodeId> stack;
    for (TerrainNodeId root : cubeRoots_)
        if (meets(nodes_[root].box)) stack.push_back(root);
    while (!stack.empty()) {
        const TerrainNodeId id = stack.back();
        stack.pop_back();
        const TerrainNode& n = nodes_[id];
        if (n.isLeaf()) {
            f(id);
            continue;
        }
        for (TerrainNodeId c : n.children())
            if (meets(nodes_[c].box)) stack.push_back(c);
    }
}

std::vector<TerrainNodeId> Terrain::leavesAround(TerrainNodeId id) const {
    const NodeBox& b = nodes_[id].box;
    const std::int64_t s = std::int64_t{1} << b.log2Size;
    std::vector<TerrainNodeId> out;
    forLeavesIn({{b.min.x - 1, b.min.y - 1, b.min.z - 1}, {b.min.x + s + 1, b.min.y + s + 1, b.min.z + s + 1}}, [&](TerrainNodeId l) {
        if (l != id) out.push_back(l);
    });
    return out;
}

const TerrainWant* Terrain::wantAt(TerrainNodeId id) const {
    const TerrainNode& n = nodes_[id];
    if (n.want_) return &*n.want_;
    const auto it = orphanWants_.find(key(n.box));
    return it == orphanWants_.end() ? nullptr : &it->second;
}

bool Terrain::sweepOnlyWant(TerrainNodeId id, const std::set<Key>& swapping) const {
    if (nodes_[id].eager()) return false;
    const TerrainWant* w = wantAt(id);
    return w && w->why == Why::Sweep && !swapping.count(key(nodes_[id].box));
}

bool Terrain::idle() const {
    // Exact, not cached (stage 3f, in place of idle_): nothing in flight,
    // wants resolved, and nothing the build would register: no 2D candidate,
    // no 3D one (the sweep's alone only while its credit isn't owing).
    if (!inFlight_.empty() || goals_.runnable() > 0 || requestsStale_ || !orphanWants_.empty()) return false;
    if (!candidates2D().empty()) return false;
    const Candidates3D c = candidates3D();
    if (c.wanted.empty()) return true;
    for (TerrainNodeId id : c.wanted)
        if (!sweepOnlyWant(id, c.swapping)) return false;
    return sweepCredit_ < 0.0;
}

TerrainWant* Terrain::wantFor(TerrainNodeId id) {
    TerrainNode& n = nodes_[id];
    if (!n.want_) {
        const auto it = orphanWants_.find(key(n.box));
        if (it == orphanWants_.end()) return nullptr;
        n.want_ = it->second;
        orphanWants_.erase(it);
        touch(id);
    }
    return &*n.want_;
}

void Terrain::setWant(TerrainNodeId id, std::optional<TerrainWant> w) {
    nodes_[id].want_ = std::move(w);
    touch(id);
}

void Terrain::orphanWant(TerrainNodeId id) {
    TerrainNode& n = nodes_[id];
    if (!n.want_) return;
    orphanWants_.emplace(key(n.box), *n.want_);
    n.want_.reset();
    touch(id);
}

void Terrain::settle() {
    // Each leaf in a changed region re-evaluated once, in the final state.
    if (dirty_.empty()) return;
    std::vector<Region> regions;
    regions.swap(dirty_);
    std::set<TerrainNodeId> leaves;
    for (const Region& r : regions) forLeavesIn(r, [&](TerrainNodeId id) { leaves.insert(id); });
    for (TerrainNodeId id : leaves) touch(id);
}

void Terrain::touch(TerrainNodeId id) {
    TerrainNode& n = nodes_[id];
    for (std::size_t k = 0; k < kTreeIndexes; ++k) {
        const bool want = inIndex(static_cast<TreeIndex>(k), n);
        std::uint32_t& pos = n.indexPos_[k];
        std::vector<TerrainNodeId>& members = indexes_[k];
        if (want && pos == TerrainNode::kNotIndexed) {
            pos = static_cast<std::uint32_t>(members.size());
            members.push_back(id);
        } else if (!want && pos != TerrainNode::kNotIndexed) {
            // The last member moves into the hole.
            const TerrainNodeId last = members.back();
            members[pos] = last;
            nodes_[last].indexPos_[k] = pos;
            members.pop_back();
            pos = TerrainNode::kNotIndexed;
        }
    }
}

void Terrain::unindex(TerrainNodeId id) {
    const bool live = nodes_[id].live;
    nodes_[id].live = false;  // in no index
    touch(id);
    nodes_[id].live = live;
}

TerrainNodeId Terrain::allocNode() {
    TerrainNodeId id;
    if (!freeNodes_.empty()) {
        id = freeNodes_.back();
        freeNodes_.pop_back();
        const std::uint32_t generation = nodes_[id].generation + 1;
        for (std::uint32_t pos : nodes_[id].indexPos_) FATAL_UNLESS(pos == TerrainNode::kNotIndexed, "a freed node still in an index");
        nodes_[id] = TerrainNode{};
        nodes_[id].generation = generation;
    } else {
        id = static_cast<TerrainNodeId>(nodes_.size());
        nodes_.emplace_back();
    }
    nodes_[id].live = true;
    ++liveNodes_;
    return id;
}

const std::array<TerrainNodeId, 8>& Terrain::octantsOf(TerrainNodeId id) {
    TerrainNode& n = nodes_[id];
    FATAL_UNLESS(n.live && n.box.kind == NodeKind::Cube && n.box.log2Size >= kChunkLog2,
                 "octants of a node that isn't a live cube node of a chunk's size or more");
    const NodeBox parentBox = n.box;
    const std::int64_t half = std::int64_t{1} << (parentBox.log2Size - 1);
    auto octantBox = [&](int k) {
        return NodeBox{NodeKind::Cube,
                       {parentBox.min.x + ((k & 1) != 0 ? half : 0), parentBox.min.y + ((k & 2) != 0 ? half : 0),
                        parentBox.min.z + ((k & 4) != 0 ? half : 0)},
                       parentBox.log2Size - 1};
    };
    if (!n.kids_.empty()) {
        // Its children (split, or its octants already): they are its
        // octants (a node covering each octant is one node).
        if (!n.octants_) {
            FATAL_UNLESS(n.kids_.size() == 8, "a split cube node without 8 children");
            for (int k = 0; k < 8; ++k) FATAL_UNLESS(nodes_[n.kids_[static_cast<std::size_t>(k)]].box == octantBox(k), "a child not in octant order");
            n.octants_ = true;
        }
        return n.kids_.octants();
    }
    // Unsplit: its octant nodes made, not planned ones (liveNodes counts
    // those). (nodes_ is a deque: `n` holds as nodes are made.)
    for (int k = 0; k < 8; ++k) {
        const TerrainNodeId o = allocNode();
        --liveNodes_;
        nodes_[o].box = octantBox(k);
        nodes_[o].parent = id;
        nodes_[o].intent_ = Intent::retiring();
        n.kids_.push_back(o);
    }
    n.octants_ = true;
    return n.kids_.octants();
}

void Terrain::freeOctants(TerrainNodeId id) {
    // An unsplit node's octant nodes and their set (its callers free or
    // unadopt only leaves).
    TerrainNode& n = nodes_[id];
    FATAL_UNLESS(n.isLeaf(), "freeing the octants of a split node");
    for (TerrainNodeId o : n.kids_) {
        FATAL_UNLESS(nodes_[o].kids_.empty(), "an unsplit node's octant with octants of its own");
        nodes_[o].live = false;
        touch(o);
        freeNodes_.push_back(o);
    }
    n.kids_.clear();
    n.octants_ = false;
}

void Terrain::resetOctantNode(TerrainNodeId id) {
    // Fresh but for its place, and what the view reported of it (seen);
    // it stays its parent's octant node by where it is (its parent's set).
    TerrainNode& n = nodes_[id];
    FATAL_UNLESS(n.kids_.empty(), "resetting an octant node that has children or octants");
    const NodeBox box = n.box;
    const TerrainNodeId parent = n.parent;
    const bool seen = n.seen;
    const std::uint32_t generation = n.generation + 1;  // its data gone: references to it are stale
    orphanWant(id);
    unindex(id);
    n = TerrainNode{};
    n.generation = generation;
    n.live = true;
    n.box = box;
    n.parent = parent;
    n.seen = seen;
    touch(id);
}

void Terrain::unadopt(TerrainNodeId id) {
    // A child that is its parent's octant node goes back to being only that:
    // evicted as a node (its meshes, its own octants), not freed.
    FATAL_UNLESS(nodes_[id].live && isOctant(id) && nodes_[id].isLeaf(), "unadopting a node that isn't a leaf octant");
    foldSeen(id);
    if (evicted_) evicted_(id);
    freeOctants(id);
    resetOctantNode(id);
    nodes_[id].intent_ = Intent::retiring();
    touch(id);
    --liveNodes_;
}

void Terrain::freeNode(TerrainNodeId id) {
    FATAL_UNLESS(nodes_[id].live && nodes_[id].isLeaf(), "evicting a node that has children");
    if (evicted_) evicted_(id);
    freeOctants(id);
    orphanWant(id);
    nodes_[id].inFlight = {};  // unlinked: its goal actor's result is dropped at install
    nodes_[id].live = false;
    touch(id);
    freeNodes_.push_back(id);
    --liveNodes_;
}

TerrainNodeId Terrain::addColumnRoot(std::int64_t x, std::int64_t y) {
    const std::int64_t mask = (std::int64_t{1} << kRootLog2) - 1;
    FATAL_UNLESS((x & mask) == 0 && (y & mask) == 0, "a root off the 2^17 grid");
    for (TerrainNodeId r : roots_)
        if (nodes_[r].box.min.x == x && nodes_[r].box.min.y == y) return r;
    const Op op(*this);
    const TerrainNodeId id = allocNode();
    nodes_[id].box = {NodeKind::Column, {x, y, 0}, kRootLog2};
    touch(id);
    roots_.push_back(id);
    return id;
}

TerrainNodeId Terrain::addCubeRoot(const NodeBox& cube) {
    const std::int64_t mask = sizeOf(cube) - 1;
    FATAL_UNLESS(cube.kind == NodeKind::Cube && cube.log2Size <= kCubeCeilingLog2 && cube.log2Size > kChunkLog2 &&
                     (cube.min.x & mask) == 0 && (cube.min.y & mask) == 0 && (cube.min.z & mask) == 0,
                 "a cube root off its grid, or too large or small");
    FATAL_UNLESS(columnRootOver(cube) != kNoTerrainNode, "a cube root with no column root under it");
    for (TerrainNodeId r : cubeRoots_)
        if (nodes_[r].box == cube) return r;
    const Op op(*this);
    const TerrainNodeId id = allocNode();
    nodes_[id].box = cube;
    touch(id);
    dirty3D(id);
    cubeRoots_.push_back(id);
    requestsStale_ = true;
    return id;
}

TerrainNodeId Terrain::columnRootOver(const NodeBox& b) const {
    for (TerrainNodeId r : roots_)
        if (footprintContains(nodes_[r].box, b)) return r;
    return kNoTerrainNode;
}

Terrain::Stratum Terrain::stratumOf(const NodeBox& b) const {
    const TerrainNodeId col = columnOver(b);
    if (col == kNoTerrainNode) return Stratum::Surface;  // not known: it may intersect
    const TerrainNode& c = nodes_[col];
    const double pad = kStratumPadSpacings * static_cast<double>(std::int64_t{1} << c.box.log2Size) / kGridSamples;
    const double lo = static_cast<double>(b.min.z), hi = lo + static_cast<double>(std::int64_t{1} << b.log2Size);
    if (hi <= c.surface().low - pad) return Stratum::Underground;
    if (lo >= c.surface().high + pad) return Stratum::Sky;
    return Stratum::Surface;
}

TerrainNodeId Terrain::columnOver(const NodeBox& b) const {
    TerrainNodeId best = kNoTerrainNode;
    for (TerrainNodeId id = columnRootOver(b); id != kNoTerrainNode && nodes_[id].classified();) {
        best = id;
        if (nodes_[id].isLeaf()) break;
        TerrainNodeId next = kNoTerrainNode;
        for (TerrainNodeId c : nodes_[id].children())
            if (footprintContains(nodes_[c].box, b)) next = c;
        id = next;
    }
    return best;
}

void Terrain::removeRoot(TerrainNodeId root) {
    TerrainNode& n = nodes_[root];
    FATAL_UNLESS(n.live && n.isRoot(), "removing a node that isn't a root");
    const Op op(*this);
    const NodeBox box = n.box;
    dirty3D(root);
    dirtyColumn(root);
    merge(root);
    if (box.kind == NodeKind::Column) {
        for (TerrainNodeId c : cubeRoots_) FATAL_UNLESS(!footprintContains(box, nodes_[c].box), "removing a column root under a cube root");
        roots_.erase(std::remove(roots_.begin(), roots_.end(), root), roots_.end());
    } else {
        cubeRoots_.erase(std::remove(cubeRoots_.begin(), cubeRoots_.end(), root), cubeRoots_.end());
    }
    freeNode(root);
}

const ChildIds& Terrain::addChildren(TerrainNodeId id) {
    const Op op(*this);
    dirty3D(id);
    const TerrainNode& n = nodes_[id];
    FATAL_UNLESS(n.live && n.isLeaf(), "adding children to a node that has them");
    FATAL_UNLESS(n.box.log2Size > kChunkLog2 && !n.certain(), "adding children to a certain node or a chunk-sized leaf");
    FATAL_UNLESS(n.detail() != Detail::None, "invariant 4: children for a node not wanted");
    const NodeBox box = n.box;
    // Its meshes stay (v0.2.16 b4: held): the view draws it until its
    // children cover its area, then drops them (reportUnmeshed).
    // Its octant nodes, if it was meshed, become the children (a fresh
    // split: splitGen moves on).
    TerrainNode& p = nodes_[id];
    if (p.octants_) {
        std::size_t k = 0;
        for (const NodeBox& b : outputBoxes({Dimension::Terra, box, Produce::Children})) {
            const TerrainNodeId c = p.kids_[k++];
            FATAL_UNLESS(nodes_[c].box == b, "a child not in octant order");
            resetOctantNode(c);  // a fresh child but for its place and what the view reported of it
            ++liveNodes_;
        }
    } else {
        for (const NodeBox& b : outputBoxes({Dimension::Terra, box, Produce::Children})) {
            const TerrainNodeId c = allocNode();
            nodes_[c].box = b;
            nodes_[c].parent = id;
            p.kids_.push_back(c);
        }
    }
    p.split_ = true;
    ++p.splitGen_;
    ++splitNodes_;
    touch(id);
    for (TerrainNodeId c : p.kids_) touch(c);
    requestsStale_ = true;
    return p.kids_;
}

void Terrain::merge(TerrainNodeId id) {
    if (nodes_[id].isLeaf()) return;
    const Op op(*this);
    dirty3D(id);
    dirtyColumn(id);
    requestsStale_ = true;
    const bool octants = nodes_[id].octants_;
    const ChildIds kids = nodes_[id].kids_;
    for (TerrainNodeId c : kids) {
        merge(c);
        if (octants) unadopt(c);
        else freeNode(c);
    }
    TerrainNode& n = nodes_[id];
    n.childrenInFlight = {};  // unlinked: its goal actor's result is dropped at install
    n.split_ = false;
    ++n.splitGen_;  // a request out for these children is dropped
    --splitNodes_;
    // Its octant nodes stay, as its octants (the view's sub-cube state);
    // planned children only are gone.
    if (!octants) n.kids_.clear();
    touch(id);
    // A draw node again: it keeps its classification (v0.2.16 b4); if it
    // has no meshes, the build meshes it (makeMesh). A certain-water node is
    // a water box again.
    meshAsWaterBox(id);
}

void Terrain::want(TerrainNodeId id, Detail detail, bool eager, bool alwaysFine) {
    const Op op(*this);
    TerrainNode& n = nodes_[id];
    if (n.detail() != detail) dirty3D(id);
    FATAL_UNLESS(n.isRoot() || nodes_[n.parent].detail() != Detail::None, "invariant 4: a wanted node under one not wanted");
    const Intent intent = Intent::wanted(detail, eager, alwaysFine);  // invariant 5: no None here
    if (n.detail() != detail) requestsStale_ = true;
    n.intent_ = intent;
    touch(id);
}

void Terrain::retire(TerrainNodeId id) {
    FATAL_UNLESS(nodes_[id].box.kind == NodeKind::Cube,
                 "a column node retired (the Surveyor merges column nodes at once; release walks only the cube trees)");
    const Op op(*this);
    if (nodes_[id].detail() != Detail::None) dirty3D(id);
    // The node and its subtree (invariant 4: under None, only None).
    std::vector<TerrainNodeId> stack{id};
    while (!stack.empty()) {
        const TerrainNodeId c0 = stack.back();
        TerrainNode& n = nodes_[c0];
        stack.pop_back();
        if (n.detail() != Detail::None) {
            retiring_ = true;
            requestsStale_ = true;
        }
        n.intent_ = Intent::retiring();
        touch(c0);
        for (TerrainNodeId c : n.children()) stack.push_back(c);
    }
}

std::vector<std::string> Terrain::validate() const {
    std::vector<std::string> out;
    // The goal actors' marks and list (v0.2.21 b): every list entry is a
    // registered goal actor not withdrawn, and the mark on its target if
    // the target is alive; every mark names an entry of the list for its
    // target; at most one mark per target (by construction: one field).
    {
        std::set<std::pair<std::uint32_t, std::uint32_t>> listed;
        for (SlabHandle h : inFlight_) {
            if (!requestGoals_.alive(h)) {
                out.emplace_back("in flight: an entry naming a freed goal actor");
                continue;
            }
            const TerrainRequest& g = requestGoals_.get(h);
            listed.insert({h.index, h.generation});
            if (g.withdrawn() || g.state() == GoalState::Unregistered) out.emplace_back("in flight: an entry withdrawn or unregistered");
            if (g.kind == TerrainRequest::Kind::Children) {
                if (splitAlive(g) && !(nodes_[g.target.id].childrenInFlight == h) && g.state() != GoalState::Completed &&
                    g.state() != GoalState::Abandoned)
                    out.emplace_back("in flight: a children request's entry not its parent's mark");
            } else if (alive(g.target) && !(nodes_[g.target.id].inFlight == h) && g.state() != GoalState::Completed &&
                       g.state() != GoalState::Abandoned) {
                out.emplace_back("in flight: a node's entry not its mark");
            }
        }
        auto marked = [&](SlabHandle h, bool set, std::uint32_t id) {
            if (!h.valid()) return;
            if (!listed.count({h.index, h.generation})) {
                out.emplace_back("in flight: a mark not in the list");
                return;
            }
            const TerrainRequest& g = requestGoals_.get(h);
            if ((g.kind == TerrainRequest::Kind::Children) != set || g.target.id != id)
                out.emplace_back("in flight: a mark naming another target's goal actor");
        };
        for (std::uint32_t i = 0; i < nodes_.size(); ++i)
            if (nodes_[i].live) {
                marked(nodes_[i].inFlight, false, i);
                marked(nodes_[i].childrenInFlight, true, i);
                if (nodes_[i].childrenInFlight.valid() && nodes_[i].isLeaf()) out.emplace_back("in flight: an unsplit node with a children mark");
            } else if (nodes_[i].inFlight.valid() || nodes_[i].childrenInFlight.valid()) {
                out.emplace_back("in flight: a freed node with a mark");
            }
    }
    // The secondary indexes (stage 2d): each node in an index exactly when
    // its predicate holds, at the place it records.
    for (std::size_t k = 0; k < kTreeIndexes; ++k) {
        const std::vector<TerrainNodeId>& members = indexes_[k];
        for (std::uint32_t pos = 0; pos < members.size(); ++pos)
            if (members[pos] >= nodes_.size() || nodes_[members[pos]].indexPos_[k] != pos)
                out.emplace_back("index " + std::to_string(k) + ": a member not at the place it records");
        for (TerrainNodeId id = 0; id < nodes_.size(); ++id) {
            const bool in = nodes_[id].indexPos_[k] != TerrainNode::kNotIndexed;
            if (in != inIndex(static_cast<TreeIndex>(k), nodes_[id]))
                out.emplace_back("index " + std::to_string(k) + (in ? ": a member its predicate doesn't hold for" : ": a node its predicate holds for, not a member"));
        }
    }
    auto fail = [&](const char* what, const TerrainNode& n) {
        char line[160];
        std::snprintf(line, sizeof line, "%s (node log2 %d at %lld %lld %lld)", what, n.box.log2Size, static_cast<long long>(n.box.min.x),
                      static_cast<long long>(n.box.min.y), static_cast<long long>(n.box.min.z));
        out.emplace_back(line);
    };
    auto walk = [&](TerrainNodeId root) {
        std::vector<std::pair<TerrainNodeId, bool>> stack{{root, false}};  // and whether an ancestor is not wanted
        while (!stack.empty()) {
            const auto [id, noneAbove] = stack.back();
            stack.pop_back();
            const TerrainNode& n = nodes_[id];
            const bool cube = n.box.kind == NodeKind::Cube;
            // 1 (drawn => installed => meshed => classified), 2 (proven =>
            // uniform) and 5 (eager, always fine => wanted) can't be stored
            // (TerrainNode's made state and Intent; overhaul stage 2a).
            // 3. a split node isn't chunk-sized. A split node the build finds
            // certain is a valid state (owner, 2026-12-09): nothing under it
            // is made or drawn, the point query answers from it, and the
            // next plan merges it. The walk checks for invalid state only,
            // not for configurations the planning happens not to produce.
            if (!n.isLeaf() && n.box.log2Size <= kChunkLog2) fail("3: a split node chunk-sized", n);
            // 4. under detail None, only None.
            if (noneAbove && n.detail() != Detail::None) fail("4: wanted under not wanted", n);
            if (cube) {
                // 6. a drawn node is wanted, or held: a retiring node drawn
                // only under a downgrade's replacement not drawn yet.
                if (n.drawn() && n.detail() == Detail::None) {
                    bool replacement = false;
                    for (TerrainNodeId a = n.parent; a != kNoTerrainNode && !replacement; a = nodes_[a].parent) {
                        const TerrainNode& p = nodes_[a];
                        bool allNone = !p.isLeaf();
                        if (!p.isLeaf())
                            for (TerrainNodeId c : p.children()) allNone = allNone && nodes_[c].detail() == Detail::None;
                        replacement = p.detail() != Detail::None && p.atRungSize() && allNone && !p.drawn();
                    }
                    if (!replacement) fail("6: drawn, neither wanted nor held", n);
                }
                // 7. nothing solid above the surface.
                if (n.classified() && static_cast<double>(n.box.min.z) >= n.surface().high && n.content() != cartographer::Content::Air &&
                    n.content() != cartographer::Content::Water)
                    fail("7: above the surface, neither air nor water", n);
                // 9. meshed only at its rung's size (a draw node or a
                // replacement), a water box, held (split), or retiring.
                if (n.meshed() && n.detail() != Detail::None && !n.atRungSize() && !n.waterBox() && n.isLeaf()) fail("9: meshed but not drawable", n);
                // 15 (octree). seen octants only on a cube node with its data
                // (what was seen of it stays seen while it is held, merged
                // back or meshed again).
                if (seenOctants(id) != 0 && !n.classified()) fail("15: seen octants on a cube node with no data", n);
                // 18 (a split node's octant nodes are its children) holds by
                // construction: one set holds them (overhaul stage 2b).
            } else if (octantsIfAny(id) != nullptr) {
                fail("15: octants on a column node", n);
            }
            if (!n.isLeaf())
                for (TerrainNodeId c : n.children()) stack.push_back({c, noneAbove || n.detail() == Detail::None});
        }
    };
    for (TerrainNodeId r : roots_) walk(r);
    for (TerrainNodeId r : cubeRoots_) {
        walk(r);
        // 8. cube roots lie over loaded column roots.
        const NodeBox& b = nodes_[r].box;
        bool over = false;
        for (TerrainNodeId c : roots_) {
            const NodeBox& cb = nodes_[c].box;
            const std::int64_t cs = std::int64_t{1} << cb.log2Size;
            over = over || (b.min.x >= cb.min.x && b.min.x < cb.min.x + cs && b.min.y >= cb.min.y && b.min.y < cb.min.y + cs);
        }
        if (!over) fail("8: a cube root over no column root", nodes_[r]);
    }
    return out;
}

bool Terrain::anyLeafMade(TerrainNodeId id) const {
    std::vector<TerrainNodeId> stack{id};
    while (!stack.empty()) {
        const TerrainNode& n = nodes_[stack.back()];
        stack.pop_back();
        if (n.classified() && n.box.kind == NodeKind::Cube && (n.box.log2Size == kChunkLog2 || (n.isLeaf() && isCoarse(n.detail()))))
            return true;
        if (!n.isLeaf())
            for (TerrainNodeId c : n.children()) stack.push_back(c);
    }
    return false;
}

void Terrain::discard(TerrainNodeId chunk) {  // any made leaf
    foldSeen(chunk);
    if (evicted_) evicted_(chunk);  // its meshes go (the view's visitor)
    TerrainNode& n = nodes_[chunk];
    n.unclassify();  // its made state gone (invariant 1, checked there)
    touch(chunk);
    dirty3D(chunk);
    clearSeen(chunk);  // invariant 15: only while meshed
}

int Terrain::release(const std::function<bool(TerrainNodeId)>& held) {
    const Op op(*this);  // the indexes hold when it returns (stage 2e)
    if (!retiring_) return 0;
    int released = 0;
    bool pending = false;  // something retiring is still held
    // Held or eager anywhere in the subtree.
    auto holds = [&](TerrainNodeId id) {
        std::vector<TerrainNodeId> stack{id};
        while (!stack.empty()) {
            const TerrainNodeId c = stack.back();
            stack.pop_back();
            const TerrainNode& n = nodes_[c];
            if (n.eager() || held(c)) return true;
            if (!n.isLeaf())
                for (TerrainNodeId k : n.children()) stack.push_back(k);
        }
        return false;
    };
    // Column nodes never retire (Terrain::retire): only the cube trees are walked.
    const std::vector<TerrainNodeId> roots = cubeRoots_;
    std::vector<TerrainNodeId> downgraded;  // coarse nodes whose retiring children were released
    for (TerrainNodeId r : roots) {
        std::vector<TerrainNodeId> stack{r};
        while (!stack.empty()) {
            const TerrainNodeId id = stack.back();
            stack.pop_back();
            const TerrainNode& n = nodes_[id];
            if (n.detail() != Detail::None) {
                if (!n.isLeaf())
                    for (TerrainNodeId c : n.children()) stack.push_back(c);
                continue;
            }
            // The topmost retiring node of its branch.
            if (holds(id)) {
                pending = true;
                continue;
            }
            if (n.isRoot()) {
                removeRoot(id);
                ++released;
                continue;
            }
            const TerrainNodeId parent = n.parent;
            if (!n.isLeaf()) {
                merge(id);
                ++released;
            } else if (n.classified()) {  // a retiring leaf, of any rung
                discard(id);
                ++released;
            }
            if (isCoarse(nodes_[parent].detail())) downgraded.push_back(parent);
        }
    }
    // A coarse leaf to be whose children are all retired and released (a
    // downgrade): merged, so it is drawable (and made as one). After the
    // walk, which may still hold its children.
    for (TerrainNodeId p : downgraded) {
        const TerrainNode& n = nodes_[p];
        if (!n.live || n.isLeaf() || !isCoarse(n.detail())) continue;
        bool all = true;
        for (TerrainNodeId k : n.children()) all = all && nodes_[k].detail() == Detail::None && !holds(k);
        if (all) merge(p);
    }
    retiring_ = pending;
    return released;
}

PlannedAt Terrain::plannedAt(std::int64_t x, std::int64_t y, std::int64_t z) const {
    // The unit cell at the point, as a box, to find the nodes holding it.
    const NodeBox at{NodeKind::Cube, {x, y, z}, 0};
    for (TerrainNodeId r : cubeRoots_) {
        if (!cubeContains(nodes_[r].box, at)) continue;
        TerrainNodeId id = r;
        // The nearest uniform ancestor's answer (v0.2.15 step i): its
        // level's best guess, given where nothing finer is made yet.
        std::optional<PlannedAt> guess;
        for (;;) {
            const TerrainNode& n = nodes_[id];
            // Down the wanted path only: a node not wanted (retiring, or
            // beyond the rungs) and whatever lies under it isn't the plan's.
            if (n.detail() == Detail::None) return {PlannedAnswer::NotPlanned, n.box, id};
            // Air or water: nothing to draw. A certain solid chunk is a draw
            // node like any other (octree step 6e): meshed, its sub-cubes at
            // probes until seen.
            if (n.uniform() && n.content() != cartographer::Content::Solid) {
                const PlannedAt g{PlannedAnswer::Empty, n.box, id};
                if (n.certain() || n.isLeaf() || n.atRungSize()) return g;
                guess = g;
            } else if (n.atRungSize()) {
                // A draw node, or a downgrade's replacement (split, its
                // children retiring): the node the plan draws here.
                return {n.classified() && n.meshed() ? PlannedAnswer::Drawn : PlannedAnswer::Pending, n.box, id};
            } else if (n.isLeaf()) {
                return guess ? *guess : PlannedAt{PlannedAnswer::NotRepresented, n.box, id};  // not split, not drawn
            }
            TerrainNodeId next = kNoTerrainNode;
            for (TerrainNodeId c : n.children())
                if (cubeContains(nodes_[c].box, at)) next = c;
            FATAL_UNLESS(next != kNoTerrainNode, "plannedAt: no child holds a point inside its parent");
            if (!nodes_[next].classified() && guess) return *guess;
            id = next;
        }
    }
    return {};
}

TerrainNodeId Terrain::drawnAt(std::int64_t x, std::int64_t y, std::int64_t z) const {
    const NodeBox at{NodeKind::Cube, {x, y, z}, 0};
    for (TerrainNodeId r : cubeRoots_) {
        if (!cubeContains(nodes_[r].box, at)) continue;
        for (TerrainNodeId id = r; id != kNoTerrainNode;) {
            const TerrainNode& n = nodes_[id];
            if (n.drawn()) return id;
            TerrainNodeId next = kNoTerrainNode;
            if (!n.isLeaf())
                for (TerrainNodeId c : n.children())
                    if (cubeContains(nodes_[c].box, at)) next = c;
            id = next;
        }
    }
    return kNoTerrainNode;
}

std::optional<WalkEnd> Terrain::firstAlong(const WorldPos& from, const glm::dvec3& dir, double reach) const {
    // Built on the two point queries, at each cell's centre (every 64-unit
    // cell lies wholly in one node at or above chunk size); a traversal of
    // the nodes may replace it if its cost shows (owner, 2026-12-09).
    return walkRay(from, dir, reach, [&](const ChunkMin& c) {
        const std::int64_t cx = c.x + 32, cy = c.y + 32, cz = c.z + 32;
        const PlannedAt p = plannedAt(cx, cy, cz);
        switch (p.answer) {
            case PlannedAnswer::Pending: return CellPass::Want;
            case PlannedAnswer::Drawn:
                // A certain solid chunk hides what is behind it.
                return nodes_[p.node].content() == cartographer::Content::Solid ? CellPass::Blocked : CellPass::Clear;
            case PlannedAnswer::Empty: return CellPass::Clear;
            case PlannedAnswer::NotRepresented:
            case PlannedAnswer::NotPlanned: break;
        }
        // Something drawn there saw nothing on the ray, whatever the plan wants.
        return drawnAt(cx, cy, cz) != kNoTerrainNode ? CellPass::Clear : CellPass::Unclear;
    });
}

void Terrain::resolveRequests() {
    requestsStale_ = false;
    // Every want, by the box of the node that held it, in that order (as the
    // table was), placed on the node the plan now has at its point.
    std::map<Key, TerrainWant> all = std::move(orphanWants_);
    orphanWants_.clear();
    const std::vector<TerrainNodeId> holders = indexed(TreeIndex::Wanted);
    for (TerrainNodeId id : holders) {
        all.emplace(key(nodes_[id].box), *nodes_[id].want_);
        setWant(id, std::nullopt);
    }
    for (const auto& [k, r] : all) {
        const PlannedAt p = plannedAt(r.point[0], r.point[1], r.point[2]);
        if (p.answer != PlannedAnswer::Pending) continue;  // made since, or the plan no longer wants it
        TerrainNode& n = nodes_[p.node];
        if (!n.want_) {
            setWant(p.node, r);
            continue;
        }
        // Two wants for the node the plan now has: the stronger reason, the later renewal.
        TerrainWant& m = *n.want_;
        if (m.why == Why::Sweep && r.why != Why::Sweep) m.why = r.why;
        m.seen = std::max(m.seen, r.seen);
        m.first = std::min(m.first, r.first);
    }
}

std::optional<WalkEnd> Terrain::firstVisibleAlong(const WorldPos& from, const glm::dvec3& dir, double reach) const {
    const double len = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    if (len <= 0.0) return std::nullopt;
    const glm::dvec3 u = dir / len, o(from.x, from.y, from.z);
    auto chunk = [&](const glm::dvec3& p) {
        return ChunkMin{static_cast<std::int64_t>(std::floor(p.x / 64.0)) * 64, static_cast<std::int64_t>(std::floor(p.y / 64.0)) * 64,
                        static_cast<std::int64_t>(std::floor(p.z / 64.0)) * 64};
    };
    // Where the ray leaves a box, past it by a hair so the next point is in the next one.
    auto exitOf = [&](const glm::dvec3& lo, double size) {
        double e = std::numeric_limits<double>::infinity();
        for (int a = 0; a < 3; ++a)
            if (u[a] != 0.0) e = std::min(e, ((u[a] > 0.0 ? lo[a] + size : lo[a]) - o[a]) / u[a]);
        return e;
    };
    constexpr double kNudge = 1.0e-3;
    double t = 0.0;
    bool clear = true;
    for (int guard = 0; t <= reach && guard < 4096; ++guard) {
        const glm::dvec3 p = o + u * t;
        const std::int64_t x = static_cast<std::int64_t>(std::floor(p.x)), y = static_cast<std::int64_t>(std::floor(p.y)),
                           z = static_cast<std::int64_t>(std::floor(p.z));
        const PlannedAt pa = plannedAt(x, y, z);
        // An unmade leaf under a drawn node (a held parent, in an upgrade) is on
        // screen already: that node is the made one the ray meets, below.
        if (pa.answer == PlannedAnswer::Pending && drawnAt(x, y, z) == kNoTerrainNode) return WalkEnd{chunk(p), CellPass::Want, clear};
        // The node the ray is in, and whether it holds something drawn.
        TerrainNodeId id = kNoTerrainNode;
        if (pa.answer == PlannedAnswer::Drawn) id = pa.node;
        else if (pa.answer != PlannedAnswer::Empty) id = drawnAt(x, y, z);
        const bool hasBox = pa.box.kind == NodeKind::Cube && pa.answer != PlannedAnswer::NotPlanned;
        const NodeBox box = id != kNoTerrainNode ? nodes_[id].box : pa.box;
        const bool boxed = id != kNoTerrainNode || hasBox;
        double tExit;
        if (boxed) {
            tExit = exitOf({static_cast<double>(box.min.x), static_cast<double>(box.min.y), static_cast<double>(box.min.z)},
                           static_cast<double>(std::int64_t{1} << box.log2Size));
        } else {  // outside what the plan knows: a 64-unit cell at a time
            const ChunkMin c = chunk(p);
            tExit = exitOf({static_cast<double>(c.x), static_cast<double>(c.y), static_cast<double>(c.z)}, 64.0);
            clear = false;
        }
        if (!(tExit > t)) tExit = t;  // a ray grazing the box's edge
        if (id != kNoTerrainNode) {
            const TerrainNode& n = nodes_[id];
            if (!n.occupancy()) return WalkEnd{chunk(p), CellPass::Blocked, clear};  // drawn, nothing to look through
            const double scale = occupancy::kSide / static_cast<double>(std::int64_t{1} << n.box.log2Size);
            const glm::dvec3 lo(static_cast<double>(n.box.min.x), static_cast<double>(n.box.min.y), static_cast<double>(n.box.min.z));
            if (occupancy::blocked(*n.occupancy(), (p - lo) * scale, (o + u * std::min(tExit, reach + 64.0) - lo) * scale))
                return WalkEnd{chunk(p), CellPass::Blocked, clear};
        } else if (pa.answer != PlannedAnswer::Empty) {
            clear = false;  // something unknown here
        }
        t = tExit + kNudge;
    }
    return std::nullopt;
}

bool Terrain::request(std::int64_t x, std::int64_t y, std::int64_t z, Why why, double now) {
    const PlannedAt p = plannedAt(x, y, z);
    if (p.answer != PlannedAnswer::Pending) return false;
    if (TerrainWant* w = wantFor(p.node)) {
        w->seen = now;
        if (w->why == Why::Sweep && why != Why::Sweep) w->why = why;  // a signal wants it too: its priority
        return true;
    }
    if (requestCount() >= kMaxRequests) return false;
    if (why == Why::Sweep) {
        std::size_t sweeping = 0;
        for (TerrainNodeId id : indexed(TreeIndex::Wanted)) sweeping += nodes_[id].want_->why == Why::Sweep ? 1 : 0;
        for (const auto& [k2, r] : orphanWants_) sweeping += r.why == Why::Sweep ? 1 : 0;
        if (sweeping >= kMaxSweepRequests) return false;
    }
    setWant(p.node, TerrainWant{why, now, {x, y, z}});
    return true;
}

void Terrain::expireRequests(double now) {
    const std::vector<TerrainNodeId> holders = indexed(TreeIndex::Wanted);
    for (TerrainNodeId id : holders)
        if (now - nodes_[id].want_->seen > kRequestExpiry) setWant(id, std::nullopt);
    for (auto it = orphanWants_.begin(); it != orphanWants_.end();)
        it = now - it->second.seen > kRequestExpiry ? orphanWants_.erase(it) : std::next(it);
}

bool Terrain::splitAlive(const TerrainRequest& g) const {
    // The parent alive, still split by the split the request was made for.
    return alive(g.target) && !nodes_[g.target.id].isLeaf() && nodes_[g.target.id].splitGen_ == g.split;
}

SlabHandle Terrain::makerOf(TerrainNodeId id) const {
    if (nodes_[id].inFlight.valid()) return nodes_[id].inFlight;
    if (nodes_[id].isRoot() || isOctant(id)) return {};
    const TerrainNode& p = nodes_[nodes_[id].parent];
    if (!p.childrenInFlight.valid()) return {};
    const TerrainRequest& g = requestGoals_.get(p.childrenInFlight);
    for (std::size_t k = 0; k < p.children().size(); ++k)
        if (p.children()[k] == id && (!g.mask || (g.mask & (1u << k)))) return p.childrenInFlight;
    return {};
}

SlabHandle Terrain::registerRequest(TerrainRequest::Kind kind, TerrainNodeId target, SlabHandle dep, GoalPriority rank,
                                    const NodeBox& rankBox) {
    const SlabHandle h = requestGoals_.emplace();
    TerrainRequest& g = requestGoals_.get(h);
    g.self = h;
    g.terrain = this;
    g.kind = kind;
    g.target = ref(target);
    g.sweep = sweepStep_;
    g.rankBox = rankBox;
    ClientTurn turn;
    GoalActor* deps[] = {dep.valid() ? &requestGoals_.get(dep) : nullptr};
    goals_.registerGoal(turn, g, std::span<GoalActor* const>(deps, dep.valid() ? 1 : 0), rank);
    inFlight_.push_back(h);
    return h;
}

SlabHandle Terrain::registerRoot(TerrainNodeId id, SlabHandle dep, GoalPriority rank, const NodeBox& rankBox) {
    TerrainNode& n = nodes_[id];
    FATAL_UNLESS(n.isRoot() && !n.classified() && !n.inFlight.valid(), "a root registered made, or twice");
    // Every column request is the 2D's, whatever it leads to.
    if (n.box.kind == NodeKind::Column) rank = Rank::k2D;
    const SlabHandle h = registerRequest(TerrainRequest::Kind::Root, id, dep, rank,
                                         n.box.kind == NodeKind::Column ? n.box : rankBox);
    TerrainRequest& g = requestGoals_.get(h);
    g.q = Request{Dimension::Terra, n.box};
    // A root drawn whole (unsplit, at its rung's size: octree, unified nodes) is
    // meshed from its own Brick, so the request builds one.
    if (n.box.kind == NodeKind::Cube) g.q.coarseBricks = n.isLeaf() && isCoarse(n.detail());
    g.atRung = {n.atRungSize()};
    nodes_[id].inFlight = h;
    return h;
}

SlabHandle Terrain::registerMesh(TerrainNodeId id, GoalPriority rank) {
    TerrainNode& n = nodes_[id];
    FATAL_UNLESS(n.classified() && n.atRungSize() && !n.meshed() && !n.inFlight.valid(),
                 "meshing a node not classified at its rung's size, meshed, or already in flight");
    const SlabHandle h = registerRequest(TerrainRequest::Kind::Mesh, id, {}, rank, n.box);
    TerrainRequest& g = requestGoals_.get(h);
    g.q = Request{Dimension::Terra, n.box, Produce::Node};
    g.q.coarseBricks = isCoarse(n.detail());
    g.atRung = {true};
    nodes_[id].inFlight = h;
    return h;
}

SlabHandle Terrain::registerChildren(TerrainNodeId id, std::uint32_t mask, SlabHandle dep, GoalPriority rank,
                                     const NodeBox& rankBox) {
    const TerrainNode& n = nodes_[id];
    FATAL_UNLESS((n.classified() ? !n.certain() : dep.valid()) && !n.isLeaf(),
                 "making the children of a node not made (or being made), certain or without them");
    FATAL_UNLESS(!n.childrenInFlight.valid(), "a node's children registered twice");
    if (n.box.kind == NodeKind::Column) rank = Rank::k2D;
    const SlabHandle h = registerRequest(TerrainRequest::Kind::Children, id, dep, rank, rankBox);
    TerrainRequest& g = requestGoals_.get(h);
    g.q = Request{Dimension::Terra, n.box, Produce::Children};
    g.q.childMask = mask;
    g.mask = mask;
    g.split = n.splitGen_;
    // Coarse Bricks when a child being made is a coarse leaf (v0.2.14 step
    // b). The request then builds them for every child above chunk size it
    // makes, so an inner sibling may get one it doesn't need.
    const ChildIds& kids = n.children();
    for (std::size_t k = 0; k < kids.size(); ++k) {
        if (mask && !(mask & (1u << k))) continue;
        const TerrainNode& c = nodes_[kids[k]];
        if (c.isLeaf() && isCoarse(c.detail())) g.q.coarseBricks = true;
        g.atRung.push_back(c.atRungSize());
    }
    nodes_[id].childrenInFlight = h;
    return h;
}

double Terrain::rankCost(const TerrainRequest& g) const {
    return boxDistance(focus_, g.rankBox, g.rankBox.kind == NodeKind::Column);
}

bool Terrain::runOne(BuildStats& stats, bool cube) {
    // Ranked against the focus as it is now (v0.2.22 a): the class, then
    // the nearest; cube requests only while the 3D's share allows.
    GoalActor* a = goals_.pull([this](const GoalActor& x) { return rankCost(static_cast<const TerrainRequest&>(x)); },
                               [cube](const GoalActor& x) {
                                   return cube || static_cast<const TerrainRequest&>(x).q.box.kind == NodeKind::Column;
                               });
    lastRunSweep_ = false;
    if (!a) return false;
    TerrainRequest& g = static_cast<TerrainRequest&>(*a);
    goals_.run(g);
    countRequest(stats, g.q.box, g.ms);
    if (g.sweep) sweepCredit_ -= g.ms;  // the sweep's, charged to its credit
    lastRunSweep_ = g.sweep;
    lastRunCube_ = g.q.box.kind == NodeKind::Cube;
    return true;
}

void Terrain::unmark(const TerrainRequest& g) {
    if (g.kind == TerrainRequest::Kind::Children) {
        if (g.target.id < nodes_.size() && nodes_[g.target.id].childrenInFlight == g.self) nodes_[g.target.id].childrenInFlight = {};
    } else if (g.target.id < nodes_.size() && nodes_[g.target.id].inFlight == g.self) {
        nodes_[g.target.id].inFlight = {};
    }
}

void Terrain::installCompleted(BuildStats& stats) {
    const Op op(*this);  // the indexes hold when it returns (stage 2e)
    // In registration order, so a parent's result lands before its children's.
    for (std::size_t i = 0; i < inFlight_.size();) {
        const SlabHandle h = inFlight_[i];
        TerrainRequest& g = requestGoals_.get(h);
        const GoalState st = g.state();
        if (st == GoalState::Pending || st == GoalState::Running) {
            ++i;
            continue;
        }
        unmark(g);
        if (st == GoalState::Completed) installResult(g, stats);
        inFlight_.erase(inFlight_.begin() + static_cast<std::ptrdiff_t>(i));
        settled_.push_back(h);
    }
    retireSettled();
}

void Terrain::retireSettled() {
    // A goal actor is retired once nothing Pending depends on it: withdrawing
    // it sooner would abandon its dependents by the cascade.
    ClientTurn turn;
    GoalCleanup cleanup(goals_, [this](GoalActor& g) { requestGoals_.free(static_cast<TerrainRequest&>(g).self); });
    for (std::size_t i = 0; i < settled_.size();) {
        TerrainRequest& g = requestGoals_.get(settled_[i]);
        if (g.hasDependents()) {
            ++i;
            continue;
        }
        goals_.withdraw(turn, g);
        cleanup.add(g);
        settled_.erase(settled_.begin() + static_cast<std::ptrdiff_t>(i));
    }
}

void Terrain::dropResult(TerrainRequest& g, BuildStats& stats) {
    // Its target changed or went while it was out: nothing installed, but
    // what it found of the surface is still true.
    for (const NodeData& d : g.data) recordExtremes(d.box(), d.surface());
    ++stats.dropped;
}

void Terrain::deliver(TerrainNodeId id, NodeData& d, NodeMeshes&& m) {
    if (meshVisitor_) meshVisitor_(id, d, std::move(m));
    else if (visitor_) visitor_(id, d);
}

void Terrain::installResult(TerrainRequest& g, BuildStats& stats) {
    if (!alive(g.target)) return dropResult(g, stats);
    const TerrainNodeId id = g.target.id;
    TerrainNode& n = nodes_[id];
    switch (g.kind) {
        case TerrainRequest::Kind::Root:
            if (n.classified()) return dropResult(g, stats);
            if (n.box.kind == NodeKind::Column) {
                n.classify(cartographer::Content::Mixed, false, g.data[0].surface());
                touch(id);
                dirtyColumn(id);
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
            if (!splitAlive(g) || !n.classified() || n.certain()) return dropResult(g, stats);
            const std::vector<TerrainNodeId> kids = n.children();  // install may move the slab
            bool coarse = false;
            std::size_t next = 0;
            for (std::size_t k = 0; k < kids.size(); ++k) {
                if (g.mask && !(g.mask & (1u << k))) continue;
                const TerrainNode& c = nodes_[kids[k]];
                FATAL_UNLESS(next < g.data.size() && g.data[next].box() == c.box, "a request's data not in its children's order");
                if (c.classified() || c.atRungSize() != g.atRung[next]) return dropResult(g, stats);
                coarse = coarse || (c.isLeaf() && isCoarse(c.detail()));
                ++next;
            }
            if (coarse != g.q.coarseBricks) return dropResult(g, stats);
            next = 0;
            for (std::size_t k = 0; k < kids.size(); ++k) {
                if (g.mask && !(g.mask & (1u << k))) continue;
                install(kids[k], g.data[next], std::move(g.meshes[next]), g.occupancy[next], stats);
                ++next;
            }
            return;
        }
    }
}

void Terrain::install(TerrainNodeId c, NodeData& d, NodeMeshes&& m, std::shared_ptr<const occupancy::Grid> occ, BuildStats& stats) {
    TerrainNode& n = nodes_[c];
    const bool remesh = n.classified();  // meshed again (makeMesh): not a second making
    // Classified (invariant 2 refused where the data enters, in classify).
    n.classify(d.content(), d.certain(), d.surface());
    // Its data goes to the view: a column node's always, a cube node's at
    // its rung's size (v0.2.16 b8: column nodes too, so meshed means what
    // it says).
    n.setMeshed(n.box.kind == NodeKind::Column || n.atRungSize());
    // Its occupancy, for the sweep (octree step 6d): a draw node's Brick, as a
    // node's cells at its own size.
    if (n.box.kind == NodeKind::Cube && n.atRungSize() && d.brick())
        n.setOccupancy(occ ? std::move(occ) : std::make_shared<const occupancy::Grid>(occupancy::build(*d.brick())));
    // Invariant 7 (v0.2.16 b8): nothing solid above the surface, so a cube
    // node wholly above its footprint's surface (as its own samples have
    // it) is air or water.
    FATAL_UNLESS(n.box.kind != NodeKind::Cube || static_cast<double>(n.box.min.z) < n.surface().high ||
                     n.content() == cartographer::Content::Air || n.content() == cartographer::Content::Water,
                 "invariant 7: a cube node above the surface that isn't air or water");
    recordExtremes(n.box, n.surface());
    touch(c);
    dirty3D(c);
    dirtyColumn(c);
    certify(c);
    meshAsWaterBox(c);
    // Found certain: nothing under it is made, so no want under it can be
    // served (plannedAt reads it now). Dropped, not left to expire.
    if (n.certain()) {
        auto under = [&](const NodeBox& b) { return b.log2Size < n.box.log2Size && cubeContains(n.box, b); };
        const std::vector<TerrainNodeId> holders = indexed(TreeIndex::Wanted);
        for (TerrainNodeId id : holders)
            if (under(nodes_[id].box)) setWant(id, std::nullopt);
        for (auto it = orphanWants_.begin(); it != orphanWants_.end();) {
            const auto& [x, y, z, log2] = it->first;
            it = under(NodeBox{NodeKind::Cube, {x, y, z}, log2}) ? orphanWants_.erase(it) : std::next(it);
        }
    }
    ++stats.nodesMade;
    if (remesh && wantFor(c)) setWant(c, std::nullopt);
    if (remesh) n.unseen = false;  // meshed again for a replacement or a merge: wanted drawn
    if (n.box.log2Size == kChunkLog2 && d.brick()) ++stats.chunksMade;
    if (n.atDrawSize() && !remesh) {
        // What wanted it (the claim check: every leaf made has a reason).
        const TerrainWant* w = wantFor(c);
        const Why why = n.eager() ? Why::Eager : w ? w->why : swapping_.count(key(n.box)) ? Why::Swap : Why::Untagged;
        swapping_.erase(key(n.box));
        n.unseen = why == Why::Sweep;
        ++madeBy_[static_cast<std::size_t>(why)];
        if (!madeEver_.insert(key(n.box)).second) ++remade_;
        if (w) {
            if (madeWaits_.size() < kMaxMadeWaits)
                madeWaits_.push_back(static_cast<std::uint64_t>(
                    std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - w->first).count()));
            setWant(c, std::nullopt);
        }
    }
    deliver(c, d, std::move(m));
}

std::vector<std::pair<TerrainNodeId, std::uint32_t>> Terrain::candidates2D() const {
    // Every column root unmade and not being made (mask 0), and the made
    // nodes with children left to make, from the index of unmade column
    // nodes (stage 2d): a parent counts if it and every node above it are
    // made and not certain, and nothing is making its children; by box (an
    // order no walk decides). One finder for the build and for idle().
    std::vector<std::pair<TerrainNodeId, std::uint32_t>> roots, sets;
    for (TerrainNodeId r : roots_)
        if (!nodes_[r].classified() && !nodes_[r].inFlight.valid()) roots.push_back({r, 0});
    std::set<TerrainNodeId> parents;
    for (TerrainNodeId c : indexed(TreeIndex::Make2D)) parents.insert(nodes_[c].parent);
    for (TerrainNodeId id : parents) {
        const TerrainNode& n = nodes_[id];
        if (n.childrenInFlight.valid()) continue;  // being made
        bool reachable = true;
        for (TerrainNodeId a = id;; a = nodes_[a].parent) {
            reachable = reachable && nodes_[a].classified() && !nodes_[a].certain();
            if (!reachable || nodes_[a].isRoot()) break;
        }
        if (!reachable) continue;
        const ChildIds& kids = n.children();
        std::uint32_t mask = 0;
        for (std::size_t k = 0; k < kids.size(); ++k)
            if (nodes_[kids[k]].detail() != Detail::None && !nodes_[kids[k]].classified()) mask |= 1u << k;
        if (mask) sets.push_back({id, mask});
    }
    std::sort(sets.begin(), sets.end(), [&](const auto& a, const auto& b) { return key(nodes_[a.first].box) < key(nodes_[b.first].box); });
    roots.insert(roots.end(), sets.begin(), sets.end());
    return roots;
}

bool Terrain::plan2D() {
    // Every column root unmade, and every made node's children left to
    // make, registered (v0.2.22 a); the pull takes the nearest first.
    bool any = false;
    for (const auto& [id, mask] : candidates2D()) {
        if (mask == 0) {
            registerRoot(id, {}, Rank::k2D, nodes_[id].box);
        } else {
            const std::uint32_t all = (1u << nodes_[id].children().size()) - 1;
            registerChildren(id, mask == all ? 0 : mask, {}, Rank::k2D, nodes_[id].box);
        }
        any = true;
    }
    return any;
}

bool Terrain::seenChild(TerrainNodeId id) const {
    const TerrainNode& n = nodes_[id];
    if (n.isRoot() || n.classified() || !n.atDrawSize() || n.detail() == Detail::None) return false;
    if (!nodes_[n.parent].meshed()) return false;  // not under a held node: no swap waits
    return isOctant(id) && n.seen;
}

Terrain::Candidates3D Terrain::candidates3D() const {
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
        while (!nodes_[a].isRoot()) {
            a = nodes_[a].parent;
            if (nodes_[a].certain()) return false;
            heldAbove = heldAbove || nodes_[a].meshed();
        }
        const TerrainNodeId col = columnRootOver(nodes_[a].box);
        return col != kNoTerrainNode && nodes_[col].classified();
    };
    bool heldAbove = false;
    for (TerrainNodeId id : indexed(TreeIndex::Replace3D)) {
        // A downgrade's replacement (v0.2.16 b4): at its rung's size, its
        // children all retiring and some of them drawn; meshed now, so they
        // are held until it is drawn.
        if (!reachable(id, heldAbove)) continue;
        const TerrainNode& n = nodes_[id];
        bool retiring = true, drawnBelow = false;
        std::vector<TerrainNodeId> below(n.children().begin(), n.children().end());
        for (TerrainNodeId c : n.children()) retiring = retiring && nodes_[c].detail() == Detail::None;
        while (retiring && !drawnBelow && !below.empty()) {
            const TerrainNode& b = nodes_[below.back()];
            below.pop_back();
            drawnBelow = b.drawn();
            if (!b.isLeaf())
                for (TerrainNodeId c : b.children()) below.push_back(c);
        }
        if (retiring && drawnBelow) wanted.push_back(id);
    }
    for (TerrainNodeId id : indexed(TreeIndex::Make3D)) {
        // An unmade (or unmeshed) draw leaf, wanted if eager, requested, or,
        // under a held node, an upgrade's seen child (octree step 5: the
        // others get probes).
        if (!reachable(id, heldAbove)) continue;
        const TerrainNode& n = nodes_[id];
        const bool requested = wantAt(id) != nullptr;
        const bool swap = heldAbove && !n.eager() && !requested && seenChild(id);
        if (n.eager() || requested || swap) {
            if (swap) out.swapping.insert(key(n.box));
            wanted.push_back(id);
        }
    }
    return out;
}

bool Terrain::plan3D(BuildStats& stats) {
    // The leaves wanted: unmade drawable leaves of any rung that are eager,
    // or that a request (sample, probe, sweep) wants, not under a certain node; the
    // eager ones first (owner, 2026-12-04: the Surveyor's must-load).
    // Also wanted (v0.2.16 b4): what completes a swap, since a held node
    // draws its area, so no request lands there: the unmade draw nodes
    // under a split node still holding its meshes (an upgrade), and a
    // downgrade's replacement (below).
    // The swap's wants are found again each call (a swap abandoned, its parent
    // merged or retiring, leaves none behind to tag a later node of that box).
    Candidates3D found = candidates3D();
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
    // siblings the others lead to. The sweep's, one chain a build pass, and
    // only while nothing else is wanted and its credit isn't owing: the
    // build's budget counts requests, not the meshing they lead to, so left
    // to the budget the sweep would mesh a frame's worth at once.
    std::vector<std::pair<TerrainNodeId, double>> order;
    for (TerrainNodeId id : wanted) {
        if (anyOther && sweepOnly(id)) continue;
        order.push_back({id, boxDistance(focus_, nodes_[id].box, false)});
    }
    // Eager first, then the nearest, then by box: an order no walk decides
    // (overhaul stage 2d: the build reads indexes, which have none).
    std::sort(order.begin(), order.end(), [&](const auto& a, const auto& b) {
        if (nodes_[a.first].eager() != nodes_[b.first].eager()) return nodes_[a.first].eager();
        if (a.second != b.second) return a.second < b.second;
        return key(nodes_[a.first].box) < key(nodes_[b.first].box);
    });
    if (!anyOther) {
        if (sweepCredit_ < 0.0) return false;  // owing: nothing but the sweep's is wanted, and it waits
        order.resize(1);
    }
    bool any = false;
    sweepStep_ = !anyOther;
    for (const auto& [id, d] : order) {
        (void)d;
        TerrainNode& n = nodes_[id];
        const GoalPriority rank = n.eager() ? Rank::kEager : sweepStep_ ? Rank::kSweep : Rank::kSignal;
        if (n.classified()) {
            if (n.inFlight.valid()) continue;  // being meshed
            // Held meshes (octree step 5): reinstalled by the view, no request.
            n.setMeshed(true);
            touch(id);
            dirty3D(id);
            if (reinstall_ && reinstall_(id)) {
                if (wantFor(id)) setWant(id, std::nullopt);
                ++stats.reinstalled;
                any = true;
                continue;
            }
            nodes_[id].setMeshed(false);
            touch(id);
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

bool Terrain::makeToward(TerrainNodeId leaf, const std::vector<TerrainNodeId>& wanted, GoalPriority rank) {
    const NodeBox& leafBox = nodes_[leaf].box;
    // The column root under it first (the cube work waits for the 2D's
    // root: its surface bounds).
    if (const TerrainNodeId col = columnRootOver(leafBox); col != kNoTerrainNode && !nodes_[col].classified()) {
        if (makerOf(col).valid()) return false;
        registerRoot(col, {}, Rank::k2D, nodes_[col].box);
        return true;
    }
    // The chain from its topmost unmade ancestor down to it, registered at
    // once: each link makes the next node down with the siblings that lead
    // to wanted leaves too, and depends on the link above (coarse to fine by
    // the dependencies; v0.2.21 b). A link already out is attached to, and
    // ranked by this leaf if it is nearer (v0.2.22 a).
    std::vector<TerrainNodeId> path;  // the leaf, up to its root
    for (TerrainNodeId a = leaf;; a = nodes_[a].parent) {
        path.push_back(a);
        if (nodes_[a].isRoot()) break;
    }
    const double leafD = boxDistance(focus_, leafBox, false);
    bool any = false;
    SlabHandle above;  // the goal actor making the node above (none: it is classified)
    for (auto it = path.rbegin(); it != path.rend(); ++it) {
        const TerrainNodeId a = *it;
        if (nodes_[a].classified()) {
            above = {};
            continue;
        }
        if (const SlabHandle m = makerOf(a); m.valid()) {
            TerrainRequest& g = requestGoals_.get(m);
            if (g.state() == GoalState::Pending && g.rankBox.kind == NodeKind::Cube && leafD < rankCost(g)) g.rankBox = leafBox;
            above = m;
            continue;
        }
        if (nodes_[a].isRoot()) {
            above = registerRoot(a, {}, rank, leafBox);
            any = true;
            continue;
        }
        const TerrainNodeId p = nodes_[a].parent;
        // Its set already being made without it: this chain waits for that
        // one's install (a replacement is v0.2.22 b's).
        if (nodes_[p].childrenInFlight.valid()) return any;
        const std::vector<TerrainNodeId>& kids = nodes_[p].children();
        std::uint32_t mask = 0;
        for (std::size_t k = 0; k < kids.size(); ++k) {
            if (nodes_[kids[k]].classified()) continue;
            if (kids[k] == a) mask |= 1u << k;
            for (TerrainNodeId w : wanted)
                if (cubeContains(nodes_[kids[k]].box, nodes_[w].box)) {
                    mask |= 1u << k;
                    break;
                }
        }
        above = registerChildren(p, mask, above, rank, leafBox);
        any = true;
    }
    return any;
}

bool Terrain::makeLeaf(TerrainNodeId leaf, BuildStats& stats) {
    const Op op(*this);  // the indexes hold when it returns (stage 2e)
    for (int guard = 0; guard < 32 && !nodes_[leaf].classified(); ++guard) {
        // A certain ancestor ends it: nothing below to make.
        for (TerrainNodeId a = leaf; !nodes_[a].isRoot();) {
            a = nodes_[a].parent;
            if (nodes_[a].certain()) return false;
        }
        makeToward(leaf, {}, Rank::kSignal);
        // Run inline to the end, then installed (parents first).
        while (runOne(stats)) {
        }
        installCompleted(stats);
    }
    return nodes_[leaf].classified();
}

bool Terrain::registerWanted(BuildStats& stats) {
    bool any = plan2D();
    // The 3D waits for the 2D's roots under it (makeToward), not for the
    // whole 2D: the pull ranks the 2D's first.
    any = plan3D(stats) || any;
    return any;
}

BuildStats Terrain::build(double budgetMs, double budget3DMs) {
    const Op op(*this);  // the indexes hold when it returns (stage 2e)
    ZoneScopedN("terrain.build");
    if (requestsStale_) resolveRequests();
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
            if (lastRunSweep_) break;  // the sweep's one request this call, charged to its credit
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

std::size_t Terrain::bytes() const {
    // A node's children's ids are in place (ChildIds), so the slab is the whole of it.
    return nodes_.size() * sizeof(TerrainNode);
}


std::uint64_t Terrain::mosaicDigest() const {
    std::vector<std::array<std::uint64_t, 6>> rows;
    auto bits = [](double v) {
        std::uint64_t u;
        std::memcpy(&u, &v, sizeof u);
        return u;
    };
    for (TerrainNodeId id = 0; id < nodes_.size(); ++id) {
        const TerrainNode& n = nodes_[id];
        if (!n.live) continue;
        const bool octant = isOctant(id);
        const std::uint64_t octantIndex = octant ? static_cast<std::uint64_t>(octantIndexOf(id)) : 0;
        const std::uint64_t flags = (n.box.kind == NodeKind::Cube ? 1u : 0u) | (n.classified() ? 2u : 0u) | (n.proven() ? 4u : 0u) |
                                    (n.meshed() ? 8u : 0u) | (n.drawn() ? 16u : 0u) | (n.isLeaf() ? 32u : 0u) |
                                    (octant ? 64u : 0u) | (n.eager() ? 128u : 0u) | (n.alwaysFine() ? 256u : 0u) |
                                    (static_cast<std::uint64_t>(n.detail()) << 16) | (static_cast<std::uint64_t>(n.content()) << 24) |
                                    (static_cast<std::uint64_t>(n.box.log2Size) << 32) | (octantIndex << 40);
        rows.push_back({static_cast<std::uint64_t>(n.box.kind), static_cast<std::uint64_t>(n.box.log2Size),
                        static_cast<std::uint64_t>(n.box.min.x), static_cast<std::uint64_t>(n.box.min.y),
                        static_cast<std::uint64_t>(n.box.min.z), mix64(flags ^ mix64(bits(n.surface().low) ^ mix64(bits(n.surface().high))))});
    }
    std::sort(rows.begin(), rows.end());
    std::uint64_t h = mix64(rows.size());
    for (const auto& r : rows)
        for (std::uint64_t v : r) h = mix64(h ^ v);
    return h;
}
