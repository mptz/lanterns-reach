// The terrain trees (terrain_tree.h).

#include "terrain_tree.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <variant>

#include "cartographer/terra_toy.h"
#include "fatal.h"
#include "profiling.h"

using namespace cartographer;

namespace {

constexpr std::int64_t kChunk = std::int64_t{1} << kChunkLog2;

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

// One request's cost, by its node's kind and size.
void countRequest(BuildStats& stats, const NodeBox& box, std::chrono::steady_clock::time_point t0) {
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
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

Result Terrain::generate(const Request& q, const NodeData* root, const NodeData* self) {
    // The tree's inline executor stands in for a goal actor's turn until
    // the Dispenser (versions.md, Stand-ins in v0.2).
    const EntryScope turn;
    for (int attempt = 0; attempt < 2; ++attempt) {
        auto out = cart_.generate(q, root, self);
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
        auto out = cart_.estimateSurface(x, y, kProbeWavelength);
        if (const double* h = std::get_if<double>(&out)) return *h;
        for (const KeyId& k : std::get<NeedsKeys>(out).keys) cart_.giveKey(k, deriver_.derive(k));
    }
    fatal("the Cartographer still needs keys after they were given");
}

TerrainNodeId Terrain::allocNode() {
    TerrainNodeId id;
    if (!freeNodes_.empty()) {
        id = freeNodes_.back();
        freeNodes_.pop_back();
        nodes_[id] = TerrainNode{};
    } else {
        id = static_cast<TerrainNodeId>(nodes_.size());
        nodes_.emplace_back();
    }
    nodes_[id].live = true;
    ++liveNodes_;
    return id;
}

SiblingSetId Terrain::allocSet() {
    SiblingSetId id;
    if (!freeSets_.empty()) {
        id = freeSets_.back();
        freeSets_.pop_back();
        sets_[id] = SiblingSet{};
    } else {
        id = static_cast<SiblingSetId>(sets_.size());
        sets_.emplace_back();
    }
    sets_[id].live = true;
    ++liveSets_;
    return id;
}

void Terrain::freeNode(TerrainNodeId id) {
    FATAL_UNLESS(nodes_[id].live && nodes_[id].isLeaf(), "evicting a node that has children");
    if (evicted_) evicted_(id);
    dropKept(id);
    nodes_[id].live = false;
    freeNodes_.push_back(id);
    --liveNodes_;
}

void Terrain::dropKept(TerrainNodeId id) {
    if (auto it = transient_.find(id); it != transient_.end()) {
        transientBytes_ -= it->second.bytes();
        transient_.erase(it);
    }
}

TerrainNodeId Terrain::addColumnRoot(std::int64_t x, std::int64_t y) {
    const std::int64_t mask = (std::int64_t{1} << kRootLog2) - 1;
    FATAL_UNLESS((x & mask) == 0 && (y & mask) == 0, "a root off the 2^17 grid");
    for (TerrainNodeId r : roots_)
        if (nodes_[r].box.min.x == x && nodes_[r].box.min.y == y) return r;
    const TerrainNodeId id = allocNode();
    nodes_[id].box = {NodeKind::Column, {x, y, 0}, kRootLog2};
    roots_.push_back(id);
    idle_ = false;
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
    const TerrainNodeId id = allocNode();
    nodes_[id].box = cube;
    cubeRoots_.push_back(id);
    idle_ = false;
    return id;
}

TerrainNodeId Terrain::columnRootOver(const NodeBox& b) const {
    for (TerrainNodeId r : roots_)
        if (footprintContains(nodes_[r].box, b)) return r;
    return kNoTerrainNode;
}

void Terrain::removeRoot(TerrainNodeId root) {
    TerrainNode& n = nodes_[root];
    FATAL_UNLESS(n.live && n.isRoot(), "removing a node that isn't a root");
    const NodeBox box = n.box;
    merge(root);
    if (box.kind == NodeKind::Column) {
        for (TerrainNodeId c : cubeRoots_) FATAL_UNLESS(!footprintContains(box, nodes_[c].box), "removing a column root under a cube root");
        rootData_.erase(std::remove_if(rootData_.begin(), rootData_.end(), [&](const auto& e) { return e.first == root; }),
                        rootData_.end());
        roots_.erase(std::remove(roots_.begin(), roots_.end(), root), roots_.end());
        // Its chunk columns' estimates go with it.
        for (auto it = tops_.begin(); it != tops_.end();) {
            const NodeBox col{NodeKind::Column, {it->first.first, it->first.second, 0}, kChunkLog2};
            it = footprintContains(box, col) ? tops_.erase(it) : std::next(it);
        }
    } else {
        cubeRoots_.erase(std::remove(cubeRoots_.begin(), cubeRoots_.end(), root), cubeRoots_.end());
    }
    freeNode(root);
}

const NodeData& Terrain::rootData(TerrainNodeId root) const {
    for (const auto& [id, r] : rootData_)
        if (id == root) return r.nodes()[0];
    fatal("rootData: not a made column root");
}

SiblingSetId Terrain::addChildren(TerrainNodeId id) {
    const TerrainNode& n = nodes_[id];
    FATAL_UNLESS(n.live && n.isLeaf(), "adding children to a node that has them");
    FATAL_UNLESS(n.box.log2Size > kChunkLog2 && !n.certain(), "adding children to a certain node or a chunk-sized leaf");
    const NodeBox box = n.box;
    if (n.leafData) {  // its meshes go; it stays made, as its children's parent
        if (evicted_) evicted_(id);
        nodes_[id].leafData = false;
    }
    const SiblingSetId set = allocSet();
    sets_[set].parent = id;
    for (const NodeBox& b : outputBoxes({Dimension::Terra, box, Produce::Children})) {
        const TerrainNodeId c = allocNode();
        nodes_[c].box = b;
        nodes_[c].parent = id;
        sets_[set].nodes.push_back(c);
    }
    nodes_[id].children = set;
    idle_ = false;
    return set;
}

void Terrain::merge(TerrainNodeId id) {
    const SiblingSetId set = nodes_[id].children;
    if (set == kNoSiblingSet) return;
    for (TerrainNodeId c : sets_[set].nodes) {
        merge(c);
        freeNode(c);
    }
    sets_[set].live = false;
    sets_[set].nodes.clear();
    freeSets_.push_back(set);
    --liveSets_;
    nodes_[id].children = kNoSiblingSet;
    dropKept(id);
    // Made as an inner node, now a drawable leaf: made again as one.
    const TerrainNode& n = nodes_[id];
    if (n.made && !n.certain() && !n.leafData && n.drawable()) unmake(id);
}

void Terrain::setIntent(TerrainNodeId id, Detail detail, bool eager) {
    TerrainNode& n = nodes_[id];
    if (detail == Detail::None && n.detail != Detail::None) retiring_ = true;
    n.detail = detail;
    n.eager = eager;
}

bool Terrain::anyLeafMade(TerrainNodeId id) const {
    std::vector<TerrainNodeId> stack{id};
    while (!stack.empty()) {
        const TerrainNode& n = nodes_[stack.back()];
        stack.pop_back();
        if (n.made && n.box.kind == NodeKind::Cube && (n.box.log2Size == kChunkLog2 || (n.isLeaf() && isCoarse(n.detail))))
            return true;
        if (!n.isLeaf())
            for (TerrainNodeId c : sets_[n.children].nodes) stack.push_back(c);
    }
    return false;
}

void Terrain::unmake(TerrainNodeId chunk) {  // any made leaf
    if (evicted_) evicted_(chunk);  // its meshes go (the view's visitor)
    dropKept(chunk);
    TerrainNode& n = nodes_[chunk];
    n.made = false;
    n.leafData = false;
    n.certainty = cartographer::Certainty::Mixed;
    n.surface = {};
}

int Terrain::release(const std::function<bool(TerrainNodeId)>& held) {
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
            if (n.eager || held(c)) return true;
            if (!n.isLeaf())
                for (TerrainNodeId k : sets_[n.children].nodes) stack.push_back(k);
        }
        return false;
    };
    // Column nodes inside 3D tiles (v0.2.14): released at once, nothing held.
    for (TerrainNodeId r : roots_) {
        std::vector<TerrainNodeId> stack{r};
        while (!stack.empty()) {
            const TerrainNodeId id = stack.back();
            stack.pop_back();
            const TerrainNode& n = nodes_[id];
            if (n.detail == Detail::None) {
                if (n.made && !n.isRoot()) {
                    if (!n.isLeaf()) merge(id);
                    unmake(id);
                    ++released;
                }
                continue;
            }
            if (!n.isLeaf())
                for (TerrainNodeId c : sets_[n.children].nodes) stack.push_back(c);
        }
    }
    const std::vector<TerrainNodeId> roots = cubeRoots_;
    std::vector<TerrainNodeId> downgraded;  // coarse nodes whose retiring children were released
    for (TerrainNodeId r : roots) {
        std::vector<TerrainNodeId> stack{r};
        while (!stack.empty()) {
            const TerrainNodeId id = stack.back();
            stack.pop_back();
            const TerrainNode& n = nodes_[id];
            if (n.detail != Detail::None) {
                if (!n.isLeaf())
                    for (TerrainNodeId c : sets_[n.children].nodes) stack.push_back(c);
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
            } else if (n.made) {  // a retiring leaf, of any rung
                unmake(id);
                ++released;
            }
            if (isCoarse(nodes_[parent].detail)) downgraded.push_back(parent);
        }
    }
    // A coarse leaf to be whose children are all retired and released (a
    // downgrade): merged, so it is drawable (and made as one). After the
    // walk, which may still hold its children.
    for (TerrainNodeId p : downgraded) {
        const TerrainNode& n = nodes_[p];
        if (!n.live || n.isLeaf() || !isCoarse(n.detail)) continue;
        bool all = true;
        for (TerrainNodeId k : sets_[n.children].nodes) all = all && nodes_[k].detail == Detail::None && !holds(k);
        if (all) merge(p);
    }
    retiring_ = pending;
    return released;
}

