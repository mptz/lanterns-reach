// The Surveyor (surveyor.h).

#include "surveyor.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <optional>
#include <set>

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

}  // namespace

double Surveyor::distanceTo2D(std::int64_t x, std::int64_t y, int log2) const {
    // To the square at z = 0: no generated heights (see surveyor.h).
    const double s = static_cast<double>(std::int64_t{1} << log2);
    const double x0 = static_cast<double>(x), y0 = static_cast<double>(y);
    return boxDistance(viewpoint_, x0, y0, 0.0, x0 + s, y0 + s, 0.0);
}

double Surveyor::distanceTo(const NodeBox& b) const {
    const double s = static_cast<double>(std::int64_t{1} << b.log2Size);
    const double x0 = static_cast<double>(b.min.x), y0 = static_cast<double>(b.min.y), z0 = static_cast<double>(b.min.z);
    return boxDistance(viewpoint_, x0, y0, z0, x0 + s, y0 + s, z0 + s);
}

double Surveyor::allowedSpacing(double d) const {
    if (d < rules_.realBlocks) return 1.0;
    if (d < rules_.rung2) return 2.0;
    if (d < rules_.handover) return 4.0;
    return d / rules_.levelK;
}

double Surveyor::capSpacing() const { return rules_.threeD ? allowedSpacing(rules_.handover) : 0.0; }

bool Surveyor::inView2D(const NodeBox& column) const {
    return distanceTo2D(column.min.x, column.min.y, column.log2Size) < static_cast<double>(kRootSize);
}

bool Surveyor::wantsSplit2D(std::int64_t x, std::int64_t y, int log2) const {
    if (log2 <= kChunkLog2) return false;
    const double spacing = static_cast<double>(std::int64_t{1} << log2) / kGridSamples;
    return spacing > std::max(allowedSpacing(distanceTo2D(x, y, log2)), capSpacing());
}

