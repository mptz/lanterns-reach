// Tests: the terrain tree (terrain_tree.h) and the Surveyor (surveyor.h)
// (versions.md v0.2.12): the tree as a store (roots, splits, merges, certain
// nodes, what is kept), and the Surveyor's 2D far field (coverage, detail by
// distance, 2:1 balance, 3D only where needed). Its own ctest entry
// (terrain_tree). Registered through beacon_tests.cpp.

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <limits>
#include <map>
#include <set>

#include "cartographer/terra_toy.h"
#include "cartographer/terrain.h"
#include "packed_quad.h"
#include "surveyor.h"
#include "terrain_mesh.h"
#include "worldgen_translation.h"
#include "terrain_tree.h"
#include "terrain_view.h"
#include "test_support.h"

namespace {

using cartographer::Certainty;
using cartographer::NodeBox;
using cartographer::NodeKind;

constexpr std::int64_t kRoot = std::int64_t{1} << cartographer::kRootLog2;

template <class F>
bool fires(F&& f) {
    const FatalHandler saved = fatalHandler();
    fatalHandler() = throwingFatalHandler;
    bool fired = false;
    try {
        f();
    } catch (const FatalError&) {
        fired = true;
    }
    fatalHandler() = saved;
    return fired;
}

double sizeOf(const TerrainNode& n) { return static_cast<double>(std::int64_t{1} << n.box.log2Size); }

// The column leaf over (x, y) in the tree (a converted column counts as the
// leaf: 2D ends there), or none outside the loaded roots.
TerrainNodeId columnLeafAt(const Terrain& t, double x, double y) {
    for (TerrainNodeId r : t.roots()) {
        const auto& b = t.node(r).box;
        if (x < static_cast<double>(b.min.x) || x >= static_cast<double>(b.min.x + kRoot) || y < static_cast<double>(b.min.y) ||
            y >= static_cast<double>(b.min.y + kRoot))
            continue;
        TerrainNodeId n = r;
        while (!t.node(n).isLeaf()) {
            const SiblingSet& s = t.siblings(t.node(n).children);
            if (t.node(s.nodes.front()).box.kind == NodeKind::Cube) break;
            TerrainNodeId next = kNoTerrainNode;
            for (TerrainNodeId c : s.nodes) {
                const auto& cb = t.node(c).box;
                const double cs = sizeOf(t.node(c));
                if (x >= static_cast<double>(cb.min.x) && x < static_cast<double>(cb.min.x) + cs && y >= static_cast<double>(cb.min.y) &&
                    y < static_cast<double>(cb.min.y) + cs)
                    next = c;
            }
            CHECK(next != kNoTerrainNode);
            if (next == kNoTerrainNode) return n;
            n = next;
        }
        return n;
    }
    return kNoTerrainNode;
}

// 2:1 balance in the tree as made (the Surveyor balances its plan): no
// column leaf has a neighbour two or more sizes finer. Samples just outside
// each edge, at the centres of the quarter-size cells along it.
bool unbalanced(const Terrain& t, const TerrainNode& leaf) {
    const double s = sizeOf(leaf), q = s / 4.0;
    const double x0 = static_cast<double>(leaf.box.min.x), y0 = static_cast<double>(leaf.box.min.y);
    for (int i = -1; i <= 4; ++i)
        for (int j = -1; j <= 4; ++j) {
            if (i >= 0 && i <= 3 && j >= 0 && j <= 3) continue;
            const TerrainNodeId n = columnLeafAt(t, x0 + (i + 0.5) * q, y0 + (j + 0.5) * q);
            if (n != kNoTerrainNode && sizeOf(t.node(n)) <= q) return true;
        }
    return false;
}

// The surface height near (x, y), from the root's grid.
double groundAt(const Terrain& t, double x, double y) {
    for (TerrainNodeId r : t.roots()) {
        const auto& b = t.node(r).box;
        if (x < static_cast<double>(b.min.x) || x >= static_cast<double>(b.min.x + kRoot) || y < static_cast<double>(b.min.y) ||
            y >= static_cast<double>(b.min.y + kRoot))
            continue;
        const auto& top = t.rootData(r).top()->top;
        const int i = static_cast<int>((x - static_cast<double>(top.origin()[0])) / static_cast<double>(top.spacing()));
        const int j = static_cast<int>((y - static_cast<double>(top.origin()[1])) / static_cast<double>(top.spacing()));
        return static_cast<double>(top.at(i, j));
    }
    return 0.0;
}

// A land column of the root at the origin.
WorldPos landViewpoint(Terrain& t) {
    const TerrainNodeId r = t.loadRoot(0, 0);
    const auto& top = t.rootData(r).top()->top;
    for (int j = 40; j < 120; ++j)
        for (int i = 40; i < 120; ++i)
            if (top.at(i, j) > 100.0f) {
                const auto p = top.position(i, j);
                return {static_cast<double>(p[0]) + 0.5, static_cast<double>(p[1]) + 0.5, static_cast<double>(top.at(i, j)) + 2.0};
            }
    CHECK(false);
    return {};
}

void testTree() {
    Terrain t("tree test");
    const TerrainNodeId r = t.loadRoot(0, 0);
    CHECK(t.loadRoot(0, 0) == r && t.roots().size() == 1);  // loaded once
    CHECK(fires([&] { (void)t.loadRoot(5, 0); }));          // off the grid
    CHECK(t.node(r).isRoot() && t.node(r).box.log2Size == cartographer::kRootLog2);
    std::map<TerrainNodeId, std::size_t> visited;
    t.setVisitor([&](TerrainNodeId id, const cartographer::NodeData& d) { visited[id] = d.fields().size(); });
    // Columns: four at a time, down to 2¹¹.
    TerrainNodeId n = r;
    const WorldPos vp = landViewpoint(t);
    while (t.node(n).box.log2Size > 11) {
        const SiblingSetId s = t.split(n);
        CHECK(t.siblings(s).nodes.size() == 4 && t.siblings(s).parent == n);
        TerrainNodeId next = kNoTerrainNode;
        for (TerrainNodeId c : t.siblings(s).nodes) {
            CHECK(t.node(c).box.kind == NodeKind::Column && t.node(c).parent == n && visited.count(c));
            const auto& b = t.node(c).box;
            if (vp.x >= static_cast<double>(b.min.x) && vp.x < static_cast<double>(b.min.x) + sizeOf(t.node(c)) &&
                vp.y >= static_cast<double>(b.min.y) && vp.y < static_cast<double>(b.min.y) + sizeOf(t.node(c)))
                next = c;
        }
        n = next;
    }
    CHECK(fires([&] { (void)t.split(t.node(n).parent); }));  // already split
    // A column converted to cubes of its own size over its surface band;
    // cubes split into eight.
    const auto& sb = t.node(n).surface;
    const std::int64_t cs = 2048;
    const std::int64_t z0 = static_cast<std::int64_t>(std::floor((sb.low - 64) / cs)) * cs;
    const std::int64_t z1 = static_cast<std::int64_t>(std::ceil((sb.high + sb.ramp) / cs)) * cs;
    CHECK(fires([&] { (void)t.convert(t.roots().front(), 0, 131072); }));  // above the cube ceiling
    const SiblingSetId cubes = t.convert(n, z0, z1);
    CHECK(fires([&] { (void)t.convert(n, z0, z1); }));  // already converted
    int certain = 0, mixed = 0;
    TerrainNodeId cube = kNoTerrainNode;
    for (TerrainNodeId c : t.siblings(cubes).nodes) {
        const TerrainNode& cn = t.node(c);
        CHECK(cn.box.kind == NodeKind::Cube && cn.box.log2Size == 11 && cn.parent == n);
        CHECK(cn.box.min.x == t.node(n).box.min.x && cn.box.min.y == t.node(n).box.min.y);
        CHECK(cn.box.min.z >= z0 && cn.box.min.z < z1);
        if (cn.certainty != Certainty::Mixed) {
            ++certain;
            CHECK(visited[c] == 0 && !cn.splittable());
            CHECK(fires([&] { (void)t.split(c); }));
        } else {
            ++mixed;
            cube = c;
        }
    }
    CHECK(mixed > 0);
    if (cube != kNoTerrainNode) {
        CHECK(fires([&] { (void)t.convert(cube, z0, z1); }));  // already 3D
        const SiblingSetId eight = t.split(cube);
        CHECK(t.siblings(eight).nodes.size() == 8);
        for (TerrainNodeId c : t.siblings(eight).nodes) CHECK(t.node(c).box.log2Size == 10 && t.node(c).box.kind == NodeKind::Cube);
    }
    // One chunk-sized 3D node among 2D ones: split a sibling column down to
    // chunk size and convert just one of its four chunk columns.
    {
        TerrainNodeId c = kNoTerrainNode;
        for (TerrainNodeId s : t.siblings(t.node(t.node(n).parent).children).nodes)
            if (s != n) c = s;
        while (t.node(c).box.log2Size > cartographer::kChunkLog2) c = t.siblings(t.split(c)).nodes.front();
        const TerrainNodeId parent = t.node(c).parent;
        const auto& csb = t.node(c).surface;
        const SiblingSetId one = t.convert(c, static_cast<std::int64_t>(std::floor((csb.low - 64) / 64)) * 64,
                                           static_cast<std::int64_t>(std::ceil((csb.high + csb.ramp) / 64)) * 64);
        int columns = 0, converted = 0;
        for (TerrainNodeId s : t.siblings(t.node(parent).children).nodes) {
            const TerrainNode& sn = t.node(s);
            CHECK(sn.box.kind == NodeKind::Column && sn.box.log2Size == cartographer::kChunkLog2);
            if (sn.isLeaf()) ++columns;
            else ++converted;
        }
        CHECK(columns == 3 && converted == 1);
        for (TerrainNodeId k : t.siblings(one).nodes) CHECK(t.node(k).box.kind == NodeKind::Cube && t.node(k).box.log2Size == cartographer::kChunkLog2);
    }
    // Only the root holds data; merging frees everything below it.
    CHECK(TerrainTestAccess::nodesHoldingData(t) == std::vector<TerrainNodeId>{r});
    CHECK(t.liveNodes() > 20);
    t.merge(r);
    CHECK(t.liveNodes() == 1 && t.liveSets() == 0 && t.node(r).isLeaf());
    // Rule 3's flag: nodes over the edited chunk.
    const NodeBox chunk{NodeKind::Cube, {640, 1216, 0}, 6};
    t.setEditedLeaf(chunk);
    CHECK(t.node(r).edited);
    const SiblingSetId s = t.split(r);
    int flagged = 0;
    for (TerrainNodeId c : t.siblings(s).nodes) flagged += t.node(c).edited ? 1 : 0;
    CHECK(flagged == 1);
    // Evicting a root takes its tree.
    t.evictRoot(r);
    CHECK(t.roots().empty() && t.liveNodes() == 0 && t.liveSets() == 0);
    std::printf("  tree: %d certain and %d mixed cube children\n", certain, mixed);
}

// The 2D far field: every root covered exactly once by column leaves, each
// within its allowed spacing (or stopped where 3D would start, or certain),
// neighbours within one level, and no cube nodes.
void checkFarField(const Terrain& t, const Surveyor& s, const PlanStats& st) {
    CHECK(st.cubeNodes == 0);
    std::vector<TerrainNodeId> leaves, stack(t.roots().begin(), t.roots().end());
    while (!stack.empty()) {
        const TerrainNodeId id = stack.back();
        stack.pop_back();
        const TerrainNode& n = t.node(id);
        CHECK(n.box.kind == NodeKind::Column);
        if (!n.isRoot()) CHECK(t.node(n.parent).live && n.box.log2Size == t.node(n.parent).box.log2Size - 1);
        if (n.isLeaf()) leaves.push_back(id);
        else
            for (TerrainNodeId c : t.siblings(n.children).nodes) stack.push_back(c);
    }
    // Coverage: leaves don't overlap (distinct aligned squares nested in a
    // quadtree can't partly overlap) and their areas sum to the roots'.
    double area = 0;
    std::set<std::tuple<std::int64_t, std::int64_t, int>> seen;
    for (TerrainNodeId id : leaves) {
        const TerrainNode& n = t.node(id);
        area += sizeOf(n) * sizeOf(n);
        CHECK(seen.insert({n.box.min.x, n.box.min.y, n.box.log2Size}).second);
    }
    CHECK(area == static_cast<double>(t.roots().size()) * static_cast<double>(kRoot) * static_cast<double>(kRoot));
    int coarse = 0, stopped = 0;
    for (TerrainNodeId id : leaves) {
        const TerrainNode& n = t.node(id);
        CHECK(!unbalanced(t, n));
        if (s.wantsSplit(n)) {
            // Only a 3D candidate is left coarser than its distance asks.
            if (s.candidate3D(n.box.min.x, n.box.min.y, n.box.log2Size)) {
                ++stopped;
                CHECK(sizeOf(n) <= static_cast<double>(s.rules().max3DNode));
            } else {
                ++coarse;
            }
        }
    }
    CHECK(coarse == 0 && stopped <= st.candidates3D && st.would3D <= st.candidates3D && st.conversions == 0);
}

void testFarField() {
    SurveyorRules rules;
    rules.threeD = false;
    rules.stopWhere3D = true;  // the far field alone
    {
        Terrain t("far field test");
        WorldPos vp = landViewpoint(t);
        Surveyor s(t, rules);
        s.setViewpoint(vp);
        const PlanStats st = s.plan();
        CHECK(t.roots().size() == 9);
        checkFarField(t, s, st);
        CHECK(st.would3D > 0 && st.would3D <= 16);  // 3D only for a few small nodes by the viewpoint
        CHECK(st.peakTransientBytes > 0 && t.transientBytes() == 0);  // data kept within the pass only
        // The same tiles split one by one, each from the root, without reuse:
        // the same tree, node for node.
        {
            Terrain fresh("far field test");
            Surveyor plain(fresh, rules);
            plain.setViewpoint(vp);
            for (TerrainNodeId root : t.roots()) (void)fresh.loadRoot(t.node(root).box.min.x, t.node(root).box.min.y);
            std::map<std::tuple<std::int64_t, std::int64_t, int>, TerrainNodeId> made;
            for (TerrainNodeId root : fresh.roots()) made[{fresh.node(root).box.min.x, fresh.node(root).box.min.y, cartographer::kRootLog2}] = root;
            for (const auto& tile : s.plan2D()) {
                const TerrainNodeId id = made.at({tile.x, tile.y, tile.log2});
                for (TerrainNodeId c : fresh.siblings(fresh.split(id)).nodes)
                    made[{fresh.node(c).box.min.x, fresh.node(c).box.min.y, fresh.node(c).box.log2Size}] = c;
            }
            // Every planned tile exists in the planned pass's tree, the same
            // (tiles the 3D phase split further aren't in the plan).
            std::size_t compared = 0;
            bool same = true;
            for (const auto& [key, fid] : made) {
                const auto& [x, y, log2] = key;
                const TerrainNodeId id = columnLeafAt(t, static_cast<double>(x), static_cast<double>(y));
                // Walk up from the leaf over (x, y) to the tile of this size.
                TerrainNodeId n = id;
                while (n != kNoTerrainNode && t.node(n).box.log2Size < log2) n = t.node(n).parent;
                same = same && n != kNoTerrainNode && t.node(n).box.log2Size == log2 && t.node(n).box.min.x == x &&
                       t.node(n).box.min.y == y;
                if (n == kNoTerrainNode) continue;
                const TerrainNode& a = t.node(n);
                const TerrainNode& b = fresh.node(fid);
                same = same && a.surface.low == b.surface.low && a.surface.high == b.surface.high && a.surface.ramp == b.surface.ramp;
                ++compared;
            }
            CHECK(same && compared == made.size());
        }
        std::printf("  far field: %d splits, %d nodes, %d 3D candidates (%d would convert), %.0f ms\n", st.splits, st.columnNodes,
                    st.candidates3D, st.would3D, st.milliseconds);
        // Planning again changes nothing.
        const PlanStats again = s.plan();
        CHECK(again.splits == 0 && again.columnNodes == st.columnNodes);
        // Moving by a root keeps the six shared roots and refits the rest.
        vp.x += static_cast<double>(kRoot);
        vp.z = groundAt(t, vp.x, vp.y) + 2.0;
        s.setViewpoint(vp);
        const PlanStats moved = s.plan();
        CHECK(t.roots().size() == 9);
        checkFarField(t, s, moved);
    }
    // At a root corner: the roots meeting there.
    {
        Terrain t("far field test");
        Surveyor s(t, rules);
        s.setViewpoint({0.5, 0.5, groundAt(t, 0.5, 0.5)});
        const PlanStats st = s.plan();
        checkFarField(t, s, st);
        CHECK(t.roots().size() == 8);  // the diagonal root beyond the far corner is just past 2¹⁷
    }
    // 5,000 units up: the far field is coarser near the viewpoint, and
    // nothing goes 3D.
    {
        Terrain t("far field test");
        WorldPos vp = landViewpoint(t);
        vp.z += 5000.0;
        Surveyor s(t, rules);
        s.setViewpoint(vp);
        const PlanStats st = s.plan();
        checkFarField(t, s, st);
        CHECK(st.would3D == 0);
    }
}

// A column node's block mesh (terrain_mesh.h) on a made-up tile: heights in
// cells of 8 units, a step, a cliff taller than a slab, and a sea.
void testColumnMesh() {
    using cartographer::Grid;
    namespace terra = cartographer::terra;
    constexpr int n = 69, a = cartographer::kApronSamples;
    constexpr std::int64_t s = 8;
    const NodeBox box{NodeKind::Column, {1024, 2048, 0}, 9};
    auto heightCells = [](int i, int j) -> std::int64_t {
        if (i < 20) return -3;               // sea floor, 3 cells under sea level
        if (i < 40) return 5 + (j % 3);      // rolling land
        return 90;                           // a cliff top, more than a slab above the land
    };
    std::vector<float> top, water;
    std::vector<cartographer::WorldgenMaterial> mat, beneath;
    for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i) {
            const std::int64_t hc = heightCells(i - a, j - a);
            top.push_back(static_cast<float>(hc * s));
            water.push_back(static_cast<float>(hc < 0 ? 0 : hc * s));
            mat.push_back(hc < 0 ? terra::kGravel : terra::kGrass);
            beneath.push_back(hc < 0 ? terra::kStone : terra::kDirt);
        }
    const std::array<std::int64_t, 3> origin{box.min.x - a * s, box.min.y - a * s, 0};
    const cartographer::ColumnTop ct{Grid(origin, s, {n, n, 1}, top), Grid(origin, s, {n, n, 1}, water), mat, beneath};
    const WorldgenTranslation tr(terra::palette(), testStates());
    ColumnMeshStats st;
    const std::vector<WorldMesh> meshes = meshColumnNode(box, ct, tr, testStates(), {}, &st);
    // Faces as absolute unit faces (cell, face).
    std::set<std::tuple<int, int, std::int64_t, int>> tops, sides, waterFaces;
    bool inRange = true;
    for (const WorldMesh& m : meshes) {
        CHECK(m.cellLog2 == 3 && m.origin.x == 1024.0 && m.origin.y == 2048.0);
        const std::int64_t z0 = static_cast<std::int64_t>(m.origin.z) / s;
        CHECK(static_cast<std::int64_t>(m.origin.z) % (64 * s) == 0);
        for (int t2 = 0; t2 < 2; ++t2)
            for (std::uint64_t raw : t2 ? m.translucentQuads : m.quads) {
                const quad::Quad q = quad::unpack(raw);
                inRange = inRange && q.cell.x >= 0 && q.cell.x < 64 && q.cell.y >= 0 && q.cell.y < 64 && q.cell.z >= 0 && q.cell.z < 64;
                for (int u = 0; u < q.w; ++u)
                    for (int v = 0; v < q.h; ++v) {
                        glm::ivec3 c = q.cell;
                        c[quad::kBitAxis[q.face]] += u;
                        c[quad::kRowAxis[q.face]] += v;
                        const auto key = std::make_tuple(c.x, c.y, z0 + c.z, static_cast<int>(q.face));
                        if (t2) waterFaces.insert(key);
                        else if (q.face == orient::PosZ) CHECK(tops.insert(key).second);  // once each
                        else sides.insert(key);
                    }
            }
    }
    CHECK(inRange && meshes.size() >= 2);  // the cliff needs a second slab
    // Every column's top, at its height; water over the sea floor, at sea level.
    for (int j = 0; j < 64; ++j)
        for (int i = 0; i < 64; ++i) {
            const std::int64_t hc = heightCells(i, j);
            CHECK(tops.count({i, j, hc - 1, static_cast<int>(orient::PosZ)}) == 1);
            CHECK(waterFaces.count({i, j, -1, static_cast<int>(orient::PosZ)}) == (hc < 0 ? 1u : 0u));
        }
    CHECK(tops.size() == 64 * 64);
    // The cliff's face down to the land at x = 40, every cell; the land's
    // face down to the sea floor at x = 20.
    for (int j = 0; j < 64; ++j) {
        for (std::int64_t z = heightCells(39, j); z < 90; ++z) CHECK(sides.count({40, j, z, static_cast<int>(orient::NegX)}) == 1);
        for (std::int64_t z = -3; z < heightCells(20, j); ++z) CHECK(sides.count({20, j, z, static_cast<int>(orient::NegX)}) == 1);
    }
    // Skirts: at the tile's edge, sides reach two cells below the neighbour's
    // top (the apron, the same heights here), and not without them.
    CHECK(sides.count({63, 10, 90 - 3, static_cast<int>(orient::PosX)}) == 0);  // the neighbour is as high: no side
    std::vector<float> lower = top;
    for (int j = 0; j < n; ++j) lower[static_cast<std::size_t>((n - 1) + n * j)] = lower[static_cast<std::size_t>((n - 2) + n * j)] =
                                    lower[static_cast<std::size_t>((n - 3) + n * j)] = 80.0f * s;
    const cartographer::ColumnTop stepped{Grid(origin, s, {n, n, 1}, lower), Grid(origin, s, {n, n, 1}, water), mat, beneath};
    auto edgeSides = [&](bool skirts) {
        std::set<std::int64_t> zs;
        for (const WorldMesh& m : meshColumnNode(box, stepped, tr, testStates(), {skirts}, nullptr)) {
            const std::int64_t z0 = static_cast<std::int64_t>(m.origin.z) / s;
            for (std::uint64_t raw : m.quads) {
                const quad::Quad q = quad::unpack(raw);
                if (q.face != orient::PosX || q.cell.x != 63 || q.cell.y != 10) continue;
                for (int v = 0; v < q.h; ++v) zs.insert(z0 + q.cell.z + v);
            }
        }
        return zs;
    };
    const auto withSkirt = edgeSides(true), without = edgeSides(false);
    CHECK(!without.empty() && *without.begin() == 80 && withSkirt.size() == without.size() + 2 && *withSkirt.begin() == 78);
    std::printf("  column mesh: %zu top, %zu side, %zu skirt, %zu water quads in %zu slabs\n", st.topQuads, st.sideQuads, st.skirtQuads,
                st.waterQuads, st.slabs);
}

}  // namespace