LeafAt Terrain::leafAt(std::int64_t x, std::int64_t y, std::int64_t z) const {
    // The unit cell at the point, as a box, to find the nodes holding it.
    const NodeBox at{NodeKind::Cube, {x, y, z}, 0};
    for (TerrainNodeId r : cubeRoots_) {
        if (!cubeContains(nodes_[r].box, at)) continue;
        TerrainNodeId id = r;
        for (;;) {
            const TerrainNode& n = nodes_[id];
            if (n.detail == Detail::None) return {};  // retiring, or under 2D tiles: not to be made
            if (n.certain()) return {n.certainty == cartographer::Certainty::Solid ? ChunkState::Solid : ChunkState::Air, n.box};
            if (n.drawable()) return {n.made ? ChunkState::Made : ChunkState::Unmade, n.box};
            if (n.isLeaf()) return {};  // not split and not drawn
            TerrainNodeId next = kNoTerrainNode;
            for (TerrainNodeId c : sets_[n.children].nodes)
                if (cubeContains(nodes_[c].box, at)) next = c;
            if (next == kNoTerrainNode) return {};
            id = next;
        }
    }
    return {};
}

bool Terrain::want(std::int64_t x, std::int64_t y, std::int64_t z, Why why, double now) {
    const LeafAt leaf = leafAt(x, y, z);
    if (leaf.state != ChunkState::Unmade) return false;
    const Key k = key(leaf.box);
    if (auto it = wanted_.find(k); it != wanted_.end()) {
        it->second.seen = now;
        return true;
    }
    if (wanted_.size() >= kMaxWanted) return false;
    wanted_.emplace(k, Wanted{why, now});
    idle_ = false;  // something to make
    return true;
}

