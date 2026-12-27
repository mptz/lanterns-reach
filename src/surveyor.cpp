// The Surveyor (surveyor.h).

#include "surveyor.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>
#include <set>
#include <tuple>

#include "cartographer/terrain.h"
#include "far_tolerance.h"
#include "profiling.h"
#include "surveyor_draw.h"

#include <glm/geometric.hpp>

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

double Surveyor::groundAt(std::int64_t x, std::int64_t y, int log2) const {
    const double s = static_cast<double>(std::int64_t{1} << log2);
    auto height = [&] { return source_.heightAt(static_cast<double>(x) + s / 2, static_cast<double>(y) + s / 2); };
    const int level = log2 - cartographer::kChunkLog2 - 1;
    ++heightLookups_;
    if (level < 0 || level >= kHeightLevels) return height();  // not a cached size
    constexpr std::int64_t kN = std::int64_t{1} << kHeightLog2N, kMask = kN - 1;
    std::vector<HeightSlot>& slots = heightSamples_[static_cast<std::size_t>(level)];
    if (slots.empty()) slots.resize(static_cast<std::size_t>(kN * kN));
    const std::int64_t tx = x >> log2, ty = y >> log2;  // floor division (arithmetic shift)
    HeightSlot& slot = slots[static_cast<std::size_t>((tx & kMask) + kN * (ty & kMask))];
    if (slot.tx == tx && slot.ty == ty) {
        ++heightHits_;
        return slot.z;
    }
    slot = {tx, ty, height()};
    return slot.z;
}

double Surveyor::distanceToGround(std::int64_t x, std::int64_t y, int log2) const {
    const double s = static_cast<double>(std::int64_t{1} << log2);
    const double x0 = static_cast<double>(x), y0 = static_cast<double>(y);
    const double z = groundAt(x, y, log2);
    return boxDistance(viewpoint_, x0, y0, z, x0 + s, y0 + s, z);
}

double Surveyor::centreDistance(const NodeBox& b) const {
    const double h = static_cast<double>(std::int64_t{1} << b.log2Size) / 2;
    const glm::dvec3 d = glm::dvec3(static_cast<double>(b.min.x) + h, static_cast<double>(b.min.y) + h, static_cast<double>(b.min.z) + h) -
                         glm::dvec3(viewpoint_.x, viewpoint_.y, viewpoint_.z);
    return std::sqrt(glm::dot(d, d));
}

double Surveyor::distanceTo(const NodeBox& b) const {
    const double s = static_cast<double>(std::int64_t{1} << b.log2Size);
    const double x0 = static_cast<double>(b.min.x), y0 = static_cast<double>(b.min.y), z0 = static_cast<double>(b.min.z);
    return boxDistance(viewpoint_, x0, y0, z0, x0 + s, y0 + s, z0 + s);
}

double Surveyor::bandRadius(int leafLog2) const {
    switch (leafLog2 - kChunkLog2) {
        case 0: case 1: case 2: case 3: return rules_.rungBand(leafLog2 - kChunkLog2);
        default: return rules_.rungBand(4);  // a cube root drawn whole (16-unit cells)
    }
}

double Surveyor::allowedSpacing(double d) const {
    if (d < rules_.rungBand(0)) return 1.0;
    if (d < rules_.rungBand(1)) return 2.0;
    if (d < rules_.handover) return 4.0;
    return d / rules_.levelKFar;
}

// The cap within the handover: the level rule's own spacing there (8 at
// the defaults), not the far rule's (octree step 6b).
double Surveyor::capSpacing() const { return rules_.threeD ? rules_.handover / rules_.levelK : 0.0; }

bool Surveyor::inView2D(const NodeBox& column) const {
    return distanceTo2D(column.min.x, column.min.y, column.log2Size) < static_cast<double>(kRootSize);
}

