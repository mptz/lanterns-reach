// Tests: the terrain trees (terrain_tree.h) and the Surveyor (surveyor.h)
// (versions.md v0.2.12, "Two trees"): the store (roots, children as boxes,
// building, merges, what is kept), the Surveyor's quadtree (coverage, detail
// by distance and the cap, 2:1 balance), the octree (only what may show
// the surface is made; filling in), and the view (the mosaic, the 2D hidden
// under 3D). Its own ctest entry (terrain_tree). Registered through
// beacon_tests.cpp.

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
constexpr std::int64_t kChunk = std::int64_t{1} << cartographer::kChunkLog2;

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

// The column leaf over (x, y) in the quadtree, or none outside the roots.
TerrainNodeId columnLeafAt(const Terrain& t, double x, double y) {
    for (TerrainNodeId r : t.roots()) {
        const auto& b = t.node(r).box;
        if (x < static_cast<double>(b.min.x) || x >= static_cast<double>(b.min.x + kRoot) || y < static_cast<double>(b.min.y) ||
            y >= static_cast<double>(b.min.y + kRoot))
            continue;
        TerrainNodeId n = r;
        while (!t.node(n).isLeaf()) {
            TerrainNodeId next = kNoTerrainNode;
            for (TerrainNodeId c : t.siblings(t.node(n).children).nodes) {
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

// 2:1 balance in the quadtree: no column leaf has a neighbour two or more
// sizes finer. Samples just outside each edge, at the centres of the
// quarter-size cells along it.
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

// A land column of the root at the origin (the root made, if it isn't).
WorldPos landViewpoint(Terrain& t) {
    const TerrainNodeId r = t.addColumnRoot(0, 0);
    if (!t.node(r).made) (void)t.build();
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

// Marks out and builds in full.
PlanStats planAndBuild(Terrain& t, Surveyor& s, BuildStats* built = nullptr) {
    const PlanStats st = s.plan();
    const BuildStats b = t.build();
    if (built) *built = b;
    return st;
}

// Every node of the trees, by (kind, x, y, z, log2), for comparing shapes.
std::set<std::tuple<int, std::int64_t, std::int64_t, std::int64_t, int>> shapeOf(const Terrain& t) {
    std::set<std::tuple<int, std::int64_t, std::int64_t, std::int64_t, int>> out;
    std::vector<TerrainNodeId> stack(t.roots().begin(), t.roots().end());
    stack.insert(stack.end(), t.cubeRoots().begin(), t.cubeRoots().end());
    while (!stack.empty()) {
        const TerrainNodeId id = stack.back();
        stack.pop_back();
        const TerrainNode& n = t.node(id);
        out.insert({static_cast<int>(n.box.kind), n.box.min.x, n.box.min.y, n.box.min.z, n.box.log2Size});
        if (!n.isLeaf())
            for (TerrainNodeId c : t.siblings(n.children).nodes) stack.push_back(c);
    }
    return out;
}

// The octree's chunk leaves, each with whether a certain node is over it.
std::vector<std::pair<TerrainNodeId, bool>> chunkLeaves(const Terrain& t) {
    std::vector<std::pair<TerrainNodeId, bool>> out;
    std::vector<std::pair<TerrainNodeId, bool>> stack;
    for (TerrainNodeId r : t.cubeRoots()) stack.push_back({r, false});
    while (!stack.empty()) {
        const auto [id, under] = stack.back();
        stack.pop_back();
        const TerrainNode& n = t.node(id);
        const bool certainHere = under || n.certain();
        if (!n.isLeaf()) {
            for (TerrainNodeId c : t.siblings(n.children).nodes) stack.push_back({c, certainHere});
            continue;
        }
        if (n.box.log2Size == cartographer::kChunkLog2) out.push_back({id, under});
    }
    return out;
}

// The octree when the tree is idle: every chunk leaf at its column's top
// chunk, or asked for from above, is made, unless a certain node is over
// it; and every chunk made was one of those.
void checkOctree(const Terrain& t, int* madeOut = nullptr) {
    int made = 0;
    bool topsMade = true, fillsMade = true, onlyWanted = true;
    for (const auto& [id, under] : chunkLeaves(t)) {
        const TerrainNode& n = t.node(id);
        const auto top = t.topChunk(n.box.min.x, n.box.min.y);
        const bool atTop = top && static_cast<std::int64_t>(*top) * kChunk == n.box.min.z;
        const bool fill = t.fillWanted(n.box);
        if (!under && atTop) topsMade = topsMade && n.made;
        if (!under && fill) fillsMade = fillsMade && n.made;
        if (n.made) {
            ++made;
            // Made as a top chunk or a fill-in (a top estimate may have been
            // lowered since).
            onlyWanted = onlyWanted && (fill || (top && static_cast<std::int64_t>(*top) * kChunk <= n.box.min.z));
        }
    }
    CHECK(topsMade && fillsMade && onlyWanted);
    if (madeOut) *madeOut = made;
}

void testTree() {
    Terrain t("tree test");
    const TerrainNodeId r = t.addColumnRoot(0, 0);
    CHECK(t.addColumnRoot(0, 0) == r && t.roots().size() == 1 && !t.node(r).made);  // added once, a box
    CHECK(fires([&] { (void)t.addColumnRoot(5, 0); }));                                   // off the grid
    CHECK(fires([&] { (void)t.addCubeRoot({NodeKind::Cube, {kRoot, 0, 0}, 10}); }));     // no column root under it
    BuildStats b = t.build();
    CHECK(t.node(r).made && t.idle() && b.requests == 1 && b.columnRequests == 1);
    CHECK(t.rootData(r).fields().size() > 0 && t.node(r).surface.high >= t.node(r).surface.low);
    // Children as boxes, then built by one request.
    const SiblingSetId s = t.addChildren(r);
    CHECK(fires([&] { (void)t.addChildren(r); }));  // already has them
    CHECK(t.siblings(s).nodes.size() == 4 && !t.idle());
    for (TerrainNodeId c : t.siblings(s).nodes) CHECK(!t.node(c).made && t.node(c).box.log2Size == cartographer::kRootLog2 - 1);
    b = t.build();
    CHECK(b.requests == 1 && b.nodesMade == 4 && t.idle());
    for (TerrainNodeId c : t.siblings(s).nodes) {
        const TerrainNode& n = t.node(c);
        CHECK(n.made && n.surface.low >= t.node(r).surface.low - 1e-6 && n.surface.high <= t.node(r).surface.high + 1e-6);
    }
    // Two levels marked out at once: built coarse to fine, a level per request.
    const TerrainNodeId c0 = t.siblings(s).nodes.front();
    const SiblingSetId s1 = t.addChildren(c0);
    (void)t.addChildren(t.siblings(s1).nodes.front());
    b = t.build();
    CHECK(b.requests == 2 && b.nodesMade == 8 && t.idle());
    // Idle, only the root holds data.
    CHECK(TerrainTestAccess::nodesHoldingData(t) == std::vector<TerrainNodeId>{r});
    // A cube root over it: made only for chunks it may show (none wanted
    // here: no estimate reaches it, far above the ground).
    const TerrainNodeId cr = t.addCubeRoot({NodeKind::Cube, {0, 0, 1 << 13}, 10});
    (void)t.addChildren(cr);
    b = t.build();
    CHECK(b.requests == 0 && !t.node(cr).made && t.idle());
    CHECK(fires([&] { t.removeRoot(r); }));  // a cube root still over it
    t.removeRoot(cr);
    t.merge(r);
    CHECK(t.liveNodes() == 1 && t.liveSets() == 0 && t.node(r).isLeaf());
    t.removeRoot(r);
    CHECK(t.roots().empty() && t.liveNodes() == 0 && t.liveSets() == 0);
}

// The quadtree: every root covered exactly once by column leaves, none
// coarser than its distance and the cap ask, none finer than the cap,
// neighbours within one level.
void checkQuadtree(const Terrain& t, const Surveyor& s) {
    std::vector<TerrainNodeId> leaves, stack(t.roots().begin(), t.roots().end());
    bool kinds = true, links = true, fine = true;
    while (!stack.empty()) {
        const TerrainNodeId id = stack.back();
        stack.pop_back();
        const TerrainNode& n = t.node(id);
        kinds = kinds && n.box.kind == NodeKind::Column && n.made;
        if (!n.isRoot()) links = links && t.node(n.parent).live && n.box.log2Size == t.node(n.parent).box.log2Size - 1;
        fine = fine && sizeOf(n) / cartographer::kGridSamples >= s.capSpacing();
        if (n.isLeaf()) leaves.push_back(id);
        else
            for (TerrainNodeId c : t.siblings(n.children).nodes) stack.push_back(c);
    }
    CHECK(kinds && links && fine);
    double area = 0;
    std::set<std::tuple<std::int64_t, std::int64_t, int>> seen;
    bool distinct = true, balanced = true, detailed = true;
    for (TerrainNodeId id : leaves) {
        const TerrainNode& n = t.node(id);
        area += sizeOf(n) * sizeOf(n);
        distinct = distinct && seen.insert({n.box.min.x, n.box.min.y, n.box.log2Size}).second;
        balanced = balanced && !unbalanced(t, n);
        detailed = detailed && !s.wantsSplit2D(n.box.min.x, n.box.min.y, n.box.log2Size);
    }
    CHECK(distinct && balanced && detailed);
    CHECK(area == static_cast<double>(t.roots().size()) * static_cast<double>(kRoot) * static_cast<double>(kRoot));
}

void testQuadtree() {
    SurveyorRules flat;
    flat.threeD = false;
    {
        Terrain t("far field test");
        WorldPos vp = landViewpoint(t);
        Surveyor s(t, flat);
        s.setViewpoint(vp);
        BuildStats b;
        const PlanStats st = planAndBuild(t, s, &b);
        CHECK(t.roots().size() == 9 && t.cubeRoots().empty() && st.cubeNodes == 0);
        checkQuadtree(t, s);
        CHECK(t.peakTransientBytes() > 0 && t.transientBytes() == 0);  // data kept while building only
        std::printf("  quadtree: %d nodes, %d requests, %.0f ms\n", st.columnNodes, b.requests, b.milliseconds);
        // Marking out again changes nothing; nothing to build.
        const PlanStats again = s.plan();
        CHECK(again.childrenAdded == 0 && again.merges == 0 && again.columnNodes == st.columnNodes);
        CHECK(t.build().requests == 0);
        // Moving by a root keeps the six shared roots and refits the rest.
        vp.x += static_cast<double>(kRoot);
        s.setViewpoint(vp);
        const PlanStats moved = planAndBuild(t, s);
        CHECK(t.roots().size() == 9 && moved.rootsAdded == 3 && moved.rootsRemoved == 3);
        checkQuadtree(t, s);
    }
    // At a root corner: the roots meeting there.
    {
        Terrain t("far field test");
        Surveyor s(t, flat);
        s.setViewpoint({0.5, 0.5, 0.0});
        (void)planAndBuild(t, s);
        checkQuadtree(t, s);
        CHECK(t.roots().size() == 8);  // the diagonal root beyond the far corner is just past 2¹⁷
    }
    // With 3D: capped at the 3D region's detail (2-unit blocks), so no
    // column node is under 128 units.
    {
        Terrain t("far field test");
        const WorldPos vp = landViewpoint(t);
        Surveyor s(t, SurveyorRules{});
        s.setViewpoint(vp);
        s.plan();
        CHECK(s.capSpacing() == 2.0 && !t.cubeRoots().empty());
        (void)t.build(std::numeric_limits<double>::infinity(), 0.0);  // the 2D only
        checkQuadtree(t, s);
        CHECK(t.node(columnLeafAt(t, vp.x, vp.y)).box.log2Size == 7);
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


// The 2D mesher's pieces: the same faces as uncut, each inside its piece.
void testColumnPieces() {
    using cartographer::Grid;
    namespace terra = cartographer::terra;
    constexpr int n = 69, a = cartographer::kApronSamples;
    constexpr std::int64_t s = 2;
    const NodeBox box{NodeKind::Column, {256, 512, 0}, 7};
    std::vector<float> top, water;
    std::vector<cartographer::WorldgenMaterial> mat, beneath;
    for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i) {
            const std::int64_t hc = 10 + ((i * 7 + j * 3) % 5);  // uneven, so sides everywhere
            top.push_back(static_cast<float>(hc * s));
            water.push_back(static_cast<float>(hc * s));
            mat.push_back(terra::kGrass);
            beneath.push_back(terra::kDirt);
        }
    const std::array<std::int64_t, 3> origin{box.min.x - a * s, box.min.y - a * s, 0};
    const cartographer::ColumnTop ct{Grid(origin, s, {n, n, 1}, top), Grid(origin, s, {n, n, 1}, water), mat, beneath};
    const WorldgenTranslation tr(terra::palette(), testStates());
    auto unitFaces = [&](const std::vector<WorldMesh>& meshes, bool& inside) {
        std::set<std::tuple<double, double, double, int>> out;
        for (const WorldMesh& m : meshes)
            for (std::uint64_t raw : m.quads) {
                const quad::Quad q = quad::unpack(raw);
                for (int u = 0; u < q.w; ++u)
                    for (int v = 0; v < q.h; ++v) {
                        glm::ivec3 c = q.cell;
                        c[quad::kBitAxis[q.face]] += u;
                        c[quad::kRowAxis[q.face]] += v;
                        inside = inside && c.x >= 0 && c.x < 32 && c.y >= 0 && c.y < 32;
                        out.insert({m.origin.x + c.x * s, m.origin.y + c.y * s, m.origin.z + c.z * s, static_cast<int>(q.face)});
                    }
            }
        return out;
    };
    bool ignored = true, inside = true;
    const auto whole = unitFaces(meshColumnNode(box, ct, tr, testStates(), {.skirts = false}), ignored);
    const std::vector<WorldMesh> pieces = meshColumnNode(box, ct, tr, testStates(), {.skirts = false, .cutCells = 32});
    const auto cut = unitFaces(pieces, inside);
    std::set<std::pair<double, double>> origins;
    for (const WorldMesh& m : pieces) origins.insert({m.origin.x, m.origin.y});
    CHECK(whole == cut && inside && origins.size() == 4);
    for (const auto& [x, y] : origins) CHECK(static_cast<std::int64_t>(x) % kChunk == 0 && static_cast<std::int64_t>(y) % kChunk == 0);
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
    (void)planAndBuild(probe, ps);
    const TerrainNode& g = probe.node(columnLeafAt(probe, land.x, land.y));
    return {land.x, land.y, (g.surface.low + g.surface.high) / 2.0 + 2.0};
}

// The octree (owner, 2026-12-04): around a viewpoint on the ground, the
// chunks made are the top chunks and those filled in below them; every
// chunk made with a cell column open at its bottom (air or water all the
// way, by its own Brick, read here) has the chunk below made, unless that
// is outside the octree or under a certain node; building again makes
// nothing; far above the ground nothing 3D is made; and moving a root away
// removes the octree.
void testOctree() {
    SurveyorRules rules;
    rules.realBlocks = 96.0;  // a small sphere: the test's cost
    Terrain t("3d test");
    std::set<std::tuple<std::int64_t, std::int64_t, std::int64_t>> open;
    t.setVisitor([&](TerrainNodeId, const cartographer::NodeData& d) {
        const auto* b = d.brick();
        if (d.box().kind != NodeKind::Cube || d.box().log2Size != cartographer::kChunkLog2 || !b) return;
        for (int j = 0; j < 64; ++j)
            for (int i = 0; i < 64; ++i) {
                bool solid = false;
                for (int k = 0; k < 64 && !solid; ++k) {
                    const auto m = b->at(static_cast<std::uint32_t>(brickCellIndex(i, j, k)));
                    solid = m != cartographer::kWorldgenAir && m != cartographer::terra::kWater;
                }
                if (!solid) {
                    open.insert({d.box().min.x, d.box().min.y, d.box().min.z});
                    return;
                }
            }
    });
    const WorldPos vp = groundViewpoint("3d test");
    Surveyor s(t, rules);
    s.setViewpoint(vp);
    BuildStats b;
    const PlanStats st = planAndBuild(t, s, &b);
    CHECK(b.idle && !t.cubeRoots().empty() && st.cubeNodes > 0);
    int made = 0;
    checkOctree(t, &made);
    CHECK(made > 0 && b.chunksMade > 0);
    // Below every open chunk: made, or outside the octree, or under a
    // certain node.
    std::map<std::tuple<std::int64_t, std::int64_t, std::int64_t>, std::pair<TerrainNodeId, bool>> leaves;
    for (const auto& [id, under] : chunkLeaves(t)) leaves[{t.node(id).box.min.x, t.node(id).box.min.y, t.node(id).box.min.z}] = {id, under};
    bool filled = true;
    int openCount = 0;
    for (const auto& [x, y, z] : open) {
        const auto self = leaves.find({x, y, z});
        if (self == leaves.end() || !t.node(self->second.first).made) continue;  // (not a live chunk now)
        ++openCount;
        const auto below = leaves.find({x, y, z - kChunk});
        if (below == leaves.end() || below->second.second) continue;
        filled = filled && t.node(below->second.first).made;
    }
    CHECK(filled);
    // Building again makes nothing; marking out again changes nothing.
    const PlanStats again = s.plan();
    CHECK(again.childrenAdded == 0 && again.merges == 0 && t.build().requests == 0);
    std::printf("  octree: %d cube nodes, %d chunks made (%d open at the bottom, %d filled in), %d requests, %.0f ms\n", st.cubeNodes,
                made, openCount, b.fillIns, b.cubeRequests, b.milliseconds);
    // 2,000 units up: the octree is there, but nothing in it is made (no
    // chunk's top reaches it).
    {
        Terrain high("3d test");
        Surveyor hs(high, rules);
        hs.setViewpoint({vp.x, vp.y, vp.z + 2000.0});
        BuildStats hb;
        (void)planAndBuild(high, hs, &hb);
        CHECK(!high.cubeRoots().empty() && hb.cubeRequests == 0 && hb.idle);
    }
    // Far away (a root over), the octree moves with the viewpoint.
    s.setViewpoint({vp.x + static_cast<double>(kRoot), vp.y, vp.z});
    const PlanStats away = s.plan();
    CHECK(away.cubeRootsRemoved > 0);
    for (TerrainNodeId r : t.cubeRoots()) CHECK(s.distanceTo(t.node(r).box) < rules.realBlocks);
}

// The view as the viewpoint moves (v0.2.12): walked in steps, built within
// a small budget a frame, with uploads installed late. Every frame: no
// drawn column node has a drawn ancestor, each root is covered once by
// drawn column nodes, and no 2D piece is drawn where a chunk of its column
// is. Settled, the trees' shape is the one marked out fresh at the end, the
// octree holds what it should (checkOctree), and only live nodes' items are
// drawn, at their latest version.
void testView() {
    const std::string seed = "replan test";
    SurveyorRules rules = TerrainView::defaultRules();
    rules.realBlocks = 96.0;  // a small sphere: the test's cost
    TerrainView view(seed, registry(), 1, rules);
    std::map<std::uint32_t, std::uint64_t> installed;  // the renderer's side
    std::map<std::uint32_t, bool> drawn;
    std::vector<TerrainNodeId> drawnNodes;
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
        for (const auto& [item, d] : view.drawFlags(
                 [&](std::uint32_t item) {
                     const auto it = installed.find(item);
                     return it == installed.end() ? std::uint64_t{0} : it->second;
                 },
                 &drawnNodes))
            drawn[item] = d;
    };
    bool overlaps = false, gaps = false, underChunks = false;
    int hiddenPieces = 0;
    auto check = [&] {
        const Terrain& t = view.terrain();
        const std::set<TerrainNodeId> on(drawnNodes.begin(), drawnNodes.end());
        std::set<std::pair<std::int64_t, std::int64_t>> covered;
        for (TerrainNodeId id : on)
            if (t.node(id).box.kind == NodeKind::Cube) covered.insert({t.node(id).box.min.x, t.node(id).box.min.y});
        for (TerrainNodeId r : t.roots()) {
            double area = 0;
            std::vector<std::pair<TerrainNodeId, bool>> stack{{r, false}};
            while (!stack.empty()) {
                const auto [id, under] = stack.back();
                stack.pop_back();
                const bool d = on.count(id) > 0;
                if (d && under) overlaps = true;
                if (d) area += sizeOf(t.node(id)) * sizeOf(t.node(id));
                if (d)
                    for (std::uint32_t item : view.itemsOf(id)) {
                        const auto col = view.pieceColumn(item);
                        const bool isOn = drawn.count(item) && drawn.at(item);
                        if (col && covered.count(*col)) {
                            underChunks = underChunks || isOn;
                            hiddenPieces += isOn ? 0 : 1;
                        }
                    }
                const TerrainNode& n = t.node(id);
                if (!n.isLeaf())
                    for (TerrainNodeId c : t.siblings(n.children).nodes) stack.push_back({c, under || d});
            }
            if (t.node(r).made && area != static_cast<double>(kRoot) * static_cast<double>(kRoot)) gaps = true;
        }
    };
    // The first frame: the 2D in full, installed.
    WorldPos vp = groundViewpoint(seed);
    for (TerrainView::Upload& u : view.update(vp, std::numeric_limits<double>::infinity(), 0.0)) queue.push_back(std::move(u));
    installSome(queue.size());
    applyFlags();
    check();
    CHECK(!overlaps && !gaps);
    // The walk: 40 steps of 50 units (past kReplanDistance each), 1 ms of
    // building a frame, 20 uploads installed a frame.
    int frames = 0, requests = 0, merges = 0;
    std::size_t retired = 0;
    for (int step = 0; step < 40; ++step) {
        vp.x += 50.0;
        for (int f = 0; f < 4; ++f, ++frames) {
            for (TerrainView::Upload& u : view.update(vp, 1.0)) queue.push_back(std::move(u));
            requests += view.stats().build.requests;
            merges += view.stats().plan.merges;
            retired += view.stats().retired;
            installSome(20);
            applyFlags();
            check();
        }
    }
    // Settle and install.
    while (!view.settled()) {
        for (TerrainView::Upload& u : view.update(vp, 1.0)) queue.push_back(std::move(u));
        requests += view.stats().build.requests;
        ++frames;
    }
    installSome(queue.size());
    applyFlags();
    check();
    CHECK(!overlaps);
    CHECK(!gaps);
    CHECK(!underChunks);
    CHECK(hiddenPieces > 0);
    CHECK(requests > 0 && merges > 0 && retired > 0);
    // The same shape as marked out fresh there; the octree as it should be.
    Terrain fresh(seed);
    Surveyor fs(fresh, rules);
    fs.setViewpoint(vp);
    (void)fs.plan();
    CHECK(shapeOf(view.terrain()) == shapeOf(fresh));
    int chunks = 0;
    checkOctree(view.terrain(), &chunks);
    // Every drawn item belongs to a live node, installed at its latest version.
    std::set<std::uint32_t> live;
    {
        const Terrain& t = view.terrain();
        std::vector<TerrainNodeId> stack(t.roots().begin(), t.roots().end());
        stack.insert(stack.end(), t.cubeRoots().begin(), t.cubeRoots().end());
        while (!stack.empty()) {
            const TerrainNodeId id = stack.back();
            stack.pop_back();
            for (std::uint32_t i : view.itemsOf(id)) live.insert(i);
            const TerrainNode& n = t.node(id);
            if (!n.isLeaf())
                for (TerrainNodeId c : t.siblings(n.children).nodes) stack.push_back(c);
        }
    }
    bool onlyLive = true;
    for (const auto& [item, d] : drawn)
        if (d) onlyLive = onlyLive && live.count(item) && installed[item] == view.latestVersion(item);
    CHECK(onlyLive && chunks > 0);
    std::printf("  view: %d frames, %d requests, %d merges, %zu items retired; %d chunks made, %d 2D pieces hidden under them\n",
                frames, requests, merges, retired, chunks, hiddenPieces);
}

void runTerrainTreeTests() {
    testTree();
    testQuadtree();
    testColumnMesh();
    testColumnPieces();
    testOctree();
    testView();
}

// beacon_tests --time-far-field (Release): the quadtree alone (no 3D, no
// cap) out to the view radius for a few viewpoints (versions.md v0.2.12;
// owner, 2026-11-29: measure the 2D layer alone first).
void timeFarField() {
    SurveyorRules rules;
    rules.threeD = false;
    struct Spot {
        const char* name;
        WorldPos at;
    };
    Terrain probe("lantern");
    const WorldPos land = landViewpoint(probe);
    // A coast: a root sample on land next to one at sea.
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
    const Spot spots[] = {{"land, inside a root", land}, {"a coast", coast}, {"a root corner", {0.5, 0.5, 2.0}}};
    for (const Spot& sp : spots) {
        Terrain t("lantern");
        Surveyor s(t, rules);
        s.setViewpoint(sp.at);
        BuildStats b;
        const PlanStats st = planAndBuild(t, s, &b);
        std::printf("%s, at (%.0f, %.0f, %.0f):\n", sp.name, sp.at.x, sp.at.y, sp.at.z);
        std::printf("  %zu roots, %d nodes; marking out %.2f ms; building %.0f ms in %d requests; tree memory %.1f KiB (%zu B a node); data kept while building at most %.1f KiB\n",
                    t.roots().size(), st.columnNodes, st.milliseconds, b.milliseconds, b.requests,
                    static_cast<double>(st.treeBytes) / 1024.0, sizeof(TerrainNode), static_cast<double>(t.peakTransientBytes()) / 1024.0);
        std::printf("  node size  requests  ms/request  leaves\n");
        for (auto it = b.bySize.rbegin(); it != b.bySize.rend(); ++it)
            std::printf("  %9lld  %8d  %10.2f  %6d\n", static_cast<long long>(std::int64_t{1} << it->first), it->second.requests,
                        it->second.requests ? it->second.milliseconds / it->second.requests : 0.0,
                        st.columnLeaves.count(it->first - 1) ? st.columnLeaves.at(it->first - 1) : 0);
    }
}

// beacon_tests --time-replan (Release): the in-game view as the camera moves
// in a straight line at a few speeds, 60 frames a second, 4 ms of building a
// frame (app.cpp's budget), meshing included. Per frame that did anything:
// the time in update() (marking out, building, meshing).
void timeReplan() {
    struct Speed {
        const char* name;
        double unitsPerSecond;
    };
    const Speed speeds[] = {{"walking (free fly, 4 u/s)", 4.0}, {"fast (free fly x4, 16 u/s)", 16.0},
                            {"flying (64 u/s)", 64.0}, {"fast flying (256 u/s)", 256.0}};
    const WorldPos start = groundViewpoint("lantern");
    for (const Speed& sp : speeds) {
        TerrainView view("lantern", registry(), 1);
        WorldPos vp = start;
        (void)view.update(vp);
        const double seconds = 1600.0 / sp.unitsPerSecond < 60.0 ? 1600.0 / sp.unitsPerSecond : 60.0;
        const int frames = static_cast<int>(seconds * 60.0);
        int busy = 0, plans = 0, requests = 0, merges = 0, unsettled = 0;
        std::size_t meshes = 0, retired = 0;
        double total = 0, worst = 0, worstPlan = 0;
        std::vector<double> times;
        for (int f = 0; f < frames; ++f) {
            vp.x += sp.unitsPerSecond / 60.0;
            const auto t0 = std::chrono::steady_clock::now();
            (void)view.update(vp, 4.0);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            const TerrainView::Stats& st = view.stats();
            unsettled += view.settled() ? 0 : 1;
            if (!st.planned && st.build.requests == 0) continue;
            if (std::getenv("BEACON_REPLAN_TRACE"))
                std::printf("    frame %d: %s%d requests, %d merges, %zu meshes, %.2f ms (marking out %.2f, building %.2f, meshing %.2f)\n", f,
                            st.planned ? "marked out; " : "", st.build.requests, st.plan.merges, st.items, ms, st.plan.milliseconds,
                            st.build.milliseconds, st.meshMs + st.chunkMeshMs);
            ++busy;
            plans += st.planned ? 1 : 0;
            requests += st.build.requests;
            merges += st.plan.merges;
            meshes += st.items;
            retired += st.retired;
            total += ms;
            worst = std::max(worst, ms);
            if (st.planned) worstPlan = std::max(worstPlan, st.plan.milliseconds);
            times.push_back(ms);
        }
        std::sort(times.begin(), times.end());
        const double median = times.empty() ? 0.0 : times[times.size() / 2];
        std::printf("%s, %.0f units in %.0f s (%d frames):\n", sp.name, sp.unitsPerSecond * seconds, seconds, frames);
        std::printf("  %d frames busy (%d marked out; %d frames with work left), %d requests, %d merges, %zu meshes made, %zu retired\n",
                    busy, plans, unsettled, requests, merges, meshes, retired);
        std::printf("  update(): median %.2f ms, worst %.2f ms, mean over all frames %.3f ms; marking out at worst %.2f ms\n", median,
                    worst, total / frames, worstPlan);
    }
}

// How each made chunk's four sides meet the chunk column beside it: its
// highest made chunk at the same height, higher, lower, or no chunk there.
// A measurement for the seams.
void seamReport(const Terrain& t) {
    std::map<std::pair<std::int64_t, std::int64_t>, std::set<std::int64_t>> chunkZ;
    for (const auto& [id, under] : chunkLeaves(t))
        if (t.node(id).made) chunkZ[{t.node(id).box.min.x, t.node(id).box.min.y}].insert(t.node(id).box.min.z);
    int same = 0, higher = 0, lower = 0, none = 0;
    for (const auto& [xy, zs] : chunkZ)
        for (const std::int64_t z : zs)
            for (const auto& [dx, dy] : {std::pair{kChunk, std::int64_t{0}}, {-kChunk, 0}, {0, kChunk}, {0, -kChunk}}) {
                const auto it = chunkZ.find({xy.first + dx, xy.second + dy});
                if (it == chunkZ.end()) ++none;
                else if (it->second.count(z)) ++same;
                else (*it->second.rbegin() > z ? higher : lower)++;
            }
    std::printf("  chunk sides: %d beside a chunk at the same height, %d beside a higher column, %d beside a lower one, %d beside none\n",
                same, higher, lower, none);
}

// beacon_tests --time-3d (Release): the view's trees at far-field.json's
// spot, marked out and built in full, nothing meshed: requests by size,
// chunks made and filled in, and the data kept while building at most.
void time3D() {
    struct Spot {
        const char* name;
        WorldPos at;
    };
    const Spot spots[] = {{"far-field.json's camera", {77824.0, 38912.0, 640.0}},
                          {"ground-3d.json's camera", {77824.0, 38912.0, 600.0}},
                          {"there, 1,500 up", {77824.0, 38912.0, 1500.0}}};
    for (const Spot& sp : spots) {
        Terrain t("lantern");
        Surveyor s(t, TerrainView::defaultRules());
        s.setViewpoint(sp.at);
        const PlanStats st = s.plan();
        const BuildStats b2 = t.build(std::numeric_limits<double>::infinity(), 0.0);
        const BuildStats b3 = t.build();
        int made = 0;
        checkOctree(t, &made);
        std::printf("%s (%.0f, %.0f, %.0f):\n", sp.name, sp.at.x, sp.at.y, sp.at.z);
        std::printf("  marked out in %.2f ms: %d column nodes, %d cube nodes in %zu cube roots\n", st.milliseconds, st.columnNodes,
                    st.cubeNodes, t.cubeRoots().size());
        std::printf("  2D: %.0f ms in %d requests; 3D: %.0f ms in %d requests, %d chunks made (%d asked for from above)\n",
                    b2.milliseconds, b2.requests, b3.milliseconds, b3.requests, made, b3.fillIns);
        std::printf("  data kept while building at most %.1f MiB; tree %.1f KiB\n",
                    static_cast<double>(t.peakTransientBytes()) / (1024.0 * 1024.0), static_cast<double>(t.bytes()) / 1024.0);
        std::printf("  node size  requests  ms/request\n");
        for (auto it = b3.bySize.rbegin(); it != b3.bySize.rend(); ++it)
            std::printf("  %9lld  %8d  %10.2f\n", static_cast<long long>(std::int64_t{1} << it->first), it->second.requests,
                        it->second.requests ? it->second.milliseconds / it->second.requests : 0.0);
        seamReport(t);
    }
}

// beacon_tests --diag-3d (Release): the view's trees at far-field.json's and
// ground-3d.json's cameras, built in full, the chunks read back: per made
// chunk, its cell columns with nothing but air or water (the surface below
// it), and its mean top against the 2D's over the same chunk column.
void diag3D() {
    for (const WorldPos vp : {WorldPos{77824.0, 38912.0, 640.0}, WorldPos{77824.0, 38912.0, 600.0}}) {
        Terrain t("lantern");
        struct Chunk3 {
            NodeBox box;
            int below = 0;
            double meanTop = 0;
            int withSurface = 0;
        };
        std::map<TerrainNodeId, Chunk3> chunks;
        t.setVisitor([&](TerrainNodeId id, const cartographer::NodeData& d) {
            const auto* b = d.brick();
            if (!b || d.box().log2Size != cartographer::kChunkLog2) return;
            Chunk3 c{d.box()};
            double sum = 0;
            for (int j = 0; j < 64; ++j)
                for (int i = 0; i < 64; ++i) {
                    int top = -1;
                    for (int k = 63; k >= 0 && top < 0; --k) {
                        const auto m = b->at(static_cast<std::uint32_t>(brickCellIndex(i, j, k)));
                        if (m != cartographer::kWorldgenAir && m != cartographer::terra::kWater) top = k;
                    }
                    if (top < 0) ++c.below;
                    else {
                        sum += static_cast<double>(d.box().min.z + top + 1);
                        ++c.withSurface;
                    }
                }
            c.meanTop = c.withSurface ? sum / c.withSurface : 0;
            chunks[id] = c;
        });
        Surveyor s(t, TerrainView::defaultRules());
        s.setViewpoint(vp);
        BuildStats b;
        (void)planAndBuild(t, s, &b);
        std::printf("camera (%.0f, %.0f, %.0f): %zu chunks made, %d asked for from above\n", vp.x, vp.y, vp.z, chunks.size(), b.fillIns);
        // Per chunk column: cell columns with no surface in any made chunk of it.
        std::map<std::pair<std::int64_t, std::int64_t>, std::vector<const Chunk3*>> byColumn;
        for (const auto& [id, c] : chunks)
            if (t.node(id).live && t.node(id).made && t.node(id).box == c.box) byColumn[{c.box.min.x, c.box.min.y}].push_back(&c);
        int columns = 0, chunksLive = 0;
        for (const auto& [xy, cs] : byColumn) {
            ++columns;
            chunksLive += static_cast<int>(cs.size());
        }
        std::printf("  %d chunk columns with chunks, %d chunks (%.2f a column)\n", columns, chunksLive,
                    columns ? static_cast<double>(chunksLive) / columns : 0.0);
        std::printf("  chunk (x, y, z)          dist  cells open  3D mean top  2D top (node size)\n");
        for (const auto& [xy, cs] : byColumn)
            for (const Chunk3* c : cs) {
                const TerrainNodeId leaf = columnLeafAt(t, static_cast<double>(c->box.min.x) + 32.0, static_cast<double>(c->box.min.y) + 32.0);
                const TerrainNode& cn = t.node(leaf);
                const double dist = std::hypot(static_cast<double>(c->box.min.x + 32) - vp.x, static_cast<double>(c->box.min.y + 32) - vp.y);
                std::printf("  (%6lld, %6lld, %4lld)  %5.0f  %10d  %11.1f  %6.0f..%-6.0f (%d)\n", static_cast<long long>(c->box.min.x),
                            static_cast<long long>(c->box.min.y), static_cast<long long>(c->box.min.z), dist, c->below, c->meanTop,
                            cn.surface.low, cn.surface.high, 1 << cn.box.log2Size);
            }
    }
}