void Terrain::expireWanted(double now) {
    for (auto it = wanted_.begin(); it != wanted_.end();)
        it = now - it->second.seen > kWantedExpiry ? wanted_.erase(it) : std::next(it);
}

bool Terrain::guessed(const NodeBox& c) const {
    if (c.log2Size != kChunkLog2) return false;  // the guesses are chunks'
    if (guesses_.topChunks) {
        const auto top = topChunk(c.min.x, c.min.y);
        if (top && static_cast<std::int64_t>(*top) * kChunk == c.min.z) return true;
    }
    return false;
}

std::optional<std::int32_t> Terrain::topChunk(std::int64_t x, std::int64_t y) const {
    const auto it = tops_.find({x, y});
    if (it == tops_.end()) return std::nullopt;
    return it->second.chunk;
}

void Terrain::makeRoot(TerrainNodeId id, BuildStats& stats) {
    ZoneScopedN("terrain.makeRoot");
    const auto t0 = std::chrono::steady_clock::now();
    const NodeBox box = nodes_[id].box;
    if (box.kind == NodeKind::Column) {
        Result data = generate({Dimension::Terra, box}, nullptr);
        TerrainNode& n = nodes_[id];
        n.made = true;
        n.surface = data.nodes()[0].surface();
        if (visitor_) visitor_(id, data.nodes()[0]);
        rootData_.emplace_back(id, std::move(data));
    } else {
        std::vector<NodeData> data = generate({Dimension::Terra, box}, &rootData(columnRootOver(box))).release();
        install(id, data[0], stats);
    }
    countRequest(stats, box, t0);
}