// 2 units over the ground at landViewpoint's column: its 64-unit 2D leaf's
// surface (the root's tops are rounded to 1,024 units, too coarse).
WorldPos groundViewpoint(const std::string& seed) {
    SurveyorRules flat;
    flat.threeD = false;
    Terrain probe(seed);
    Surveyor ps(probe, flat);
    const WorldPos land = landViewpoint(probe);
    ps.setViewpoint({land.x, land.y, 0.0});
    (void)ps.plan();
    const TerrainNode& g = probe.node(columnLeafAt(probe, land.x, land.y));
    return {land.x, land.y, (g.surface.low + g.surface.high) / 2.0 + 2.0};
}

// Replanning as the viewpoint moves (v0.2.12): walked in steps, within a
// small budget a pass, with uploads installed late. Every frame, no drawn
// node has a drawn ancestor, and each root is covered once by drawn nodes
// (after the first plan is installed, nothing gaps). Settled and installed,
// the tree is the one planned fresh at the end, and only live nodes' items
// are drawn.
void testReplan() {
    const std::string seed = "replan test";
    SurveyorRules rules = TerrainView::defaultRules();
    rules.realBlocks = 96.0;  // a small 3D patch: the test's cost
    TerrainView view(seed, registry(), 1, rules);
    std::map<std::uint32_t, std::uint64_t> installed;  // the renderer's side
    std::map<std::uint32_t, bool> drawn;
    std::vector<TerrainView::Upload> queue;
    auto installSome = [&](std::size_t n) {
        std::size_t k = 0;
        for (; k < queue.size() && k < n; ++k) {
            std::uint64_t& v = installed[queue[k].item];
            v = std::max(v, queue[k].version);
        }
        queue.erase(queue.begin(), queue.begin() + static_cast<std::ptrdiff_t>(k));
    };
    auto applyFlags = [&] {
        for (const auto& [item, d] : view.drawFlags([&](std::uint32_t item) {
                 const auto it = installed.find(item);
                 return it == installed.end() ? std::uint64_t{0} : it->second;
             }))
            drawn[item] = d;
    };
    auto isDrawn = [&](TerrainNodeId id) {
        const std::vector<std::uint32_t> items = view.itemsOf(id);
        if (items.empty()) return false;
        bool all = true, any = false;
        for (std::uint32_t i : items) {
            const bool d = drawn.count(i) && drawn.at(i);
            all = all && d;
            any = any || d;
        }
        CHECK(all == any);  // a node's slabs are drawn together
        return all;
    };
    // Drawn area per root, and no drawn node under a drawn one.
    bool overlaps = false, gaps = false;
    auto checkCover = [&] {
        const Terrain& t = view.terrain();
        for (TerrainNodeId r : t.roots()) {
            double area = 0;
            std::vector<std::pair<TerrainNodeId, bool>> stack{{r, false}};
            while (!stack.empty()) {
                const auto [id, under] = stack.back();
                stack.pop_back();
                const bool d = isDrawn(id);
                if (d && under) overlaps = true;
                const TerrainNode& n = t.node(id);
                // A column drawing its 3D covers its area (holes in it are
                // the 3D's, filling in); its own 2D must be off.
                const bool as3D = view.swapped(id);
                if (as3D && d) overlaps = true;
                if (d || as3D) area += sizeOf(n) * sizeOf(n);
                if (as3D) {
                    std::vector<TerrainNodeId> cubes(t.siblings(n.children).nodes);
                    while (!cubes.empty()) {
                        const TerrainNodeId c = cubes.back();
                        cubes.pop_back();
                        const TerrainNode& cn = t.node(c);
                        if (!cn.isLeaf()) {
                            if (isDrawn(c)) overlaps = true;  // only leaves draw in 3D
                            cubes.insert(cubes.end(), t.siblings(cn.children).nodes.begin(), t.siblings(cn.children).nodes.end());
                        }
                    }
                    continue;
                }
                if (!n.isLeaf())
                    for (TerrainNodeId c : t.siblings(n.children).nodes) stack.push_back({c, under || d});
            }
            if (area != static_cast<double>(kRoot) * static_cast<double>(kRoot)) gaps = true;
        }
    };
    // The first plan, in full, installed.
    WorldPos vp = groundViewpoint(seed);
    for (TerrainView::Upload& u : view.update(vp)) queue.push_back(std::move(u));
    CHECK(view.settled());
    installSome(queue.size());
    applyFlags();
    checkCover();
    CHECK(!overlaps && !gaps);
    // The walk: 40 steps of 50 units (past kReplanDistance each), 1 ms of
    // splitting a pass, 20 uploads installed a frame.
    int frames = 0, passes = 0, splits = 0, merges = 0;
    std::size_t retired = 0;
    for (int step = 0; step < 40; ++step) {
        vp.x += 50.0;
        for (int f = 0; f < 4; ++f, ++frames) {
            std::vector<TerrainView::Upload> made = view.update(vp, 1.0);
            if (!made.empty() || !view.settled()) {
                ++passes;
                splits += view.stats().plan.splits;
                merges += view.stats().plan.merges;
                retired += view.stats().retired;
            }
            for (TerrainView::Upload& u : made) queue.push_back(std::move(u));
            installSome(20);
            applyFlags();
            checkCover();
        }
    }
    // Settle and install.
    while (!view.settled()) {
        for (TerrainView::Upload& u : view.update(vp, 1.0)) queue.push_back(std::move(u));
        ++frames;
    }
    installSome(queue.size());
    applyFlags();
    checkCover();
    CHECK(!overlaps && !gaps);
    CHECK(splits > 0 && merges > 0 && retired > 0);
    // The same tree as planned fresh there.
    Terrain fresh(seed);  // with the view's rules
    Surveyor fs(fresh, rules);
    fs.setViewpoint(vp);
    (void)fs.plan();
    auto leafTiles = [](const Terrain& t) {
        std::set<std::tuple<int, std::int64_t, std::int64_t, std::int64_t, int, bool>> out;
        std::vector<TerrainNodeId> stack(t.roots().begin(), t.roots().end());
        while (!stack.empty()) {
            const TerrainNodeId id = stack.back();
            stack.pop_back();
            const TerrainNode& n = t.node(id);
            if (n.isLeaf()) out.insert({static_cast<int>(n.box.kind), n.box.min.x, n.box.min.y, n.box.min.z, n.box.log2Size, n.made});
            else
                for (TerrainNodeId c : t.siblings(n.children).nodes) stack.push_back(c);
        }
        return out;
    };
    CHECK(leafTiles(view.terrain()) == leafTiles(fresh));
    if (leafTiles(view.terrain()) != leafTiles(fresh)) {
        const auto a = leafTiles(view.terrain()), b = leafTiles(fresh);
        for (const auto& [kind, x, y, z, l, made] : a)
            if (!b.count({kind, x, y, z, l, made}))
                std::printf("    walked only: kind %d (%lld, %lld, %lld) %d%s\n", kind, (long long)x, (long long)y, (long long)z, 1 << l, made ? "" : " unmade");
        for (const auto& [kind, x, y, z, l, made] : b)
            if (!a.count({kind, x, y, z, l, made}))
                std::printf("    fresh only: kind %d (%lld, %lld, %lld) %d%s\n", kind, (long long)x, (long long)y, (long long)z, 1 << l, made ? "" : " unmade");
        std::printf("    viewpoint (%.0f, %.0f, %.0f)\n", vp.x, vp.y, vp.z);
    }
    // Every drawn item belongs to a live leaf, installed at its latest
    // version; every converted column has swapped to 3D.
    std::set<std::uint32_t> leafItems;
    int chunks = 0, swappedColumns = 0, convertedColumns = 0;
    {
        const Terrain& t = view.terrain();
        std::vector<TerrainNodeId> stack(t.roots().begin(), t.roots().end());
        while (!stack.empty()) {
            const TerrainNodeId id = stack.back();
            stack.pop_back();
            const TerrainNode& n = t.node(id);
            if (n.isLeaf()) {
                for (std::uint32_t i : view.itemsOf(id)) leafItems.insert(i);
                chunks += n.box.kind == NodeKind::Cube && !view.itemsOf(id).empty() ? 1 : 0;
                continue;
            }
            if (n.box.kind == NodeKind::Column && t.node(t.siblings(n.children).nodes.front()).box.kind == NodeKind::Cube) {
                ++convertedColumns;
                swappedColumns += view.swapped(id) ? 1 : 0;
            }
            for (TerrainNodeId c : t.siblings(n.children).nodes) stack.push_back(c);
        }
    }
    bool onlyLeaves = true;
    for (const auto& [item, d] : drawn)
        if (d) onlyLeaves = onlyLeaves && leafItems.count(item) && installed[item] == view.latestVersion(item);
    CHECK(onlyLeaves && !leafItems.empty() && chunks > 0 && convertedColumns > 0 && swappedColumns == convertedColumns);
    std::printf("  replan: %d frames, %d passes, %d splits, %d merges, %zu items retired; %d 3D chunks drawn in %d columns\n", frames,
                passes, splits, merges, retired, chunks, convertedColumns);
}


