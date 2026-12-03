// The Surveyor (surveyor.h).

#include "surveyor.h"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "fatal.h"
#include "log.h"
#include "profiling.h"

#include <optional>
#include <set>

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
    return distanceTo2D(n.box.min.x, n.box.min.y, n.box.log2Size);
}

double Surveyor::distanceToTerrain(const TerrainNode& n) const {
    // The 3D rules measure to the node's terrain: its footprint over its
    // surface band (it exists by then, as 2D).
    const double s = nodeSize(n);
    const double x0 = static_cast<double>(n.box.min.x), y0 = static_cast<double>(n.box.min.y);
    return boxDistance(viewpoint_, x0, y0, n.surface.low, x0 + s, y0 + s, n.surface.high + n.surface.ramp);
}

double Surveyor::distanceTo2D(std::int64_t x, std::int64_t y, int log2) const {
    const double s = static_cast<double>(std::int64_t{1} << log2);
    const double x0 = static_cast<double>(x), y0 = static_cast<double>(y);
    return boxDistance(viewpoint_, x0, y0, 0.0, x0 + s, y0 + s, 0.0);
}

bool Surveyor::candidate3D(std::int64_t x, std::int64_t y, int log2) const {
    if (!rules_.threeD && !rules_.stopWhere3D) return false;
    // Horizontal distance only, so a viewpoint standing on high ground still
    // has candidates around it; the 3D rules then decide with the node's own
    // heights (a viewpoint flying high gets candidates they turn down).
    const double s = static_cast<double>(std::int64_t{1} << log2);
    const WorldPos flat{viewpoint_.x, viewpoint_.y, 0.0};
    const double d = boxDistance(flat, static_cast<double>(x), static_cast<double>(y), 0.0, static_cast<double>(x) + s,
                                 static_cast<double>(y) + s, 0.0);
    return (std::int64_t{1} << log2) <= rules_.max3DNode && log2 <= kCubeCeilingLog2 && d <= rules_.handover;
}