void Terrain::makeChildren(TerrainNodeId id, std::uint32_t mask, BuildStats& stats) {
    ZoneScopedN("terrain.makeChildren");
    const auto t0 = std::chrono::steady_clock::now();
    const NodeBox box = nodes_[id].box;
    FATAL_UNLESS(nodes_[id].made && !nodes_[id].certain() && !nodes_[id].isLeaf(), "making the children of a node not made, certain or without them");
    Request q{Dimension::Terra, box, Produce::Children};
    q.childMask = mask;
    // Coarse Bricks when a child being made is a coarse leaf (v0.2.14 step
    // b). The request then builds them for every child above chunk size it
    // makes, so an inner sibling may get one it doesn't need.
    {
        const std::vector<TerrainNodeId>& kids = sets_[nodes_[id].children].nodes;
        for (std::size_t k = 0; k < kids.size(); ++k) {
            if (mask && !(mask & (1u << k))) continue;
            const TerrainNode& c = nodes_[kids[k]];
            if (c.isLeaf() && isCoarse(c.detail)) q.coarseBricks = true;
        }
    }
    const auto kept = transient_.find(id);
    std::vector<NodeData> data =
        generate(q, &rootData(columnRootOver(box)), kept == transient_.end() ? nullptr : &kept->second).release();
    const std::vector<TerrainNodeId> kids = sets_[nodes_[id].children].nodes;  // install may move the slab
    std::size_t next = 0;
    for (std::size_t k = 0; k < kids.size(); ++k) {
        if (mask && !(mask & (1u << k))) continue;
        FATAL_UNLESS(!nodes_[kids[k]].made && next < data.size() && data[next].box() == nodes_[kids[k]].box,
                     "a request's data not in its children's order, or a child made twice");
        install(kids[k], data[next++], stats);
    }
    bool all = true;
    for (TerrainNodeId c : kids) all = all && nodes_[c].made;
    if (all) dropKept(id);  // its children start from their own data now
    countRequest(stats, box, t0);
}

