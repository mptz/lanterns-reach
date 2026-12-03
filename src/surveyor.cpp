// The Surveyor (surveyor.h).

#include "surveyor.h"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "fatal.h"
#include "log.h"
#include "profiling.h"

using namespace cartographer;

namespace {

constexpr std::int64_t kRootSize = std::int64_t{1} << kRootLog2;

double boxDistance(const WorldPos& p, double x0, double y0, double z0, double x1, double y1, double z1) {
    const double dx = std::max({x0 - p.x, 0.0, p.x - x1});
    const double dy = std::max({y0 - p.y, 0.0, p.y - y1});
    const double dz = std::max({z0 - p.z, 0.0, p.z - z1});
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

std::int64_t floorTo(double v, std::int64_t step) {
    return static_cast<std::int64_t>(std::floor(v / static_cast<double>(step))) * step;
}
std::int64_t ceilTo(double v, std::int64_t step) {
    return static_cast<std::int64_t>(std::ceil(v / static_cast<double>(step))) * step;
}

double nodeSize(const TerrainNode& n) { return static_cast<double>(std::int64_t{1} << n.box.log2Size); }

}  // namespace

double Surveyor::distanceTo(const TerrainNode& n) const {
    const double s = nodeSize(n);
    const double x0 = static_cast<double>(n.box.min.x), y0 = static_cast<double>(n.box.min.y);
    if (n.box.kind == NodeKind::Cube) {
        const double z0 = static_cast<double>(n.box.min.z);
        return boxDistance(viewpoint_, x0, y0, z0, x0 + s, y0 + s, z0 + s);
    }
    // A column covers every height, but its terrain lies in its surface band.
    return boxDistance(viewpoint_, x0, y0, n.surface.low, x0 + s, y0 + s, n.surface.high + n.surface.ramp);
}

double Surveyor::allowedSpacing(double d) const {
    if (d < rules_.realBlocks) return 1.0;
    if (d < rules_.rung2) return 2.0;
    if (d < rules_.handover) return 4.0;
    return d / rules_.levelK;
}

bool Surveyor::wantsSplit(const TerrainNode& n) const {
    if (!n.splittable()) return false;
    if (n.edited) return true;  // the edited leaf is full detail
    return nodeSize(n) / kGridSamples > allowedSpacing(distanceTo(n));
}

bool Surveyor::wantsConvert(const TerrainNode& n) const {
    if (n.box.kind != NodeKind::Column || n.certainty != Certainty::Mixed) return false;
    if (!rules_.threeD && !rules_.stopWhere3D) return false;
    if ((std::int64_t{1} << n.box.log2Size) > rules_.max3DNode || n.box.log2Size > kCubeCeilingLog2) return false;
    return n.edited || distanceTo(n) <= rules_.handover;  // rules 3 and 1: its own terrain within the handover
}

std::pair<std::int64_t, std::int64_t> Surveyor::convertRange(const TerrainNode& n) const {
    const std::int64_t s = std::int64_t{1} << n.box.log2Size;
    std::int64_t z0 = floorTo(n.surface.low - rules_.crustReach, s), z1 = ceilTo(n.surface.high + n.surface.ramp, s);
    if (n.edited && t_.editedLeaf()) {
        z0 = std::min(z0, floorTo(static_cast<double>(t_.editedLeaf()->min.z), s));
        z1 = std::max(z1, ceilTo(static_cast<double>(t_.editedLeaf()->min.z + 64), s));
    }
    if ((z1 - z0) / s > kMaxChildStack) {
        LOG_WARN(World, "surveyor: relief of %lld units over a %lld-unit node clipped to %lld layers",
                 static_cast<long long>(z1 - z0), static_cast<long long>(s), static_cast<long long>(kMaxChildStack));
        z1 = z0 + kMaxChildStack * s;
    }
    return {z0, z1};
}

void Surveyor::loadRoots() {
    std::vector<std::pair<std::int64_t, std::int64_t>> want;
    const std::int64_t cx = floorTo(viewpoint_.x, kRootSize), cy = floorTo(viewpoint_.y, kRootSize);
    for (std::int64_t y = cy - kRootSize; y <= cy + kRootSize; y += kRootSize)
        for (std::int64_t x = cx - kRootSize; x <= cx + kRootSize; x += kRootSize) {
            const WorldPos flat{viewpoint_.x, viewpoint_.y, 0.0};
            const double d = boxDistance(flat, static_cast<double>(x), static_cast<double>(y), 0.0,
                                         static_cast<double>(x + kRootSize), static_cast<double>(y + kRootSize), 0.0);
            if (d < static_cast<double>(kRootSize)) want.emplace_back(x, y);
        }
    const std::vector<TerrainNodeId> loaded = t_.roots();
    for (TerrainNodeId r : loaded) {
        const auto& b = t_.node(r).box;
        if (std::find(want.begin(), want.end(), std::make_pair(b.min.x, b.min.y)) == want.end()) t_.evictRoot(r);
    }
    for (const auto& [x, y] : want) (void)t_.loadRoot(x, y);
}

bool Surveyor::advance(TerrainNodeId id, bool forBalance, PlanStats& stats, std::vector<TerrainNodeId>& work) {
    const TerrainNode& n = t_.node(id);
    const bool convert = wantsConvert(n);
    if (convert && !rules_.threeD) {
        ++stats.would3D;  // the far field alone: this node would be 3D
        return false;
    }
    if (!convert && !forBalance && !wantsSplit(n)) return false;
    if (!convert && !n.splittable()) return false;
    const int log2 = n.box.log2Size;
    const auto t0 = std::chrono::steady_clock::now();
    SiblingSetId set;
    if (convert) {
        const auto [z0, z1] = convertRange(n);
        set = t_.convert(id, z0, z1);
        ++stats.conversions;
    } else {
        set = t_.split(id);
        ++stats.splits;
        stats.bySize[log2].splits++;
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    stats.bySize[log2].milliseconds += ms;
    stats.splitMilliseconds += ms;
    for (TerrainNodeId c : t_.siblings(set).nodes) work.push_back(c);
    return true;
}

TerrainNodeId Surveyor::columnLeafAt(double x, double y) const {
    for (TerrainNodeId r : t_.roots()) {
        const auto& b = t_.node(r).box;
        if (x < static_cast<double>(b.min.x) || x >= static_cast<double>(b.min.x + kRootSize) || y < static_cast<double>(b.min.y) ||
            y >= static_cast<double>(b.min.y + kRootSize))
            continue;
        TerrainNodeId n = r;
        while (!t_.node(n).isLeaf()) {
            const SiblingSet& s = t_.siblings(t_.node(n).children);
            if (t_.node(s.nodes.front()).box.kind == NodeKind::Cube) break;  // 2D ends here
            TerrainNodeId next = kNoTerrainNode;
            for (TerrainNodeId c : s.nodes) {
                const auto& cb = t_.node(c).box;
                const double cs = static_cast<double>(std::int64_t{1} << cb.log2Size);
                if (x >= static_cast<double>(cb.min.x) && x < static_cast<double>(cb.min.x) + cs && y >= static_cast<double>(cb.min.y) &&
                    y < static_cast<double>(cb.min.y) + cs)
                    next = c;
            }
            FATAL_UNLESS(next != kNoTerrainNode, "a column node's children don't cover it");
            n = next;
        }
        return n;
    }
    return kNoTerrainNode;  // outside the loaded roots
}

bool Surveyor::unbalanced(const TerrainNode& leaf) const {
    // A neighbour two or more levels finer: sample just outside each edge, at
    // the centres of the quarter-size cells along it, corners included.
    const double s = nodeSize(leaf), q = s / 4.0;
    const double x0 = static_cast<double>(leaf.box.min.x), y0 = static_cast<double>(leaf.box.min.y);
    for (int i = -1; i <= 4; ++i)
        for (int j = -1; j <= 4; ++j) {
            if (i >= 0 && i <= 3 && j >= 0 && j <= 3) continue;  // inside
            const TerrainNodeId n = columnLeafAt(x0 + (i + 0.5) * q, y0 + (j + 0.5) * q);
            if (n != kNoTerrainNode && nodeSize(t_.node(n)) <= q) return true;
        }
    return false;
}

PlanStats Surveyor::plan() {
    ZoneScopedN("surveyor.plan");
    const auto start = std::chrono::steady_clock::now();
    PlanStats stats;
    loadRoots();
    // Detail by distance, outside in: a worklist from the roots down.
    std::vector<TerrainNodeId> work(t_.roots().begin(), t_.roots().end());
    while (!work.empty()) {
        const TerrainNodeId id = work.back();
        work.pop_back();
        const TerrainNode& n = t_.node(id);
        if (!n.isLeaf()) {
            for (TerrainNodeId c : t_.siblings(n.children).nodes) work.push_back(c);
            continue;
        }
        (void)advance(id, false, stats, work);
    }
    // 2:1 balance across column leaves, until nothing changes.
    for (bool changed = true; changed;) {
        changed = false;
        std::vector<TerrainNodeId> columnLeaves;
        std::vector<TerrainNodeId> stack(t_.roots().begin(), t_.roots().end());
        while (!stack.empty()) {
            const TerrainNodeId id = stack.back();
            stack.pop_back();
            const TerrainNode& n = t_.node(id);
            if (n.box.kind != NodeKind::Column) continue;
            if (n.isLeaf()) {
                columnLeaves.push_back(id);
                continue;
            }
            for (TerrainNodeId c : t_.siblings(n.children).nodes) stack.push_back(c);
        }
        for (TerrainNodeId id : columnLeaves) {
            const TerrainNode& n = t_.node(id);
            if (!n.isLeaf() || !n.splittable() || !unbalanced(n)) continue;
            std::vector<TerrainNodeId> kids;
            if (advance(id, true, stats, kids)) {
                ++stats.balanceSplits;
                changed = true;
            }
        }
    }
    // What is left.
    std::vector<TerrainNodeId> stack(t_.roots().begin(), t_.roots().end());
    while (!stack.empty()) {
        const TerrainNodeId id = stack.back();
        stack.pop_back();
        const TerrainNode& n = t_.node(id);
        (n.box.kind == NodeKind::Cube ? stats.cubeNodes : stats.columnNodes)++;
        if (n.isLeaf()) {
            stats.bySize[n.box.log2Size].leaves++;
            continue;
        }
        for (TerrainNodeId c : t_.siblings(n.children).nodes) stack.push_back(c);
    }
    stats.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    stats.treeBytes = t_.bytes();
    return stats;
}