bool Surveyor::wantsSplit2D(std::int64_t x, std::int64_t y, int log2, bool split) const {
    if (log2 <= kChunkLog2) return false;
    const double spacing = static_cast<double>(std::int64_t{1} << log2) / kGridSamples;
    // Split now: judged as if (1 + h) times nearer, so it stays split until
    // (1 + h) times the distance it split at.
    const double d = distanceToGround(x, y, log2) / (split ? 1.0 + rules_.hysteresis : 1.0);
    // The early stop (v0.2.15 steps d and i): a far surface node (never a
    // root, which isn't drawn) fine enough for its distance once the haze's
    // contrast is counted (far_tolerance::stops: density and distance alone).
    if (spacing > static_cast<double>(rules_.blockSpacingMax) && log2 < kRootLog2 &&
        far_tolerance::stops(log2, d, rules_.levelRule(), rules_.blockSpacingMax))
        return false;
    return spacing > std::max(allowedSpacing(d), capSpacing());
}

std::vector<Surveyor::Tile> Surveyor::plan2D() const {
    // The column nodes split now (for the hysteresis).
    std::set<Tile> was;
    if (rules_.hysteresis > 0.0) {
        std::vector<TerrainNodeId> stack(t_.columns().roots().begin(), t_.columns().roots().end());
        while (!stack.empty()) {
            const TerrainNode& n = t_.node(stack.back());
            stack.pop_back();
            if (n.isLeaf()) continue;
            was.insert({n.box.min.x, n.box.min.y, n.box.log2Size});
            for (TerrainNodeId c : n.children()) stack.push_back(c);
        }
    }
    std::set<Tile> split;
    auto grow = [&](const Tile& from) {
        std::vector<Tile> stack{from};
        while (!stack.empty()) {
            const Tile t = stack.back();
            stack.pop_back();
            if (split.count(t) || !wantsSplit2D(t.x, t.y, t.log2, was.count(t) > 0)) continue;
            split.insert(t);
            const std::int64_t h = std::int64_t{1} << (t.log2 - 1);
            for (int k = 0; k < 4; ++k) stack.push_back({t.x + (k & 1) * h, t.y + (k >> 1) * h, t.log2 - 1});
        }
    };
    for (TerrainNodeId r : t_.columns().roots()) grow({t_.node(r).box.min.x, t_.node(r).box.min.y, kRootLog2});
    // 2:1 balance: split any leaf with a neighbour two or more sizes finer:
    // an adjacent tile of its size that is split, with a split child
    // touching it (that child's leaves are a quarter of its size or less).
    // Tiles are in world coordinates, so this crosses roots.
    auto unbalanced = [&](const Tile& leaf) {
        const std::int64_t s = std::int64_t{1} << leaf.log2, h = s / 2;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const Tile n{leaf.x + dx * s, leaf.y + dy * s, leaf.log2};
                if (!split.count(n)) continue;
                // The children of n touching the leaf: those on its side
                // toward the leaf along each axis it is offset on.
                for (int ky = 0; ky < 2; ++ky)
                    for (int kx = 0; kx < 2; ++kx) {
                        if ((dx == 1 && kx != 0) || (dx == -1 && kx != 1) || (dy == 1 && ky != 0) || (dy == -1 && ky != 1)) continue;
                        if (split.count({n.x + kx * h, n.y + ky * h, leaf.log2 - 1})) return true;
                    }
            }
        return false;
    };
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
            if (unbalanced(leaf)) {
                // Split for balance alone, its children still get their own
                // say: one may want splitting where its parent didn't (the
                // ground nearer the viewpoint under it than at the parent's
                // centre).
                split.insert(leaf);
                const std::int64_t h = std::int64_t{1} << (leaf.log2 - 1);
                for (int k = 0; k < 4; ++k) grow({leaf.x + (k & 1) * h, leaf.y + (k >> 1) * h, leaf.log2 - 1});
                changed = true;
            }
        }
    }
    return {split.begin(), split.end()};
}