void Terrain::install(TerrainNodeId c, NodeData& d, BuildStats& stats) {
    TerrainNode& n = nodes_[c];
    n.made = true;
    n.leafData = n.atLeafRung();
    n.certainty = d.certainty();
    n.surface = d.surface();
    ++stats.nodesMade;
    // Its chunk columns' top chunks: the lowest upper bound so far.
    if (!d.chunkTops().empty()) {
        const int k = 1 << (n.box.log2Size - kChunkLog2);
        for (int b = 0; b < k; ++b)
            for (int a = 0; a < k; ++a) {
                const std::int32_t t = d.chunkTops()[static_cast<std::size_t>(a + k * b)];
                const auto at = std::make_pair(n.box.min.x + a * kChunk, n.box.min.y + b * kChunk);
                auto [it, fresh] = tops_.try_emplace(at, Top{t, n.box.log2Size});
                if (!fresh) it->second = {std::min(it->second.chunk, t), std::min(it->second.log2, n.box.log2Size)};
            }
    }
    if (n.box.log2Size == kChunkLog2 && d.brick()) ++stats.chunksMade;
    if (n.atLeafRung()) {
        // What wanted it (the claim check: every leaf made has a reason).
        const auto w = wanted_.find(key(n.box));
        const Why why = n.eager ? Why::Eager : guessed(n.box) ? Why::Guess : w != wanted_.end() ? w->second.why : Why::Untagged;
        ++madeBy_[static_cast<std::size_t>(why)];
        if (!madeEver_.insert(key(n.box)).second) ++remade_;
        if (w != wanted_.end()) wanted_.erase(w);
    }
    if (visitor_) visitor_(c, d);
    // Kept for its children, if it has some to make.
    if (!n.isLeaf() && !n.certain() && !d.fields().empty() && transientBytes_ + d.bytes() <= kTransientCap) {
        transientBytes_ += d.bytes();
        transient_.emplace(c, std::move(d));
        peakTransientBytes_ = std::max(peakTransientBytes_, transientBytes_);
    }
}

bool Terrain::step2D(BuildStats& stats) {
    // A column root first (nearest), then the nearest made node with
    // children left to make.
    TerrainNodeId best = kNoTerrainNode;
    double bestD = std::numeric_limits<double>::infinity();
    for (TerrainNodeId r : roots_)
        if (!nodes_[r].made) {
            const double d = boxDistance(focus_, nodes_[r].box, true);
            if (d < bestD) best = r, bestD = d;
        }
    if (best != kNoTerrainNode) {
        makeRoot(best, stats);
        return true;
    }
    std::uint32_t bestMask = 0;
    std::vector<TerrainNodeId> stack(roots_.begin(), roots_.end());
    while (!stack.empty()) {
        const TerrainNodeId id = stack.back();
        stack.pop_back();
        const TerrainNode& n = nodes_[id];
        if (!n.made || n.isLeaf() || n.certain()) continue;
        const std::vector<TerrainNodeId>& kids = sets_[n.children].nodes;
        std::uint32_t mask = 0;
        for (std::size_t k = 0; k < kids.size(); ++k)
            if (nodes_[kids[k]].detail == Detail::None) continue;  // inside a 3D tile: not made (v0.2.14)
            else if (!nodes_[kids[k]].made) mask |= 1u << k;
            else stack.push_back(kids[k]);
        if (!mask) continue;
        const double d = boxDistance(focus_, n.box, true);
        if (d < bestD) best = id, bestD = d, bestMask = mask;
    }
    if (best == kNoTerrainNode) return false;
    const std::uint32_t all = (1u << sets_[nodes_[best].children].nodes.size()) - 1;
    makeChildren(best, bestMask == all ? 0 : bestMask, stats);
    return true;
}

bool Terrain::step3D(BuildStats& stats) {
    // The leaves wanted: unmade drawable leaves of any rung that are eager,
    // or that a guess or a signal wants, not under a certain node; the
    // eager ones first (owner, 2026-12-04: the Surveyor's must-load).
    std::vector<TerrainNodeId> wanted;
    bool anyEager = false;
    std::vector<TerrainNodeId> stack;
    for (TerrainNodeId r : cubeRoots_) {
        const TerrainNodeId col = columnRootOver(nodes_[r].box);
        if (col == kNoTerrainNode || !nodes_[col].made) continue;  // its column root first (the 2D's)
        stack.push_back(r);
    }
    while (!stack.empty()) {
        const TerrainNodeId id = stack.back();
        stack.pop_back();
        const TerrainNode& n = nodes_[id];
        if (n.certain() || n.detail == Detail::None) continue;
        if (!n.isLeaf()) {
            for (TerrainNodeId c : sets_[n.children].nodes) stack.push_back(c);
            continue;
        }
        if (n.made || !n.drawable()) continue;
        if (n.eager || guessed(n.box) || wanted_.count(key(n.box))) {
            wanted.push_back(id);
            anyEager = anyEager || n.eager;
        }
    }
    if (wanted.empty()) return false;
    TerrainNodeId best = wanted.front();
    double bestD = std::numeric_limits<double>::infinity();
    for (TerrainNodeId id : wanted) {
        if (anyEager && !nodes_[id].eager) continue;
        const double d = boxDistance(focus_, nodes_[id].box, false);
        if (d < bestD) best = id, bestD = d;
    }
    makeToward(best, wanted, stats);
    return true;
}

