// The terrain trees (terrain_tree.h).

#include "terrain_tree.h"

#include "hash.h"

#include <algorithm>
#include <map>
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


}  // namespace

bool Terrain::install(TerrainNodeId c, const NodeData& d, std::shared_ptr<const occupancy::Grid> occ) {
    const Op op(*this);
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
    return remesh;
}

void Terrain::installColumnRoot(TerrainNodeId id, const SurfaceBounds& s) {
    const Op op(*this);
    nodes_[id].classify(cartographer::Content::Mixed, false, s);
    touch(id);
    dirtyColumn(id);
}

void Terrain::setMeshed(TerrainNodeId id, bool meshed) {
    const Op op(*this);
    nodes_[id].setMeshed(meshed);
    touch(id);
    dirty3D(id);
}

void Terrain::dropOrphanWantsIf(const std::function<bool(const Key&, const TerrainWant&)>& drop) {
    for (auto it = orphanWants_.begin(); it != orphanWants_.end();) it = drop(it->first, it->second) ? orphanWants_.erase(it) : std::next(it);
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
    // Some neighbour across a face lets the viewer see in: at one of the
    // face's 64-unit cells' centres, the planned answer (plannedAt) is Empty,
    // or Drawn and not solid. Walked per face (v0.2.22: one descent over the
    // nodes touching the face, in place of a descent from the root for every
    // point), deciding at each node exactly as plannedAt does: so the answer
    // is plannedAt's at every point, with each node visited once.
    const std::int64_t s = std::int64_t{1} << b.log2Size;
    const std::int64_t cells = std::max<std::int64_t>(1, s >> kChunkLog2), step = s / cells;
    const std::array<std::int64_t, 3> lo{b.min.x, b.min.y, b.min.z};
    auto coord = [](const NodeBox& n, int axis) { return axis == 0 ? n.min.x : axis == 1 ? n.min.y : n.min.z; };
    // Whether [from, to) along `axis` holds one of the face's points.
    auto holdsPoint = [&](int axis, std::int64_t from, std::int64_t to) {
        const std::int64_t base = lo[static_cast<std::size_t>(axis)] + step / 2;
        std::int64_t k = from <= base ? 0 : (from - base + step - 1) / step;
        return k < cells && base + k * step < to;
    };
    for (int axis = 0; axis < 3; ++axis) {
        const int u = (axis + 1) % 3, v = (axis + 2) % 3;
        const std::int64_t uLo = lo[static_cast<std::size_t>(u)], vLo = lo[static_cast<std::size_t>(v)];
        for (const std::int64_t at : {lo[static_cast<std::size_t>(axis)] - 1, lo[static_cast<std::size_t>(axis)] + s}) {
            // The part of a node's box on the face: none, or a rectangle
            // holding at least one of its points.
            auto onFace = [&](const NodeBox& n) {
                const std::int64_t ns = std::int64_t{1} << n.log2Size;
                const std::int64_t a0 = coord(n, axis);
                if (at < a0 || at >= a0 + ns) return false;
                const std::int64_t u0 = std::max(uLo, coord(n, u)), u1 = std::min(uLo + s, coord(n, u) + ns);
                const std::int64_t v0 = std::max(vLo, coord(n, v)), v1 = std::min(vLo + s, coord(n, v) + ns);
                return u0 < u1 && v0 < v1 && holdsPoint(u, u0, u1) && holdsPoint(v, v0, v1);
            };
            // plannedAt's descent, over every node on the face at once; true
            // if some point's answer lets the viewer see in.
            std::vector<std::pair<TerrainNodeId, bool>> stack;  // and whether a uniform ancestor's guess (Empty) stands
            for (TerrainNodeId r : cubeRoots_)
                if (onFace(nodes_[r].box)) stack.push_back({r, false});
            while (!stack.empty()) {
                const auto [id, guess] = stack.back();
                stack.pop_back();
                const TerrainNode& n = nodes_[id];
                if (n.detail() == Detail::None) continue;  // NotPlanned
                bool guessHere = guess;
                if (n.uniform() && n.content() != cartographer::Content::Solid) {
                    if (n.certain() || n.isLeaf() || n.atRungSize()) return true;  // Empty
                    guessHere = true;
                } else if (n.atRungSize()) {
                    if (n.classified() && n.meshed() && n.content() != cartographer::Content::Solid) return true;  // Drawn, not solid
                    continue;  // Drawn solid, or Pending
                } else if (n.isLeaf()) {
                    if (guessHere) return true;  // the guess: Empty
                    continue;                    // NotRepresented
                }
                for (TerrainNodeId c : n.children()) {
                    if (!onFace(nodes_[c].box)) continue;
                    if (!nodes_[c].classified() && guessHere) return true;  // the guess: Empty
                    stack.push_back({c, guessHere});
                }
            }
        }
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
    roots_.push_back(ColumnId(id));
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
    cubeRoots_.push_back(CubeId(id));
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
    // The finest made column node whose footprint holds the whole of b's:
    // down only to children no smaller than b (v0.2.23 a: a check of the
    // world found a 1,024-unit cube node answered by the 512-unit column at
    // its corner, footprintContains comparing minimum corners only).
    TerrainNodeId best = kNoTerrainNode;
    for (TerrainNodeId id = columnRootOver(b); id != kNoTerrainNode && nodes_[id].classified();) {
        best = id;
        if (nodes_[id].isLeaf()) break;
        TerrainNodeId next = kNoTerrainNode;
        for (TerrainNodeId c : nodes_[id].children())
            if (nodes_[c].box.log2Size >= b.log2Size && footprintContains(nodes_[c].box, b)) next = c;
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
        roots_.erase(std::remove(roots_.begin(), roots_.end(), ColumnId(root)), roots_.end());
    } else {
        cubeRoots_.erase(std::remove(cubeRoots_.begin(), cubeRoots_.end(), CubeId(root)), cubeRoots_.end());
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
    // Its octant nodes, if it was meshed, become the children (each fresh:
    // its generation moves on, so a request out for it is dropped).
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
    // (A request out for its children is dropped at install: each child it
    // makes was freed or reset, a new generation.)
    n.split_ = false;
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
        // The node's state too, so a report says what it was, not only where.
        static const char* const kDetail[] = {"None", "Full", "Coarse2", "Coarse4", "Coarse8", "Coarse16"};
        static const char* const kContent[] = {"mixed", "air", "water", "solid"};
        const auto d = static_cast<std::size_t>(n.detail()), c = static_cast<std::size_t>(n.content());
        char line[256];
        std::snprintf(line, sizeof line, "%s (node log2 %d at %lld %lld %lld: %s, %s%s%s, %s%s%s)", what, n.box.log2Size,
                      static_cast<long long>(n.box.min.x), static_cast<long long>(n.box.min.y), static_cast<long long>(n.box.min.z),
                      d < 6 ? kDetail[d] : "?", n.classified() ? (c < 4 ? kContent[c] : "?") : "unmade", n.proven() ? " proven" : "",
                      n.eager() ? ", eager" : "", n.drawn() ? "drawn" : n.installed() ? "installed" : n.meshed() ? "meshed" : "not meshed",
                      n.isLeaf() ? ", a leaf" : ", split", !n.isRoot() && nodes_[n.parent].octants_ ? ", an octant" : "");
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
            // certain is a valid state: nothing under it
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
                // 9. meshed only at its rung's size (a draw node, a certain
                // leaf at any size, or a replacement), a water box, held
                // (split), or retiring.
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
    const std::vector<TerrainNodeId> roots(cubeRoots_.begin(), cubeRoots_.end());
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
    // the nodes may replace it if its cost shows.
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




















bool Terrain::seenChild(TerrainNodeId id) const {
    const TerrainNode& n = nodes_[id];
    if (n.isRoot() || n.classified() || !n.atDrawSize() || n.detail() == Detail::None) return false;
    if (!nodes_[n.parent].meshed()) return false;  // not under a held node: no swap waits
    return isOctant(id) && n.seen;
}







std::size_t Terrain::bytes() const {
    // A node's children's ids are in place (ChildIds), so the slab is the whole of it.
    return nodes_.size() * sizeof(TerrainNode);
}


void Terrain::setDataDigest(TerrainNodeId id, const NodeDataDigest& d) {
    TerrainNode& n = nodes_[id];
    FATAL_UNLESS(n.made_.has_value(), "a data digest on a node not made");
    n.made_->data = d;
}

void Terrain::checkWorld(WorldReport& r) const {
    using cartographer::Content;
    auto where = [&](const TerrainNode& n) {
        char line[160];
        std::snprintf(line, sizeof line, "%s node log2 %d at %lld %lld %lld (%s%s)", n.box.kind == NodeKind::Cube ? "cube" : "column",
                      n.box.log2Size, static_cast<long long>(n.box.min.x), static_cast<long long>(n.box.min.y),
                      static_cast<long long>(n.box.min.z), cartographer::contentName(n.content()), n.proven() ? ", proven" : "");
        return std::string(line);
    };
    auto spacing = [](const TerrainNode& n) { return static_cast<double>(std::int64_t{1} << n.box.log2Size) / kGridSamples; };
    // Bounds across levels: how far a finer node's sampled surface range
    // reaches past a coarser one's over it, in the coarser one's spacings;
    // none past an exact range, at most the strata's margin past a sampled one.
    struct Over {
        long checked = 0, past = 0;
        double max = 0.0;
    };
    std::map<std::string, Over> over;  // by the pair's kinds and the coarser one's size
    auto within = [&](const TerrainNode& fine, const TerrainNode& coarse, const char* pair) {
        const cartographer::SurfaceBounds &f = fine.surface(), &c = coarse.surface();
        const double reach = std::max({0.0, c.low - f.low, f.high - c.high});
        Over& o = over[std::string(pair) + ", the coarser of log2 " + std::to_string(coarse.box.log2Size)];
        ++o.checked;
        if (c.exact) {
            if (reach > 0.0) r.failures.push_back("bounds: " + where(fine) + " reaches " + std::to_string(reach) + " past the exact range of " + where(coarse));
            return;
        }
        const double spacings = reach / spacing(coarse);
        o.max = std::max(o.max, spacings);
        if (spacings > kStratumPadSpacings) {
            ++o.past;
            r.failures.push_back("bounds: " + where(fine) + " reaches " + std::to_string(spacings) + " spacings past " + where(coarse) +
                                 " (the margin is " + std::to_string(kStratumPadSpacings) + ")");
        }
    };
    std::map<int, std::pair<long, long>> hidden;  // an unproven uniform parent's children of another content, by its size: (other, checked)
    long belowNotSolid = 0;
    for (TerrainNodeId id = 0; id < nodes_.size(); ++id) {
        const TerrainNode& n = nodes_[id];
        if (!n.live || !n.classified()) continue;
        const bool cube = n.box.kind == NodeKind::Cube;
        if (!n.isRoot() && nodes_[n.parent].classified()) {
            const TerrainNode& p = nodes_[n.parent];
            within(n, p, cube ? "cube in cube" : "column in column");
            if (p.uniform() && !p.proven()) {
                auto& h = hidden[p.box.log2Size];
                ++h.second;
                if (n.content() != p.content()) ++h.first;
            }
        }
        // A proven node's made descendants share its content.
        if (n.certain())
            for (std::vector<TerrainNodeId> below(n.children().begin(), n.children().end()); !below.empty();) {
                const TerrainNode& d = nodes_[below.back()];
                below.pop_back();
                if (!d.classified()) continue;
                if (!d.uniform() || d.content() != n.content())
                    r.failures.push_back("proven: " + where(d) + " under " + where(n));
                for (TerrainNodeId c : d.children()) below.push_back(c);
            }
        if (!cube) continue;
        const double z0 = static_cast<double>(n.box.min.z), z1 = z0 + static_cast<double>(std::int64_t{1} << n.box.log2Size);
        // The declared limits: no water wholly above the sea; air above the ceiling.
        if (n.content() == Content::Water && z0 >= cartographer::terra::kSeaLevel) r.failures.push_back("water above the sea: " + where(n));
        if (z0 >= cartographer::terra::kSurfaceCeiling && n.content() != Content::Air) r.failures.push_back("not air above the ceiling: " + where(n));
        // Against the column's surface over it, both ways, with the margin.
        const TerrainNodeId col = columnOver(n.box);
        if (col == kNoTerrainNode) continue;
        const TerrainNode& c = nodes_[col];
        within(n, c, "cube under column");
        const double pad = kStratumPadSpacings * spacing(c);
        if (z0 >= c.surface().high + pad && n.content() != Content::Air && n.content() != Content::Water)
            r.failures.push_back("above the 2D's surface, neither air nor water: " + where(n));
        // Below it, a chunk not solid has cave in it (the caves carve,
        // v0.2.15 g); a coarse node's rock stays Mixed by design: counted.
        if (z1 <= c.surface().low - pad && n.box.log2Size == kChunkLog2 && n.content() != Content::Solid) ++belowNotSolid;
    }
    for (const auto& [what, o] : over) {
        char line[200];
        std::snprintf(line, sizeof line, "bounds, %s: %ld pairs, at most %.2f spacings past (the margin %.1f), %ld past it", what.c_str(),
                      o.checked, o.max, kStratumPadSpacings, o.past);
        r.measurements.emplace_back(line);
    }
    for (const auto& [log2, h] : hidden)
        r.measurements.push_back("unproven uniform parents of log2 " + std::to_string(log2) + ": " + std::to_string(h.first) + " of " +
                                 std::to_string(h.second) + " made children of another content");
    r.measurements.push_back("chunks wholly below the 2D's surface with cave in them: " + std::to_string(belowNotSolid));
}

std::uint64_t Terrain::treesDigest() const {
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

// ---- The two trees (stage 4f): their typed operations over the store.
ColumnId TerrainTree::addRoot(std::int64_t x, std::int64_t y) { return t_.column(t_.addColumnRoot(x, y)); }
void TerrainTree::removeRoot(ColumnId root) { t_.removeRoot(root); }
const std::vector<ColumnId>& TerrainTree::roots() const { return t_.roots_; }
void TerrainTree::installRoot(ColumnId root, const SurfaceBounds& s) { t_.installColumnRoot(root, s); }
ColumnId TerrainTree::rootUnder(const NodeBox& b) const {
    const TerrainNodeId id = t_.columnRootOver(b);
    return id == kNoTerrainNode ? ColumnId{} : t_.column(id);
}
ColumnId TerrainTree::over(const NodeBox& b) const {
    const TerrainNodeId id = t_.columnOver(b);
    return id == kNoTerrainNode ? ColumnId{} : t_.column(id);
}

CubeId Octree::addRoot(const NodeBox& cube) { return t_.cube(t_.addCubeRoot(cube)); }
void Octree::removeRoot(CubeId root) { t_.removeRoot(root); }
const std::vector<CubeId>& Octree::roots() const { return t_.cubeRoots_; }
void Octree::certify(CubeId id) { t_.certify(id); }
void Octree::retire(CubeId id) { t_.retire(id); }
ColumnIds TerrainTree::children(ColumnId id) const {
    const ChildIds& c = t_.node(id).children();
    return ColumnIds(c.begin(), c.size());
}
CubeIds Octree::octantsOf(CubeId id) { return CubeIds(t_.octantsOf(id).data(), 8); }
std::optional<CubeIds> Octree::octantsIfAny(CubeId id) const {
    if (const auto* o = t_.octantsIfAny(id)) return CubeIds(o->data(), 8);
    return std::nullopt;
}
CubeIds Octree::octants(CubeId id) const {
    const auto* o = t_.octantsIfAny(id);
    FATAL_UNLESS(o != nullptr, "the octant nodes of a cube node that has none");
    return CubeIds(o->data(), 8);
}
CubeIds Octree::children(CubeId id) const {
    const ChildIds& c = t_.node(id).children();
    return CubeIds(c.begin(), c.size());
}
bool Octree::isOctant(TerrainNodeId id) const { return t_.isOctant(id); }
int Octree::octantIndexOf(CubeId octant) const { return t_.octantIndexOf(octant); }
std::uint8_t Octree::seenOctants(CubeId id) const { return t_.seenOctants(id); }
void Octree::reportSeen(CubeId octant) { t_.reportSeen(octant); }
void Octree::clearSeen(CubeId id, std::uint8_t keep) { t_.clearSeen(id, keep); }
PlannedAt Octree::plannedAt(std::int64_t x, std::int64_t y, std::int64_t z) const { return t_.plannedAt(x, y, z); }
TerrainNodeId Octree::drawnAt(std::int64_t x, std::int64_t y, std::int64_t z) const { return t_.drawnAt(x, y, z); }
std::optional<WalkEnd> Octree::firstAlong(const WorldPos& from, const glm::dvec3& dir, double reach) const { return t_.firstAlong(from, dir, reach); }
std::optional<WalkEnd> Octree::firstVisibleAlong(const WorldPos& from, const glm::dvec3& dir, double reach) const {
    return t_.firstVisibleAlong(from, dir, reach);
}