// full3D (owner, 2026-12-03): around a viewpoint on the ground, every chunk
// column within realBlocks of a converted column has its one top chunk made
// (unless a certain node above stopped the descent), nothing else at chunk
// size; planning again changes nothing; and moving away undoes it.
void test3D() {
    SurveyorRules rules;
    rules.threeD = true;
    rules.full3D = true;
    rules.realBlocks = 96.0;  // a small patch: the test's cost
    Terrain t("3d test");
    const WorldPos vp = groundViewpoint("3d test");
    Surveyor s(t, rules);
    s.setViewpoint(vp);
    const PlanStats st = s.plan();
    CHECK(st.complete && st.conversions > 0);
    // Chunk leaves made, by chunk column; the converted columns' targets.
    std::map<std::pair<std::int64_t, std::int64_t>, int> madeChunks;
    int converted = 0, columnsWithTargets = 0;
    std::vector<TerrainNodeId> stack(t.roots().begin(), t.roots().end());
    while (!stack.empty()) {
        const TerrainNodeId id = stack.back();
        stack.pop_back();
        const TerrainNode& n = t.node(id);
        if (n.box.kind == NodeKind::Cube && n.isLeaf() && n.made && n.box.log2Size == cartographer::kChunkLog2)
            madeChunks[{n.box.min.x, n.box.min.y}]++;
        if (n.isLeaf()) continue;
        const SiblingSet& kids = t.siblings(n.children);
        if (n.box.kind == NodeKind::Column && t.node(kids.nodes.front()).box.kind == NodeKind::Cube) {
            ++converted;
            columnsWithTargets += s.targets3D(id).empty() ? 0 : 1;
        }
        for (TerrainNodeId c : kids.nodes) stack.push_back(c);
    }
    CHECK(converted > 0 && columnsWithTargets == converted);
    bool onePerColumn = true;
    for (const auto& [xy, count] : madeChunks) onePerColumn = onePerColumn && count == 1;
    CHECK(onePerColumn && !madeChunks.empty());
    // Every chunk made is within reach.
    // Planning again changes nothing.
    const PlanStats again = s.plan();
    CHECK(again.splits == 0 && again.conversions == 0 && again.merges == 0 && again.madeAlone == 0);
    // Far away (a root over), the 3D is undone.
    s.setViewpoint({vp.x + static_cast<double>(kRoot), vp.y, vp.z});
    const PlanStats away = s.plan();
    CHECK(away.cubeNodes == 0 || away.conversions > 0);
    std::printf("  3D: %d converted columns, %zu chunk columns with their top chunk, %d unmade cube nodes, %.0f ms\n", converted,
                madeChunks.size(), st.unmade, st.milliseconds);
}