std::vector<NodeBox> Surveyor::cubeRootsWanted() const {
    std::vector<NodeBox> out;
    if (!rules_.threeD) return out;
    // Roots whose centres are within the outermost rung (they split); a
    // root there now, within (1 + h) times it.
    const std::int64_t c = std::int64_t{1} << rules_.cubeRootLog2;
    const double r = rules_.reach3D, kept = r * (1.0 + rules_.hysteresis);
    std::set<std::tuple<std::int64_t, std::int64_t, std::int64_t>> loaded;
    for (TerrainNodeId id : t_.cubes().roots()) {
        const NodeBox& b = t_.node(id).box;
        if (t_.node(id).detail() != Detail::None && centreDistance(b) < kept) out.push_back(b), loaded.insert({b.min.x, b.min.y, b.min.z});
    }
    for (std::int64_t z = floorTo(viewpoint_.z - r, c); z <= floorTo(viewpoint_.z + r, c); z += c)
        for (std::int64_t y = floorTo(viewpoint_.y - r, c); y <= floorTo(viewpoint_.y + r, c); y += c)
            for (std::int64_t x = floorTo(viewpoint_.x - r, c); x <= floorTo(viewpoint_.x + r, c); x += c) {
                const NodeBox b{NodeKind::Cube, {x, y, z}, rules_.cubeRootLog2};
                if (!loaded.count({x, y, z}) && centreDistance(b) < r) out.push_back(b);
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
    const std::vector<ColumnId> loaded = t_.columns().roots();
    for (TerrainNodeId r : loaded) {
        const auto& b = t_.node(r).box;
        bool under = false;
        for (TerrainNodeId c : t_.cubes().roots()) {
            const NodeBox& cb = t_.node(c).box;
            under = under || (cb.min.x >= b.min.x && cb.min.x < b.min.x + kRootSize && cb.min.y >= b.min.y && cb.min.y < b.min.y + kRootSize);
        }
        if (!under && std::find(want.begin(), want.end(), std::make_pair(b.min.x, b.min.y)) == want.end()) {
            t_.columns().removeRoot(t_.column(r));
            ++stats.rootsRemoved;
        }
    }
    for (const auto& [x, y] : want) {
        const std::size_t before = t_.columns().roots().size();
        (void)t_.columns().addRoot(x, y);
        stats.rootsAdded += t_.columns().roots().size() > before ? 1 : 0;
    }
    for (const NodeBox& b : cubes) (void)t_.cubes().addRoot(b);
    return cubes;
}

void Surveyor::markCubes(const std::vector<NodeBox>& wantedRoots, PlanStats& stats) {
    constexpr std::int64_t kChunk = std::int64_t{1} << kChunkLog2;
    auto chunkOf = [](double v) { return static_cast<std::int64_t>(std::floor(v / static_cast<double>(kChunk))) * kChunk; };
    const std::int64_t ex = chunkOf(viewpoint_.x), ey = chunkOf(viewpoint_.y), ez = chunkOf(viewpoint_.z);
    // The radius a node of size 2^log2 splits within.
    auto radius = [&](int log2) {
        switch (log2 - kChunkLog2) {
            case 1: case 2: case 3: case 4: return rules_.rungBand(log2 - kChunkLog2 - 1);
            default: return 0.0;
        }
    };
    auto leafDetail = [](int log2) {
        switch (log2 - kChunkLog2) {
            case 0: return Detail::Full;
            case 1: return Detail::Coarse2;
            case 2: return Detail::Coarse4;
            case 3: return Detail::Coarse8;
            case 4: return Detail::Coarse16;  // a cube root drawn whole
            default: return Detail::None;
        }
    };
    // The rung at a distance (a certain node's; the outermost beyond it,
    // inside a wanted root: never None, which would retire it).
    auto rungAt = [&](double d) {
        return d < rules_.rungBand(0) ? Detail::Full
               : d < rules_.rungBand(1) ? Detail::Coarse2
               : d < rules_.rungBand(2) ? Detail::Coarse4
                                     : Detail::Coarse8;
    };
    // Whether a box meets the eager 3×3×3 chunks.
    auto meetsEager = [&](const NodeBox& b) {
        const std::int64_t s = std::int64_t{1} << b.log2Size;
        return b.min.x < ex + 2 * kChunk && b.min.x + s > ex - kChunk && b.min.y < ey + 2 * kChunk && b.min.y + s > ey - kChunk &&
               b.min.z < ez + 2 * kChunk && b.min.z + s > ez - kChunk;
    };
    // Marks a subtree retiring (Terrain::retire takes the subtree).
    auto retire = [&](TerrainNodeId id) { t_.cubes().retire(t_.cube(id)); };
    // A node no longer wanted: gone at once if no leaf under it is made (a
    // root removed), else retiring.
    auto unwant = [&](TerrainNodeId id) {
        if (t_.anyLeafMade(id)) {
            retire(id);
            return;
        }
        if (t_.node(id).isRoot()) {
            t_.cubes().removeRoot(t_.cube(id));
            return;
        }
        if (!t_.node(id).isLeaf()) {
            t_.merge(id);
            ++stats.merges;
        }
        t_.cubes().retire(t_.cube(id));
    };
    // Refinement one rung at a time (v0.2.16 b6): a
    // drawn node split by distance goes one level this plan, its new
    // children not split by distance until a later plan (toward the eager
    // chunks they still are: that isn't refinement). An unmade leaf, with
    // nothing drawn, splits as far as the distance asks.
    const std::vector<CubeId> roots = t_.cubes().roots();
    for (TerrainNodeId r : roots) {
        std::vector<std::pair<TerrainNodeId, bool>> stack{{r, false}};  // and whether just refined from a drawn node
        while (!stack.empty()) {
            const auto [id, refinedAbove] = stack.back();
            stack.pop_back();
            t_.cubes().certify(t_.cube(id));  // proven air or water by the surface's known extremes: it stops splitting
            const TerrainNode& n = t_.node(id);
            const bool eagerHere = meetsEager(n.box);
            // A node is planned by distance like any other, knowing nothing
            // of the surface (the plan a pure function of
            // the viewpoint and what is split): its leaves are made only when
            // asked for (a seen sample, a probe or the sweep), like every leaf
            // but the eager ones, so a cave's walls fill in. Where the 2D and
            // the 3D both draw, the stencil keeps the 2D off the 3D's pixels.
            bool wanted = rules_.threeD;
            if (n.isRoot()) wanted = wanted && std::find(wantedRoots.begin(), wantedRoots.end(), n.box) != wantedRoots.end();
            if (!wanted) {
                unwant(id);
                continue;
            }
            // Splits while its centre is within its size's radius (kept to
            // (1 + h) × the radius once split), or toward the eager chunks.
            const double d = centreDistance(n.box);
            const double reachFraction = std::min(1.0, rules_.fineReach / 2 * (1 + rules_.splitLead));  // never past the band
            const double rad = radius(n.box.log2Size) * reachFraction * (n.isLeaf() ? 1.0 : 1.0 + rules_.hysteresis);
            const bool byDistance = !n.certain() && n.box.log2Size > kChunkLog2 && d < rad;
            const bool held = refinedAbove && byDistance && !eagerHere;
            if (held) ++stats.refinementLeft;
            const bool splits = !n.certain() && n.box.log2Size > kChunkLog2 && ((d < rad && !held) || eagerHere);
            if (!splits) {
                const bool eager = n.box.log2Size == kChunkLog2 && eagerHere;
                // A certain node (air, water, solid at full detail: nothing
                // to split) takes the rung at its centre (v0.2.14 step f:
                // open sea at full detail is drawn), not its size's.
                // Always fine (octree): today the eager chunks, kept apart
                // from eager, which is a priority.
                t_.want(id, n.certain() ? rungAt(d) : leafDetail(n.box.log2Size), eager, eager);
                if (!n.isLeaf()) {  // its children are no longer wanted
                    if (!t_.anyLeafMade(id)) {
                        t_.merge(id);
                        ++stats.merges;
                    } else {
                        for (TerrainNodeId c : n.children()) retire(c);
                    }
                }
                continue;
            }
            t_.want(id, Detail::Full);
            bool refining = false;
            if (n.isLeaf()) {
                refining = n.meshed() && !eagerHere;  // a drawn node refined
                (void)t_.addChildren(id);
                ++stats.childrenAdded;
            }
            for (TerrainNodeId c : t_.node(id).children()) stack.push_back({c, refining});
        }
    }
}

template <class Wanted>
void Surveyor::mark(const std::vector<ColumnId>& roots, Wanted wanted, PlanStats& stats) {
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
        for (TerrainNodeId c : t_.node(id).children()) stack.push_back(c);
    }
}