std::vector<Surveyor::Tile> Surveyor::plan2D() const {
    std::set<Tile> split;
    auto grow = [&](const Tile& from) {
        std::vector<Tile> stack{from};
        while (!stack.empty()) {
            const Tile t = stack.back();
            stack.pop_back();
            if (split.count(t) || !wantsSplit2D(t.x, t.y, t.log2)) continue;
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
    return {split.begin(), split.end()};
}

std::vector<NodeBox> Surveyor::cubeRootsWanted() const {
    std::vector<NodeBox> out;
    if (!rules_.threeD) return out;
    const std::int64_t c = std::int64_t{1} << rules_.cubeRootLog2;
    const double r = rules_.realBlocks;
    for (std::int64_t z = floorTo(viewpoint_.z - r, c); z <= floorTo(viewpoint_.z + r, c); z += c)
        for (std::int64_t y = floorTo(viewpoint_.y - r, c); y <= floorTo(viewpoint_.y + r, c); y += c)
            for (std::int64_t x = floorTo(viewpoint_.x - r, c); x <= floorTo(viewpoint_.x + r, c); x += c) {
                const NodeBox b{NodeKind::Cube, {x, y, z}, rules_.cubeRootLog2};
                if (distanceTo(b) < r) out.push_back(b);
            }
    return out;
}

std::vector<NodeBox> Surveyor::markRoots(PlanStats& stats) {
    std::vector<std::pair<std::int64_t, std::int64_t>> want;
    const std::int64_t cx = floorTo(viewpoint_.x, kRootSize), cy = floorTo(viewpoint_.y, kRootSize);
    for (std::int64_t y = cy - kRootSize; y <= cy + kRootSize; y += kRootSize)
        for (std::int64_t x = cx - kRootSize; x <= cx + kRootSize; x += kRootSize) {
            if (distanceTo2D(x, y, kRootLog2) < static_cast<double>(kRootSize)) want.emplace_back(x, y);
        }
    // Cube roots only over wanted column roots (none from high above);
    // cube roots first, out (a column root goes only once none lies over it).
    std::vector<NodeBox> cubes = cubeRootsWanted();
    std::erase_if(cubes, [&](const NodeBox& b) {
        return std::find(want.begin(), want.end(), std::make_pair(floorTo(static_cast<double>(b.min.x), kRootSize),
                                                                   floorTo(static_cast<double>(b.min.y), kRootSize))) == want.end();
    });
    // Cube roots no longer wanted retire in markCubes; a column root goes
    // only once no cube root, retiring or not, lies over it.
    const std::vector<TerrainNodeId> loaded = t_.roots();
    for (TerrainNodeId r : loaded) {
        const auto& b = t_.node(r).box;
        bool under = false;
        for (TerrainNodeId c : t_.cubeRoots()) {
            const NodeBox& cb = t_.node(c).box;
            under = under || (cb.min.x >= b.min.x && cb.min.x < b.min.x + kRootSize && cb.min.y >= b.min.y && cb.min.y < b.min.y + kRootSize);
        }
        if (!under && std::find(want.begin(), want.end(), std::make_pair(b.min.x, b.min.y)) == want.end()) {
            t_.removeRoot(r);
            ++stats.rootsRemoved;
        }
    }
    for (const auto& [x, y] : want) {
        const std::size_t before = t_.roots().size();
        (void)t_.addColumnRoot(x, y);
        stats.rootsAdded += t_.roots().size() > before ? 1 : 0;
    }
    for (const NodeBox& b : cubes) (void)t_.addCubeRoot(b);
    return cubes;
}

void Surveyor::markCubes(const std::vector<NodeBox>& wantedRoots, PlanStats& stats) {
    constexpr std::int64_t kChunk = std::int64_t{1} << kChunkLog2;
    auto chunkOf = [](double v) { return static_cast<std::int64_t>(std::floor(v / static_cast<double>(kChunk))) * kChunk; };
    const std::int64_t ex = chunkOf(viewpoint_.x), ey = chunkOf(viewpoint_.y), ez = chunkOf(viewpoint_.z);
    // Marks a subtree retiring.
    auto retire = [&](TerrainNodeId id) {
        std::vector<TerrainNodeId> stack{id};
        while (!stack.empty()) {
            const TerrainNodeId c = stack.back();
            stack.pop_back();
            t_.setIntent(c, Detail::None, false);
            const TerrainNode& n = t_.node(c);
            if (!n.isLeaf())
                for (TerrainNodeId k : t_.siblings(n.children).nodes) stack.push_back(k);
        }
    };
    const std::vector<TerrainNodeId> roots = t_.cubeRoots();
    for (TerrainNodeId r : roots) {
        std::vector<TerrainNodeId> stack{r};
        while (!stack.empty()) {
            const TerrainNodeId id = stack.back();
            stack.pop_back();
            const TerrainNode& n = t_.node(id);
            const double d = distanceTo(n.box);
            bool full = rules_.threeD &&
                        (d < rules_.realBlocks || (n.detail == Detail::Full && d < rules_.realBlocks + rules_.retireMargin));
            if (n.isRoot()) full = full && std::find(wantedRoots.begin(), wantedRoots.end(), n.box) != wantedRoots.end();
            if (!full) {
                if (!t_.anyChunkMade(id)) {  // nothing to keep drawn: gone at once
                    if (n.isRoot()) {
                        t_.removeRoot(id);
                        continue;
                    }
                    if (!n.isLeaf()) {
                        t_.merge(id);
                        ++stats.merges;
                    }
                    t_.setIntent(id, Detail::None, false);
                    continue;
                }
                retire(id);
                continue;
            }
            const bool eager = n.box.log2Size == kChunkLog2 && std::abs(n.box.min.x - ex) <= kChunk &&
                               std::abs(n.box.min.y - ey) <= kChunk && std::abs(n.box.min.z - ez) <= kChunk;
            t_.setIntent(id, Detail::Full, eager);
            if (n.certain()) {
                if (!n.isLeaf()) {
                    t_.merge(id);
                    ++stats.merges;
                }
                continue;
            }
            if (n.box.log2Size <= kChunkLog2) continue;
            if (n.isLeaf()) {
                (void)t_.addChildren(id);
                ++stats.childrenAdded;
            }
            for (TerrainNodeId c : t_.siblings(t_.node(id).children).nodes) stack.push_back(c);
        }
    }
}

template <class Wanted>
void Surveyor::mark(const std::vector<TerrainNodeId>& roots, Wanted wanted, PlanStats& stats) {
    std::vector<TerrainNodeId> stack(roots.begin(), roots.end());
    while (!stack.empty()) {
        const TerrainNodeId id = stack.back();
        stack.pop_back();
        const TerrainNode& n = t_.node(id);
        if (n.certain() || !wanted(n.box)) {
            if (!n.isLeaf()) {
                t_.merge(id);
                ++stats.merges;
            }
            continue;
        }
        if (n.isLeaf()) {
            (void)t_.addChildren(id);
            ++stats.childrenAdded;
        }
        for (TerrainNodeId c : t_.siblings(t_.node(id).children).nodes) stack.push_back(c);
    }
}

PlanStats Surveyor::plan() {
    ZoneScopedN("surveyor.plan");
    const auto start = std::chrono::steady_clock::now();
    PlanStats stats;
    t_.setFocus(viewpoint_);  // the guesses and nearest-first are around it
    const std::vector<NodeBox> cubes = markRoots(stats);
    const std::vector<Tile> tiles = plan2D();
    const std::set<Tile> split(tiles.begin(), tiles.end());
    mark(t_.roots(), [&](const NodeBox& b) { return split.count({b.min.x, b.min.y, b.log2Size}) > 0; }, stats);
    markCubes(cubes, stats);
    stats.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return stats;
}