void runTerrainTreeTests() {
    testTree();
    test3D();
    testFarField();
    testReplan();
    testColumnMesh();
}

// beacon_tests --time-far-field (Release): the 2D far field out to the view
// radius for a few viewpoints, nothing 3D (versions.md v0.2.12; owner,
// 2026-11-29: measure the 2D layer alone first).
void timeFarField() {
    SurveyorRules rules;
    rules.threeD = false;
    rules.stopWhere3D = true;
    struct Spot {
        const char* name;
        WorldPos at;
    };
    Terrain probe("lantern");
    const WorldPos land = landViewpoint(probe);
    // A coast: a root sample on land next to one at sea.
    // (By `surface`: the root's block tops are rounded to 1,024 units.)
    WorldPos coast = land;
    {
        const cartographer::NodeData& rd = probe.rootData(probe.roots().front());
        const cartographer::TerrainInputs in{rd.box(), rd.fields()};
        const auto& top = rd.top()->top;
        bool found = false;
        for (int j = 20; j < 110 && !found; ++j)
            for (int i = 20; i < 110 && !found; ++i)
                if (cartographer::surfaceAt(in, i, j) > 5.0 && cartographer::surfaceAt(in, i + 1, j) < -5.0) {
                    const auto p = top.position(i, j);
                    coast = {static_cast<double>(p[0]) + 512.0, static_cast<double>(p[1]) + 0.5, 2.0};
                    found = true;
                }
        CHECK(found);
    }
    const Spot spots[] = {{"land, inside a root", land},
                          {"a coast", coast},
                          {"a root corner", {0.5, 0.5, groundAt(probe, 0.5, 0.5) + 2.0}},
                          {"5,000 units up", {land.x, land.y, land.z + 5000.0}}};
    for (const Spot& sp : spots) {
        {
            // The same, every split from the root (no reuse): what reuse saves.
            SurveyorRules plain = rules;
            plain.reuseParentData = false;
            Terrain t("lantern");
            Surveyor s(t, plain);
            s.setViewpoint(sp.at);
            const PlanStats st = s.plan();
            std::printf("%s, without reuse: %.0f ms in all, %.0f ms in splits\n", sp.name, st.milliseconds, st.splitMilliseconds);
        }
        Terrain t("lantern");
        Surveyor s(t, rules);
        s.setViewpoint(sp.at);
        const PlanStats st = s.plan();
        std::printf("%s, at (%.0f, %.0f, %.0f):\n", sp.name, sp.at.x, sp.at.y, sp.at.z);
        std::printf("  %zu roots, %d splits, %d nodes; %d 3D candidates, %d of them would convert\n", t.roots().size(), st.splits,
                    st.columnNodes, st.candidates3D, st.would3D);
        std::printf("  %.0f ms in all, %.0f ms in splits (roots: %.0f ms); tree memory %.1f KiB (%zu B a node); data kept within the pass at most %.1f KiB\n",
                    st.milliseconds, st.splitMilliseconds, st.milliseconds - st.splitMilliseconds,
                    static_cast<double>(st.treeBytes) / 1024.0, sizeof(TerrainNode), static_cast<double>(st.peakTransientBytes) / 1024.0);
        std::printf("  node size  splits  ms/split  leaves\n");
        for (auto it = st.bySize.rbegin(); it != st.bySize.rend(); ++it)
            std::printf("  %9lld  %6d  %8.2f  %6d\n", static_cast<long long>(std::int64_t{1} << it->first), it->second.splits,
                        it->second.splits ? it->second.milliseconds / it->second.splits : 0.0, it->second.leaves);
    }
}