PlanStats Surveyor::plan() {
    ZoneScopedN("surveyor.plan");
    const auto start = std::chrono::steady_clock::now();
    PlanStats stats;
    heightLookups_ = heightHits_ = 0;  // this plan's (tests may probe between plans)
    b_.setFocus(viewpoint_);  // nearest-first is around it
    const std::vector<NodeBox> cubes = markRoots(stats);
    const std::vector<Tile> tiles = plan2D();
    const std::set<Tile> split(tiles.begin(), tiles.end());
    mark(t_.columns().roots(), [&](const NodeBox& b) { return split.count({b.min.x, b.min.y, b.log2Size}) > 0; }, stats);
    markCubes(cubes, stats);
    refinementLeft_ = stats.refinementLeft > 0;
    stats.heightLookups = heightLookups_;
    stats.heightHits = heightHits_;
    heightLookups_ = heightHits_ = 0;
    stats.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return stats;
}

double Surveyor::replanScore(const WorldPos& viewpoint, std::optional<double> now) const {
    // Movement and time both add to one score (stage 3e),
    // a plan at 1: the distance moved since the last plan over
    // kReplanDistance, and, while refinement is held back (not when settled),
    // the time since it over kRefineWait (with no clock given, as tests run:
    // at once).
    if (!planViewpoint_) return std::numeric_limits<double>::infinity();
    const glm::dvec3 d = viewpoint - *planViewpoint_;
    double score = std::sqrt(glm::dot(d, d)) / kReplanDistance;
    if (refinementLeft_) {
        if (!now || !plannedTime_) return std::numeric_limits<double>::infinity();
        score += (*now - *plannedTime_) / kRefineWait;
    }
    return score;
}

