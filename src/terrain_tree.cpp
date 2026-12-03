// The terrain tree (terrain_tree.h).

#include "terrain_tree.h"

#include <algorithm>
#include <cmath>
#include <variant>

#include "fatal.h"
#include "log.h"
#include "profiling.h"

using namespace cartographer;

namespace {

constexpr std::int64_t kRootSize = std::int64_t{1} << kRootLog2;

std::int64_t floorTo(double v, std::int64_t step) {
    return static_cast<std::int64_t>(std::floor(v / static_cast<double>(step))) * step;
}
std::int64_t ceilTo(double v, std::int64_t step) {
    return static_cast<std::int64_t>(std::ceil(v / static_cast<double>(step))) * step;
}

// The distance from p to the box [lo, hi] (0 inside).
double distanceTo(const WorldPos& p, const glm::dvec3& lo, const glm::dvec3& hi) {
    const double dx = std::max({lo.x - p.x, 0.0, p.x - hi.x});
    const double dy = std::max({lo.y - p.y, 0.0, p.y - hi.y});
    const double dz = std::max({lo.z - p.z, 0.0, p.z - hi.z});
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

bool footprintContains(const NodeBox& outer, const NodeBox& inner) {
    const std::int64_t s = std::int64_t{1} << outer.log2Size;
    return inner.min.x >= outer.min.x && inner.min.x < outer.min.x + s && inner.min.y >= outer.min.y &&
           inner.min.y < outer.min.y + s;
}

}  // namespace

Terrain::Terrain(const std::string& seed, TerrainRules rules)
    : deriver_(*[&] {
          const auto s = WorldSeed::fromString(seed);
          FATAL_UNLESS(s.has_value(), "a world seed that isn't ASCII (normalisation is undecided)");
          return s;
      }(),
               Dimension::Terra),
      rules_(rules) {}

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

Result Terrain::generate(const Request& q, const NodeData* root) {
    // The planner's inline executor stands in for a goal actor's turn until
    // the Dispenser (versions.md, Stand-ins in v0.2).
    const EntryScope turn;
    for (int attempt = 0; attempt < 2; ++attempt) {
        auto out = cart_.generate(q, root);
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
    FATAL_UNLESS(nodes_[id].live && nodes_[id].isLeaf(), "evicting a node that has descendants");
    nodes_[id].live = false;
    freeNodes_.push_back(id);
    --liveNodes_;
}

std::vector<TerrainNodeId> Terrain::loadRoots(const WorldPos& viewpoint) {
    ZoneScopedN("terrain.loadRoots");
    viewpoint_ = viewpoint;
    // Roots whose footprint lies within the view radius of the viewpoint.
    std::vector<std::pair<std::int64_t, std::int64_t>> want;
    const std::int64_t cx = floorTo(viewpoint.x, kRootSize), cy = floorTo(viewpoint.y, kRootSize);
    for (std::int64_t y = cy - kRootSize; y <= cy + kRootSize; y += kRootSize)
        for (std::int64_t x = cx - kRootSize; x <= cx + kRootSize; x += kRootSize) {
            const WorldPos flat{viewpoint.x, viewpoint.y, 0.0};
            const double d = distanceTo(flat, {static_cast<double>(x), static_cast<double>(y), 0.0},
                                        {static_cast<double>(x + kRootSize), static_cast<double>(y + kRootSize), 0.0});
            if (d < static_cast<double>(kRootSize)) want.emplace_back(x, y);
        }
    // Evict roots no longer wanted, their trees first.
    std::vector<TerrainNodeId> kept;
    for (TerrainNodeId r : roots_) {
        const auto& b = nodes_[r].box;
        if (std::find(want.begin(), want.end(), std::make_pair(b.min.x, b.min.y)) != want.end()) {
            kept.push_back(r);
            continue;
        }
        coarsen(r);
        rootData_.erase(std::remove_if(rootData_.begin(), rootData_.end(), [&](const auto& e) { return e.first == r; }),
                        rootData_.end());
        freeNode(r);
    }
    // Load the new ones.
    for (const auto& [x, y] : want) {
        if (std::any_of(kept.begin(), kept.end(), [&](TerrainNodeId r) { return nodes_[r].box.min.x == x && nodes_[r].box.min.y == y; }))
            continue;
        const NodeBox box{NodeKind::Column, {x, y, 0}, kRootLog2};
        Result data = generate({Dimension::Terra, box}, nullptr);
        const TerrainNodeId id = allocNode();
        TerrainNode& n = nodes_[id];
        n.box = box;
        n.surface = data.nodes()[0].surface();
        n.edited = over(box);
        if (visitor_) visitor_(id, data.nodes()[0]);
        rootData_.emplace_back(id, std::move(data));
        kept.push_back(id);
    }
    // In order: y, then x.
    std::sort(kept.begin(), kept.end(), [&](TerrainNodeId a, TerrainNodeId b) {
        const auto &ba = nodes_[a].box.min, &bb = nodes_[b].box.min;
        return ba.y != bb.y ? ba.y < bb.y : ba.x < bb.x;
    });
    roots_ = kept;
    return roots_;
}

const NodeData& Terrain::rootData(TerrainNodeId root) const {
    for (const auto& [id, r] : rootData_)
        if (id == root) return r.nodes()[0];
    fatal("rootData: not a loaded root");
}

Terrain::ChildPlan Terrain::planChildren(TerrainNodeId id) const {
    const TerrainNode& n = nodes_[id];
    if (n.box.kind == NodeKind::Cube) return {NodeKind::Cube};
    const int childLog2 = n.box.log2Size - 1;
    if (childLog2 > kCubeCeilingLog2) return {NodeKind::Column};
    const std::int64_t s = std::int64_t{1} << n.box.log2Size, cs = std::int64_t{1} << childLog2;
    // The relief band: from the crust's reach below the surface's lowest
    // point to the ramp above its highest.
    const double lo = n.surface.low - rules_.crustReach, hi = n.surface.high + n.surface.ramp;
    const glm::dvec3 bandLo{static_cast<double>(n.box.min.x), static_cast<double>(n.box.min.y), lo};
    const glm::dvec3 bandHi{static_cast<double>(n.box.min.x + s), static_cast<double>(n.box.min.y + s), hi};
    const bool near = distanceTo(viewpoint_, bandLo, bandHi) <= rules_.cubeRadius;  // rule 1
    const bool edited = editedLeaf_ && footprintContains(n.box, *editedLeaf_);      // rule 3
    if (!near && !edited) return {NodeKind::Column};
    ChildPlan p{NodeKind::Cube, floorTo(lo, cs), ceilTo(hi, cs)};
    if (edited) {
        p.zMin = std::min(p.zMin, floorTo(static_cast<double>(editedLeaf_->min.z), cs));
        p.zMax = std::max(p.zMax, ceilTo(static_cast<double>(editedLeaf_->min.z + 64), cs));
    }
    // A request makes at most kMaxChildStack layers; keep the stack about the
    // surface (relief taller than that at a node's size doesn't occur in Terra).
    if ((p.zMax - p.zMin) / cs > kMaxChildStack) {
        LOG_WARN(World, "terrain: relief of %lld units over a %lld-unit node clipped to %lld layers",
                 static_cast<long long>(p.zMax - p.zMin), static_cast<long long>(s), static_cast<long long>(kMaxChildStack));
        p.zMax = p.zMin + kMaxChildStack * cs;
    }
    return p;
}

SiblingSetId Terrain::refine(TerrainNodeId id) {
    ZoneScopedN("terrain.refine");
    FATAL_UNLESS(nodes_[id].live && nodes_[id].isLeaf(), "refining a node that already has children");
    FATAL_UNLESS(nodes_[id].refinable(), "refining a certain node or a chunk-sized leaf");
    TerrainNodeId root = id;
    while (!nodes_[root].isRoot()) root = nodes_[root].parent;
    const ChildPlan plan = planChildren(id);
    const Request q{Dimension::Terra, nodes_[id].box, Produce::Children, plan.kind, plan.zMin, plan.zMax};
    const Result data = generate(q, &rootData(root));
    const SiblingSetId set = allocSet();
    sets_[set].parent = id;
    for (const NodeData& d : data.nodes()) {
        const TerrainNodeId c = allocNode();
        TerrainNode& n = nodes_[c];
        n.box = d.box();
        n.certainty = d.certainty();
        n.surface = d.surface();
        n.parent = id;
        n.edited = over(d.box());
        sets_[set].nodes.push_back(c);
        if (visitor_) visitor_(c, d);
    }
    nodes_[id].children = set;
    return set;  // `data` (fields and Bricks) is dropped here
}

void Terrain::coarsen(TerrainNodeId id) {
    const SiblingSetId set = nodes_[id].children;
    if (set == kNoSiblingSet) return;
    for (TerrainNodeId c : sets_[set].nodes) {
        coarsen(c);
        freeNode(c);
    }
    sets_[set].live = false;
    sets_[set].nodes.clear();
    freeSets_.push_back(set);
    --liveSets_;
    nodes_[id].children = kNoSiblingSet;
}

std::vector<TerrainNodeId> TerrainTestAccess::nodesHoldingData(const Terrain& t) {
    std::vector<TerrainNodeId> out;
    for (const auto& [id, r] : t.rootData_) out.push_back(id);
    return out;
}