// beacon_tests --time-replan (Release): the in-game view replanned as the
// camera moves in a straight line at a few speeds, 60 frames a second, 4 ms
// of splitting a frame (app.cpp's budget), meshing included. Per frame that
// planned: the time in update() (plan plus meshing), splits and meshes.
void timeReplan() {
    struct Speed {
        const char* name;
        double unitsPerSecond;
    };
    const Speed speeds[] = {{"walking (free fly, 4 u/s)", 4.0}, {"fast (free fly x4, 16 u/s)", 16.0},
                            {"flying (64 u/s)", 64.0}, {"fast flying (256 u/s)", 256.0}};
    Terrain probe("lantern");
    const WorldPos start = landViewpoint(probe);
    for (const Speed& sp : speeds) {
        TerrainView view("lantern", registry(), 1);
        WorldPos vp = start;
        (void)view.update(vp);
        const double seconds = 1600.0 / sp.unitsPerSecond < 60.0 ? 1600.0 / sp.unitsPerSecond : 60.0;
        const int frames = static_cast<int>(seconds * 60.0);
        int planned = 0, unfinished = 0, splits = 0, merges = 0, worstSplits = 0;
        std::size_t meshes = 0, retired = 0;
        double total = 0, worst = 0;
        std::vector<double> times;
        for (int f = 0; f < frames; ++f) {
            vp.x += sp.unitsPerSecond / 60.0;
            const auto t0 = std::chrono::steady_clock::now();
            const std::uint64_t before = view.passes();
            (void)view.update(vp, 4.0);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            if (view.passes() == before) continue;
            if (std::getenv("BEACON_REPLAN_TRACE"))
                std::printf("    frame %d: %d splits, %d merges, %zu meshes, %.2f ms (plan %.2f, splits %.2f, meshing %.2f)%s\n", f,
                            view.stats().plan.splits, view.stats().plan.merges, view.stats().items, ms,
                            view.stats().plan.milliseconds, view.stats().plan.splitMilliseconds, view.stats().meshMs,
                            view.settled() ? "" : " unfinished");
            ++planned;
            unfinished += view.settled() ? 0 : 1;
            splits += view.stats().plan.splits;
            merges += view.stats().plan.merges;
            worstSplits = std::max(worstSplits, view.stats().plan.splits);
            meshes += view.stats().items;
            retired += view.stats().retired;
            total += ms;
            worst = std::max(worst, ms);
            times.push_back(ms);
        }
        std::sort(times.begin(), times.end());
        const double median = times.empty() ? 0.0 : times[times.size() / 2];
        std::printf("%s, %.0f units in %.0f s (%d frames):\n", sp.name, sp.unitsPerSecond * seconds, seconds, frames);
        std::printf("  %d frames planned (%d unfinished), %d splits, %d merges, %zu meshes made, %zu retired\n", planned, unfinished,
                    splits, merges, meshes, retired);
        std::printf("  update(): median %.2f ms, worst %.2f ms, mean over all frames %.3f ms; most splits in a frame %d\n", median,
                    worst, total / frames, worstSplits);
    }
}