Surveyor::Surveyor(const std::string& seed, SurveyorRules rules) : source_(seed), b_(t_, source_), rules_(rules) {
    // A node evicted: the draw drops what it holds for it, before its id is
    // free for reuse (stage 4c; a direct call since 5a).
    t_.setEvictVisitor([this](TerrainNodeId id) {
        if (draw_) draw_->evicted(id);
    });
}

Surveyor::~Surveyor() {
    b_.setDraw(nullptr);
    draw_.reset();
}

SurveyorDraw& Surveyor::enableDrawing(const BlockRegistry& registry, std::uint32_t firstItem) {
    FATAL_UNLESS(!draw_, "the Surveyor's draw: enabled twice");
    draw_ = std::make_unique<SurveyorDraw>(*this, registry, firstItem);
    b_.setDraw(draw_.get());
    return *draw_;
}

StepStats Surveyor::advance(const WorldPos& viewpoint, double budgetMs, double budget3DMs, std::optional<double> now) {
    StepStats st;
    if (now) b_.expireRequests(*now);  // what no sample or sweep has renewed
    // Results that have landed, first (v0.2.21 d): before release and the
    // plan, so both see what is made.
    BuildStats landed;
    b_.installCompleted(landed);
    // Retiring nodes go first, except those still drawn (v0.2.16 b4: held
    // until what replaces them is drawn; the output side's report).
    st.released = t_.release([this](TerrainNodeId id) { return t_.node(id).drawn(); });
    if (replanScore(viewpoint, now) >= 1.0) {
        setViewpoint(viewpoint);
        st.plan = plan();
        st.planned = true;
        planViewpoint_ = viewpoint;
        plannedTime_ = now;
        if (draw_) draw_->planned();
    }
    // The sweep's requests are built against a credit that accrues at its
    // share of each frame (Terrain::accrueSweepCredit).
    {
        const double dt = now && lastStepAt_ ? std::clamp(*now - *lastStepAt_, 0.0, 0.1) : 1.0 / 60.0;
        lastStepAt_ = now;
        b_.accrueSweepCredit(dt * 1000.0 * rules_.sweepBuildShare);
    }
    if (st.planned || !b_.idle() || (t_.requestCount() > 0 && b_.sweepCredit() >= 0.0)) {
        b_.setFocus(viewpoint);
        st.build = b_.build(budgetMs, budget3DMs);
    } else {
        st.build.idle = true;
    }
    // What landed (with free-running workers, the requests too: counted
    // as they land, v0.2.31 d; inline and lockstep none, counted as run).
    for (const auto& [log2, b] : landed.bySize) {
        st.build.bySize[log2].requests += b.requests;
        st.build.bySize[log2].milliseconds += b.milliseconds;
    }
    st.build.requests += landed.requests;
    st.build.columnRequests += landed.columnRequests;
    st.build.cubeRequests += landed.cubeRequests;
    st.build.milliseconds += landed.milliseconds;
    st.build.nodesMade += landed.nodesMade;
    st.build.chunksMade += landed.chunksMade;
    st.build.dropped += landed.dropped;
    st.build.droppedMs += landed.droppedMs;
    st.build.installUs.insert(st.build.installUs.end(), landed.installUs.begin(), landed.installUs.end());
    return st;
}