void Terrain::makeToward(TerrainNodeId leaf, const std::vector<TerrainNodeId>& wanted, BuildStats& stats) {
    // The column root under it first (cube requests read its fields).
    if (const TerrainNodeId col = columnRootOver(nodes_[leaf].box); col != kNoTerrainNode && !nodes_[col].made) {
        makeRoot(col, stats);
        return;
    }
    // Its topmost unmade ancestor (coarse to fine), made with the siblings
    // that lead to wanted leaves too.
    TerrainNodeId a = leaf;
    while (!nodes_[a].isRoot() && !nodes_[nodes_[a].parent].made) a = nodes_[a].parent;
    if (nodes_[a].isRoot()) {
        makeRoot(a, stats);
        return;
    }
    const TerrainNodeId p = nodes_[a].parent;
    const std::vector<TerrainNodeId>& kids = sets_[nodes_[p].children].nodes;
    std::uint32_t mask = 0;
    for (std::size_t k = 0; k < kids.size(); ++k) {
        if (nodes_[kids[k]].made) continue;
        if (kids[k] == a) mask |= 1u << k;
        for (TerrainNodeId w : wanted)
            if (cubeContains(nodes_[kids[k]].box, nodes_[w].box)) {
                mask |= 1u << k;
                break;
            }
    }
    makeChildren(p, mask, stats);
}

bool Terrain::makeLeaf(TerrainNodeId leaf, BuildStats& stats) {
    for (int guard = 0; guard < 32 && !nodes_[leaf].made; ++guard) {
        // A certain ancestor ends it: nothing below to make.
        for (TerrainNodeId a = leaf; !nodes_[a].isRoot();) {
            a = nodes_[a].parent;
            if (nodes_[a].certain()) return false;
        }
        makeToward(leaf, {}, stats);
    }
    return nodes_[leaf].made;
}

BuildStats Terrain::build(double budgetMs, double budget3DMs) {
    ZoneScopedN("terrain.build");
    BuildStats stats;
    bool more2D = true, more3D = true;
    for (;;) {
        if (stats.milliseconds >= budgetMs) break;
        if (!step2D(stats)) {
            more2D = false;
            break;
        }
    }
    if (!more2D) {
        const double start3D = stats.milliseconds;
        for (;;) {
            if (stats.milliseconds >= budgetMs || stats.milliseconds - start3D >= budget3DMs) break;
            if (!step3D(stats)) {
                more3D = false;
                break;
            }
        }
    }
    idle_ = !more2D && !more3D;
    if (idle_) {
        transient_.clear();  // nothing left to make from it
        transientBytes_ = 0;
    }
    stats.idle = idle_;
    return stats;
}

std::size_t Terrain::bytes() const {
    std::size_t b = nodes_.capacity() * sizeof(TerrainNode) + sets_.capacity() * sizeof(SiblingSet);
    for (const SiblingSet& s : sets_) b += s.nodes.capacity() * sizeof(TerrainNodeId);
    for (const auto& [id, r] : rootData_) b += r.nodes()[0].bytes();
    b += tops_.size() * (sizeof(Top) + 48);  // about, with the map's nodes
    return b;
}

std::vector<TerrainNodeId> TerrainTestAccess::nodesHoldingData(const Terrain& t) {
    std::vector<TerrainNodeId> out;
    for (const auto& [id, r] : t.rootData_) out.push_back(id);
    for (const auto& [id, d] : t.transient_) out.push_back(id);
    return out;
}