// beacon_tests --time-3d (Release): the whole plan with the 3D layer as the
// view runs it (conversion, every mixed cube node split to chunks; owner,
// 2026-12-03: full detail first), nothing meshed. Per viewpoint: the
// conversions, splits and time by node size, cube leaves by certainty, and
// the data kept within the pass at most; with each level's data reused (and,
// with BEACON_3D_NO_REUSE set, again with every split from the root).
// How each made chunk's four sides meet the chunk column beside it: that
// column's chunk at the same height, higher (the side faces a below-surface
// chunk left unmade), lower (the side faces air), or no chunk there (beyond
// reach, or a column not converted). A measurement for the seams.
void seamReport(const Terrain& t) {
    std::map<std::pair<std::int64_t, std::int64_t>, std::int64_t> chunkZ;
    std::vector<TerrainNodeId> stack(t.roots().begin(), t.roots().end());
    while (!stack.empty()) {
        const TerrainNodeId id = stack.back();
        stack.pop_back();
        const TerrainNode& n = t.node(id);
        if (n.box.kind == NodeKind::Cube && n.isLeaf() && n.made && n.box.log2Size == cartographer::kChunkLog2)
            chunkZ[{n.box.min.x, n.box.min.y}] = n.box.min.z;
        if (n.isLeaf()) continue;
        for (TerrainNodeId c : t.siblings(n.children).nodes) stack.push_back(c);
    }
    const std::int64_t c = std::int64_t{1} << cartographer::kChunkLog2;
    int same = 0, higher = 0, lower = 0, none = 0;
    std::map<std::int64_t, int> steps;  // |dz| in chunks, for the sides that differ
    for (const auto& [xy, z] : chunkZ)
        for (const auto& [dx, dy] : {std::pair{c, std::int64_t{0}}, {-c, 0}, {0, c}, {0, -c}}) {
            const auto it = chunkZ.find({xy.first + dx, xy.second + dy});
            if (it == chunkZ.end()) ++none;
            else if (it->second == z) ++same;
            else {
                (it->second > z ? higher : lower)++;
                steps[std::abs(it->second - z) / c]++;
            }
        }
    std::printf("  chunk sides: %d beside the same height, %d beside a higher chunk, %d beside a lower one, %d beside none\n", same,
                higher, lower, none);
    for (const auto& [k, n] : steps) std::printf("    %d sides with a step of %lld chunks\n", n, static_cast<long long>(k));
}