namespace {
// SplitMix64: a seeded sequence the same on every platform (the sweep's
// directions, so runs reproduce).
std::uint64_t nextRandom(std::uint64_t& state) {
    std::uint64_t z = (state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
double unit(std::uint64_t& state) { return static_cast<double>(nextRandom(state) >> 11) * 0x1.0p-53; }
}  // namespace

glm::dvec3 Surveyor::sweepDirection(std::uint64_t& rng, const glm::dvec3& velocity) {
    const double speed = glm::length(velocity);
    const double follow = std::min(kSweepMotionMax, speed / (speed + kSweepSpeed));
    const double pick = unit(rng), u1 = unit(rng), u2 = unit(rng);
    if (speed > 0.0 && pick < follow) {
        // Within the cone about the motion: uniform in the cap's solid angle.
        const glm::dvec3 w = velocity / speed;
        const glm::dvec3 a = std::abs(w.z) < 0.9 ? glm::dvec3(0, 0, 1) : glm::dvec3(1, 0, 0);
        const glm::dvec3 b = glm::normalize(glm::cross(w, a)), c = glm::cross(w, b);
        const double cosT = 1.0 - u1 * (1.0 - std::cos(kSweepCone)), sinT = std::sqrt(1.0 - cosT * cosT), phi = 2.0 * std::numbers::pi * u2;
        return w * cosT + (b * std::cos(phi) + c * std::sin(phi)) * sinT;
    }
    // Around the sphere, weighted toward the horizon: the height's sine the
    // square of a uniform number, its sign a coin (more rays near 0 than a
    // uniform sphere's, whose sine is uniform).
    const double sign = unit(rng) < 0.5 ? -1.0 : 1.0;
    const double z = sign * u1 * u1, r = std::sqrt(1.0 - z * z), phi = 2.0 * std::numbers::pi * u2;
    return {r * std::cos(phi), r * std::sin(phi), z};
}

void Surveyor::sweep(const WorldPos& camera, double now) {
    ZoneScopedN("terrain.surveyor.sweep");
    sweepStats_ = {};
    const int rays = rules_.sweepRays;
    // The viewpoint's velocity, smoothed over the calls (a frame's jitter).
    if (sweepAt_ && now > sweepTime_) {
        const glm::dvec3 v = glm::dvec3(camera.x - sweepAt_->x, camera.y - sweepAt_->y, camera.z - sweepAt_->z) / (now - sweepTime_);
        sweepVelocity_ = 0.9 * sweepVelocity_ + 0.1 * v;
    }
    sweepAt_ = camera;
    sweepTime_ = now;
    if (rays <= 0) return;
    const auto t0 = std::chrono::steady_clock::now();
    // The region meant to be 3D (the handover); the band beyond it is the
    // 2D/3D handoff's and the 2D's samples'.
    const double reach = rules_.handover;
    for (int k = 0; k < rays; ++k) {
        const glm::dvec3 dir = sweepDirection(sweepRng_, sweepVelocity_);
        ++sweepStats_.rays;
        // No pixel has seen past what is made: the walk stops at the first
        // unmade node, and at a made one it has no line-of-sight through.
        const std::optional<WalkEnd> e = t_.cubes().firstVisibleAlong(camera, dir, reach);
        if (!e) continue;
        const ChunkMin& c = e->at;
        if (e->state == CellPass::Want) {
            if (b_.request(c.x + 32, c.y + 32, c.z + 32, Why::Sweep, now)) ++sweepStats_.found;
        }
    }
    sweepStats_.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

std::vector<std::string> Surveyor::validate() const {
    std::vector<std::string> out = t_.validate();
    for (std::string& line : b_.validate()) out.push_back(std::move(line));
    // Every want on a live node of a cube tree (the Wanted index's members).
    for (TerrainNodeId id : t_.indexed(TreeIndex::Wanted))
        if (!t_.node(id).live || t_.node(id).box.kind != cartographer::NodeKind::Cube) out.emplace_back("surveyor: a want on a node not a live cube node");
    if (draw_)
        for (std::string& line : draw_->validate()) out.push_back(std::move(line));
    return out;
}

void Surveyor::setRecordingWorld(bool on) {
    b_.setRecording(on);
    if (draw_) draw_->setDigesting(on);
}

WorldReport Surveyor::checkWorld() const {
    WorldReport r;
    t_.checkWorld(r);
    if (draw_) draw_->checkMeshes(r);
    for (const std::string& c : b_.dataConflicts()) r.failures.push_back("in the run: " + c);
    return r;
}

std::string Surveyor::worldRecord(const std::vector<std::string>& header) const {
    std::string out = "# world record 1 (proposals/world-compatibility.md; tools/compare_worlds.py)\n";
    for (const std::string& h : header) out += h + "\n";
    {
        const SurveyorRules& r = rules_;
        char line[400];
        std::snprintf(line, sizeof line,
                      "rules levelK %.17g levelKFar %.17g rungRadius %.17g handover %.17g reach3D %.17g threeD %d hysteresis %.17g farPixels %.17g "
                      "blockSpacingMax %lld fineReach %.17g splitLead %.17g",
                      r.levelK, r.levelKFar, r.rungRadius, r.handover, r.reach3D, r.threeD ? 1 : 0, r.hysteresis, r.farPixels,
                      static_cast<long long>(r.blockSpacingMax), r.fineReach, r.splitLead);
        out += line;
        out += "\n";
    }
    std::vector<std::pair<Terrain::Key, std::string>> rows;
    auto hex = [](bool has, std::uint64_t v) {
        char b[20];
        if (!has) return std::string("-");
        std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(v));
        return std::string(b);
    };
    for (TerrainNodeId id = 0; id < t_.nodeSlots(); ++id) {
        const TerrainNode& n = t_.node(id);
        if (!n.live || !n.classified() || !n.dataDigest()) continue;
        const NodeDataDigest& d = *n.dataDigest();
        const std::optional<std::uint64_t> mesh = draw_ ? draw_->meshDigestOf(id) : std::nullopt;
        char line[400];
        const cartographer::SurfaceBounds& sb = n.surface();
        std::snprintf(line, sizeof line,
                      "node %s %d %lld %lld %lld content %s%s surface %s low %.17g high %.17g exact %d brick %s fields %s top %s meshes %s",
                      n.box.kind == cartographer::NodeKind::Cube ? "cube" : "column", n.box.log2Size, static_cast<long long>(n.box.min.x),
                      static_cast<long long>(n.box.min.y), static_cast<long long>(n.box.min.z), cartographer::contentName(d.content),
                      d.certain ? " certain" : "", hex(true, d.surface).c_str(), sb.low, sb.high, sb.exact ? 1 : 0, hex(d.hasBrick, d.brick).c_str(),
                      hex(d.hasFields, d.fields).c_str(), hex(d.hasTop, d.top).c_str(), hex(mesh.has_value(), mesh.value_or(0)).c_str());
        rows.push_back({Terrain::key(n.box), line});
    }
    std::sort(rows.begin(), rows.end());
    for (const auto& [k, line] : rows) out += line + "\n";
    return out;
}