std::vector<Surveyor::Tile> Surveyor::plan2D() const {
    std::set<Tile> split;
    auto wants = [&](const Tile& t) {
        if (t.log2 <= kChunkLog2 || candidate3D(t.x, t.y, t.log2)) return false;
        return static_cast<double>(std::int64_t{1} << t.log2) / kGridSamples > allowedSpacing(distanceTo2D(t.x, t.y, t.log2));
    };
    auto grow = [&](const Tile& from) {
        std::vector<Tile> stack{from};
        while (!stack.empty()) {
            const Tile t = stack.back();
            stack.pop_back();
            if (split.count(t) || !wants(t)) continue;
            split.insert(t);
            const std::int64_t h = std::int64_t{1} << (t.log2 - 1);
            for (int k = 0; k < 4; ++k) stack.push_back({t.x + (k & 1) * h, t.y + (k >> 1) * h, t.log2 - 1});
        }
    };
    for (TerrainNodeId r : t_.roots()) grow({t_.node(r).box.min.x, t_.node(r).box.min.y, kRootLog2});
    // The leaf of the plan over a point (its tile), or none outside the roots.
    auto leafAt = [&](double px, double py) -> std::optional<Tile> {
        for (TerrainNodeId r : t_.roots()) {
            const auto& b = t_.node(r).box;
            if (px < static_cast<double>(b.min.x) || px >= static_cast<double>(b.min.x + kRootSize) ||
                py < static_cast<double>(b.min.y) || py >= static_cast<double>(b.min.y + kRootSize))
                continue;
            Tile t{b.min.x, b.min.y, kRootLog2};
            while (split.count(t)) {
                const std::int64_t h = std::int64_t{1} << (t.log2 - 1);
                const int kx = px >= static_cast<double>(t.x + h) ? 1 : 0, ky = py >= static_cast<double>(t.y + h) ? 1 : 0;
                t = {t.x + kx * h, t.y + ky * h, t.log2 - 1};
            }
            return t;
        }
        return std::nullopt;
    };
    // 2:1 balance: split any leaf with a neighbour two or more sizes finer.
    for (bool changed = true; changed;) {
        changed = false;
        std::vector<Tile> leaves;
        for (const Tile& t : split) {
            const std::int64_t h = std::int64_t{1} << (t.log2 - 1);
            for (int k = 0; k < 4; ++k) {
                const Tile c{t.x + (k & 1) * h, t.y + (k >> 1) * h, t.log2 - 1};
                if (!split.count(c)) leaves.push_back(c);
            }
        }
        for (const Tile& leaf : leaves) {
            if (leaf.log2 <= kChunkLog2 || split.count(leaf)) continue;
            const double s = static_cast<double>(std::int64_t{1} << leaf.log2), q = s / 4.0;
            bool unbalanced = false;
            for (int i = -1; i <= 4 && !unbalanced; ++i)
                for (int j = -1; j <= 4 && !unbalanced; ++j) {
                    if (i >= 0 && i <= 3 && j >= 0 && j <= 3) continue;
                    const auto n = leafAt(static_cast<double>(leaf.x) + (i + 0.5) * q, static_cast<double>(leaf.y) + (j + 0.5) * q);
                    unbalanced = n && static_cast<double>(std::int64_t{1} << n->log2) <= q;
                }
            if (unbalanced) {
                split.insert(leaf);
                changed = true;
            }
        }
    }
    std::vector<Tile> out(split.begin(), split.end());
    // Outside in: coarse first; within a size, nearest first.
    std::sort(out.begin(), out.end(), [&](const Tile& a, const Tile& b) {
        if (a.log2 != b.log2) return a.log2 > b.log2;
        return distanceTo2D(a.x, a.y, a.log2) < distanceTo2D(b.x, b.y, b.log2);
    });
    return out;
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
    return n.edited || distanceToTerrain(n) <= rules_.handover;  // rules 3 and 1: its own terrain within the handover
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
    t_.resetPeakTransient();

    // The 2D tree, planned in full from the viewpoint alone.
    const std::vector<Tile> plan = plan2D();
    const std::set<Tile> planned(plan.begin(), plan.end());
    // Merge what the plan no longer splits (column nodes split in 2D only).
    std::vector<TerrainNodeId> stack(t_.roots().begin(), t_.roots().end());
    while (!stack.empty()) {
        const TerrainNodeId id = stack.back();
        stack.pop_back();
        const TerrainNode& n = t_.node(id);
        if (n.isLeaf() || n.box.kind != NodeKind::Column) continue;
        const SiblingSet& s = t_.siblings(n.children);
        if (t_.node(s.nodes.front()).box.kind != NodeKind::Column) continue;  // converted: the 3D rules' to undo
        if (candidate3D(n.box.min.x, n.box.min.y, n.box.log2Size)) continue;  // a 3D candidate: the 3D rules' to undo
        if (!planned.count({n.box.min.x, n.box.min.y, n.box.log2Size})) {
            t_.merge(id);
            ++stats.merges;
            continue;
        }
        for (TerrainNodeId c : s.nodes) stack.push_back(c);
    }
    // Make it depth first, nearest child first: the plan is complete, so the
    // order is free, and depth first keeps least data waiting (owner,
    // 2026-11-29). A tile's data is kept only until its children are made
    // from it, so at most the unvisited siblings along the current path wait,
    // three a size. (Showing terrain as it arrives would want outside in, or
    // what the viewpoint sees first; that is the order's job once generation
    // runs in parallel.)
    std::vector<TerrainNodeId> dfs;
    for (TerrainNodeId r : t_.roots()) dfs.push_back(r);
    while (!dfs.empty()) {
        const TerrainNodeId id = dfs.back();
        dfs.pop_back();
        const TerrainNode& n = t_.node(id);
        if (n.box.kind != NodeKind::Column) continue;
        const Tile tile{n.box.min.x, n.box.min.y, n.box.log2Size};
        if (!planned.count(tile)) continue;
        if (n.isLeaf()) {
            // Keep the data of the children the plan splits in turn, only.
            const Terrain::Keep keep = [&](const NodeBox& b) { return planned.count({b.min.x, b.min.y, b.log2Size}) > 0; };
            const auto t0 = std::chrono::steady_clock::now();
            (void)t_.split(id, rules_.reuseParentData ? keep : Terrain::Keep{});
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            stats.bySize[tile.log2].splits++;
            stats.bySize[tile.log2].milliseconds += ms;
            stats.splitMilliseconds += ms;
            ++stats.splits;
        }
        // Children, farthest pushed first so the nearest is made next.
        std::vector<TerrainNodeId> kids = t_.siblings(t_.node(id).children).nodes;
        std::sort(kids.begin(), kids.end(), [&](TerrainNodeId a, TerrainNodeId b) { return distanceTo(t_.node(a)) > distanceTo(t_.node(b)); });
        for (TerrainNodeId c : kids) dfs.push_back(c);
    }
    stats.peakTransientBytes = t_.peakTransientBytes();
    t_.dropTransient();

    // The 3D candidates the plan left as leaves: the 3D rules, with heights.
    std::vector<TerrainNodeId> work;
    stack.assign(t_.roots().begin(), t_.roots().end());
    while (!stack.empty()) {
        const TerrainNodeId id = stack.back();
        stack.pop_back();
        const TerrainNode& n = t_.node(id);
        if (!n.isLeaf()) {
            for (TerrainNodeId c : t_.siblings(n.children).nodes) stack.push_back(c);
            continue;
        }
        if (n.box.kind == NodeKind::Column && candidate3D(n.box.min.x, n.box.min.y, n.box.log2Size)) {
            ++stats.candidates3D;
            work.push_back(id);
        }
    }
    while (!work.empty()) {
        const TerrainNodeId id = work.back();
        work.pop_back();
        (void)advance(id, false, stats, work);
    }

    // What is left.
    stack.assign(t_.roots().begin(), t_.roots().end());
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