void time3D() {
    struct Spot {
        const char* name;
        WorldPos at;
    };
    // The ground under (x, y): the 64-unit 2D leaf there, planned from
    // above it (its bounds are within a unit or two at that size).
    auto groundUnder = [](double x, double y) {
        SurveyorRules flat;
        flat.threeD = false;
        Terrain t("lantern");
        Surveyor s(t, flat);
        s.setViewpoint({x, y, 0.0});
        (void)s.plan();
        const TerrainNode& n = t.node(columnLeafAt(t, x, y));
        return (n.surface.low + n.surface.high) / 2.0;
    };
    const double g = groundUnder(77824.0, 38912.0);
    std::printf("the ground under far-field.json's camera: %.0f\n", g);
    const Spot spots[] = {{"far-field.json's camera", {77824.0, 38912.0, 640.0}},
                          {"there, 2 above the ground", {77824.0, 38912.0, g + 2.0}},
                          {"there, 100 above the ground", {77824.0, 38912.0, g + 100.0}}};
    for (const Spot& sp : spots)
        for (bool reuse : {true, false}) {
            if (!reuse && !std::getenv("BEACON_3D_NO_REUSE")) continue;  // slower still: on request
            SurveyorRules rules;
            rules.threeD = true;
            rules.full3D = true;
            rules.reuseParentData = reuse;
            Terrain t("lantern");
            Surveyor s(t, rules);
            s.setViewpoint(sp.at);
            // BEACON_3D_BUDGET_MS caps the splitting (an unfinished plan says so).
            const char* cap = std::getenv("BEACON_3D_BUDGET_MS");
            const PlanStats st = s.plan(cap ? std::atof(cap) : std::numeric_limits<double>::infinity());
            if (!st.complete) std::printf("  (unfinished: the budget ran out)\n");
            std::printf("%s (%.0f, %.0f, %.0f), %s:\n", sp.name, sp.at.x, sp.at.y, sp.at.z,
                        reuse ? "data reused" : "every split from the root");
            std::printf("  %.0f ms in all, %.0f in splits and conversions; %d conversions, %d splits; %d cube nodes, %d column nodes\n",
                        st.milliseconds, st.splitMilliseconds, st.conversions, st.splits, st.cubeNodes, st.columnNodes);
            const auto chunks = st.cubeLeaves.count(cartographer::kChunkLog2) ? st.cubeLeaves.at(cartographer::kChunkLog2) : std::array<int, 4>{};
            std::printf("  chunks made: %d mixed, %d air, %d water, %d solid; %d cube nodes left unmade; %d made by themselves\n",
                        chunks[0], chunks[1], chunks[2], chunks[3], st.unmade, st.madeAlone);
            std::printf("  data kept within the pass at most %.1f MiB; tree %.1f KiB\n",
                        static_cast<double>(st.peakTransientBytes) / (1024.0 * 1024.0), static_cast<double>(st.treeBytes) / 1024.0);
            if (!reuse) continue;
            seamReport(t);
            std::printf("  node size  splits  ms/split  cube leaves: mixed  air  water  solid\n");
            for (auto it = st.bySize.rbegin(); it != st.bySize.rend(); ++it) {
                if (it->first > cartographer::kCubeCeilingLog2) continue;
                const auto cl = st.cubeLeaves.count(it->first) ? st.cubeLeaves.at(it->first) : std::array<int, 4>{};
                std::printf("  %9lld  %6d  %8.2f  %18d %4d %6d %6d\n", static_cast<long long>(std::int64_t{1} << it->first),
                            it->second.splits, it->second.splits ? it->second.milliseconds / it->second.splits : 0.0, cl[0], cl[1],
                            cl[2], cl[3]);
            }
        }
}
