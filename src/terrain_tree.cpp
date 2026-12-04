// The terrain tree (terrain_tree.h).

#include "terrain_tree.h"

#include <algorithm>
#include <variant>

#include "fatal.h"
#include "profiling.h"

using namespace cartographer;

namespace {

bool footprintContains(const NodeBox& outer, const NodeBox& inner) {
    const std::int64_t s = std::int64_t{1} << outer.log2Size;
    return inner.min.x >= outer.min.x && inner.min.x < outer.min.x + s && inner.min.y >= outer.min.y &&
           inner.min.y < outer.min.y + s;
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

bool Terrain::over(const NodeBox& b) const {
    if (!editedLeaf_) return false;
    if (b.kind == NodeKind::Column) return footprintContains(b, *editedLeaf_);
    const std::int64_t s = std::int64_t{1} << b.log2Size;
    return footprintContains(b, *editedLeaf_) && editedLeaf_->min.z >= b.min.z && editedLeaf_->min.z < b.min.z + s;
}

void Terrain::setEditedLeaf(std::optional<NodeBox> chunk) {
    editedLeaf_ = chunk;
    for (TerrainNode& n : nodes_)
        if (n.live) n.edited = over(n.box);
}

Result Terrain::generate(const Request& q, const NodeData* root, const NodeData* self) {
    // The planner's inline executor stands in for a goal actor's turn until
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
    chunkTops_.erase(id);
    if (auto it = transient_.find(id); it != transient_.end()) {
        transientBytes_ -= it->second.bytes();
        transient_.erase(it);
    }
    nodes_[id].live = false;
    freeNodes_.push_back(id);
    --liveNodes_;
}

TerrainNodeId Terrain::loadRoot(std::int64_t x, std::int64_t y) {
    const std::int64_t mask = (std::int64_t{1} << kRootLog2) - 1;
    FATAL_UNLESS((x & mask) == 0 && (y & mask) == 0, "a root off the 2^17 grid");
    for (TerrainNodeId r : roots_)
        if (nodes_[r].box.min.x == x && nodes_[r].box.min.y == y) return r;
    ZoneScopedN("terrain.loadRoot");
    const NodeBox box{NodeKind::Column, {x, y, 0}, kRootLog2};
    Result data = generate({Dimension::Terra, box}, nullptr);
    const TerrainNodeId id = allocNode();
    TerrainNode& n = nodes_[id];
    n.box = box;
    n.surface = data.nodes()[0].surface();
    n.edited = over(box);
    if (visitor_) visitor_(id, data.nodes()[0]);
    rootData_.emplace_back(id, std::move(data));
    roots_.push_back(id);
    return id;
}

void Terrain::evictRoot(TerrainNodeId root) {
    FATAL_UNLESS(nodes_[root].live && nodes_[root].isRoot(), "evicting a node that isn't a loaded root");
    merge(root);
    rootData_.erase(std::remove_if(rootData_.begin(), rootData_.end(), [&](const auto& e) { return e.first == root; }),
                    rootData_.end());
    roots_.erase(std::remove(roots_.begin(), roots_.end(), root), roots_.end());
    freeNode(root);
}

const NodeData& Terrain::rootData(TerrainNodeId root) const {
    for (const auto& [id, r] : rootData_)
        if (id == root) return r.nodes()[0];
    fatal("rootData: not a loaded root");
}

SiblingSetId Terrain::split(TerrainNodeId id, const Keep& keep, std::uint32_t mask) {
    ZoneScopedN("terrain.split");
    FATAL_UNLESS(nodes_[id].live && nodes_[id].isLeaf(), "splitting a node that already has children");
    FATAL_UNLESS(nodes_[id].splittable(), "splitting a certain node or a chunk-sized leaf");
    const NodeBox box = nodes_[id].box;
    Request q{Dimension::Terra, box, Produce::Children, box.kind};
    q.childMask = mask;
    return make(id, q, keep);
}

SiblingSetId Terrain::convert(TerrainNodeId id, std::int64_t zMin, std::int64_t zMax, const Keep& keep, std::uint32_t mask) {
    ZoneScopedN("terrain.convert");
    FATAL_UNLESS(nodes_[id].live && nodes_[id].isLeaf(), "converting a node that already has children");
    FATAL_UNLESS(nodes_[id].box.kind == NodeKind::Column, "converting a node that is already 3D");
    FATAL_UNLESS(nodes_[id].box.log2Size <= kCubeCeilingLog2, "converting a column above the 2^13 cube ceiling");
    Request q{Dimension::Terra, nodes_[id].box, Produce::Convert, NodeKind::Cube, zMin, zMax};
    q.childMask = mask;
    return make(id, q, keep);
}

void Terrain::dropTransient() {
    transient_.clear();
    transientBytes_ = 0;
}

SiblingSetId Terrain::make(TerrainNodeId id, const Request& q, const Keep& keep) {
    TerrainNodeId root = id;
    while (!nodes_[root].isRoot()) root = nodes_[root].parent;
    // The node's own data, if this pass kept it, as the starting point.
    std::optional<NodeData> self;
    if (auto it = transient_.find(id); it != transient_.end()) {
        transientBytes_ -= it->second.bytes();
        self.emplace(std::move(it->second));
        transient_.erase(it);
    }
    std::vector<NodeData> data = generate(q, &rootData(root), self ? &*self : nullptr).release();
    self.reset();
    const SiblingSetId set = allocSet();
    sets_[set].parent = id;
    // Every box of the request is a child; those the mask left out unmade.
    std::size_t next = 0;  // the made boxes' data, in the same order
    for (const NodeBox& b : outputBoxes(q)) {
        const TerrainNodeId c = allocNode();
        nodes_[c].box = b;
        nodes_[c].parent = id;
        nodes_[c].edited = over(b);
        sets_[set].nodes.push_back(c);
        if (next < data.size() && data[next].box() == b) {
            install(c, data[next], keep);
            ++next;
        } else {
            nodes_[c].made = false;
        }
    }
    FATAL_UNLESS(next == data.size(), "a request's data not in its boxes' order");
    peakTransientBytes_ = std::max(peakTransientBytes_, transientBytes_);
    nodes_[id].children = set;
    return set;  // the rest of the data (fields and Bricks) is dropped here
}

void Terrain::install(TerrainNodeId c, NodeData& d, const Keep& keep) {
    TerrainNode& n = nodes_[c];
    n.made = true;
    n.certainty = d.certainty();
    n.surface = d.surface();
    if (!d.chunkTops().empty()) chunkTops_[c] = d.chunkTops();
    if (visitor_) visitor_(c, d);
    if (keep && d.certainty() == cartographer::Certainty::Mixed && keep(d.box()) && !d.fields().empty()) {
        transientBytes_ += d.bytes();
        transient_.emplace(c, std::move(d));
    }
}

void Terrain::makeNode(TerrainNodeId id) {
    ZoneScopedN("terrain.makeNode");
    FATAL_UNLESS(nodes_[id].live && !nodes_[id].made, "making a node that is already made");
    TerrainNodeId root = id;
    while (!nodes_[root].isRoot()) root = nodes_[root].parent;
    std::vector<NodeData> data = generate({Dimension::Terra, nodes_[id].box}, &rootData(root)).release();
    install(id, data[0], {});
    peakTransientBytes_ = std::max(peakTransientBytes_, transientBytes_);
}

void Terrain::unmake(TerrainNodeId id) {
    TerrainNode& n = nodes_[id];
    FATAL_UNLESS(n.live && n.made && n.isLeaf() && !n.isRoot(), "unmaking a node that isn't a made leaf below a root");
    if (unmadeVisitor_) unmadeVisitor_(id);
    if (auto it = transient_.find(id); it != transient_.end()) {
        transientBytes_ -= it->second.bytes();
        transient_.erase(it);
    }
    chunkTops_.erase(id);
    n.made = false;
    n.certainty = cartographer::Certainty::Mixed;
    n.surface = {};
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
}

std::size_t Terrain::bytes() const {
    std::size_t b = nodes_.capacity() * sizeof(TerrainNode) + sets_.capacity() * sizeof(SiblingSet);
    for (const SiblingSet& s : sets_) b += s.nodes.capacity() * sizeof(TerrainNodeId);
    for (const auto& [id, r] : rootData_) b += r.nodes()[0].bytes();
    return b;
}

std::vector<TerrainNodeId> TerrainTestAccess::nodesHoldingData(const Terrain& t) {
    std::vector<TerrainNodeId> out;
    for (const auto& [id, r] : t.rootData_) out.push_back(id);
    return out;
}
