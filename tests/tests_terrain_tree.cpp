// Tests: the terrain tree (terrain_tree.h; versions.md v0.2.12 step a):
// roots around a viewpoint, refinement by the 3D rules, certain nodes, what
// is kept, coarsening and determinism. Its own ctest entry (terrain_tree):
// refining to chunks is slow in Debug. Registered through beacon_tests.cpp.

#include <map>
#include <set>
#include <tuple>

#include "terrain_tree.h"
#include "test_support.h"

namespace {

using cartographer::Certainty;
using cartographer::NodeBox;
using cartographer::NodeKind;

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

bool contains(const NodeBox& b, const WorldPos& p) {
    const double s = static_cast<double>(std::int64_t{1} << b.log2Size);
    const bool xy = p.x >= static_cast<double>(b.min.x) && p.x < static_cast<double>(b.min.x) + s &&
                    p.y >= static_cast<double>(b.min.y) && p.y < static_cast<double>(b.min.y) + s;
    if (b.kind == NodeKind::Column) return xy;
    return xy && p.z >= static_cast<double>(b.min.z) && p.z < static_cast<double>(b.min.z) + s;
}

// The child of `id` containing p, or none (a column's cube stack may not
// reach p).
TerrainNodeId childAt(const Terrain& t, TerrainNodeId id, const WorldPos& p) {
    for (TerrainNodeId c : t.siblings(t.node(id).children).nodes)
        if (contains(t.node(c).box, p)) return c;
    return kNoTerrainNode;
}

// Refines from the root containing p down through the nodes containing it,
// as far as the tree goes; returns the chain, root first.
std::vector<TerrainNodeId> refineTo(Terrain& t, const WorldPos& p, int downToLog2) {
    std::vector<TerrainNodeId> chain;
    for (TerrainNodeId r : t.roots())
        if (contains(t.node(r).box, p)) chain.push_back(r);
    CHECK(chain.size() == 1);
    while (!chain.empty()) {
        const TerrainNodeId n = chain.back();
        if (!t.node(n).refinable() || t.node(n).box.log2Size <= downToLog2) break;
        if (t.node(n).isLeaf()) t.refine(n);
        const TerrainNodeId c = childAt(t, n, p);
        if (c == kNoTerrainNode) break;
        chain.push_back(c);
    }
    return chain;
}

// A land column of the root at the origin, and its surface height.
WorldPos landViewpoint(Terrain& t) {
    const TerrainNodeId r = t.roots().front();
    const auto& top = t.rootData(r).top()->top;
    for (int j = 40; j < 120; ++j)
        for (int i = 40; i < 120; ++i)
            if (top.at(i, j) > 100.0f) {
                const auto p = top.position(i, j);
                return {static_cast<double>(p[0]) + 0.5, static_cast<double>(p[1]) + 0.5, 0.0};
            }
    CHECK(false);
    return {};
}

void testRoots() {
    Terrain t("tree test");
    // Inside a root: it and its eight neighbours, in order.
    const auto nine = t.loadRoots({65536.0, 65536.0, 100.0});
    CHECK(nine.size() == 9);
    for (std::size_t i = 0; i < nine.size(); ++i) {
        const NodeBox& b = t.node(nine[i]).box;
        CHECK(b.kind == NodeKind::Column && b.log2Size == cartographer::kRootLog2 && t.node(nine[i]).isRoot());
        CHECK(b.min.x == (static_cast<std::int64_t>(i % 3) - 1) * 131072 && b.min.y == (static_cast<std::int64_t>(i / 3) - 1) * 131072);
        CHECK(t.rootData(nine[i]).box() == b);
    }
    // At a corner: the four roots meeting there.
    Terrain corner("tree test");
    CHECK(corner.loadRoots({0.0, 0.0, 0.0}).size() == 4);
    // Moving by a root: the shared six stay (same ids, same boxes), three go,
    // three come (freed ids may be reused for them).
    std::map<TerrainNodeId, NodeBox> before;
    for (TerrainNodeId r : nine) before[r] = t.node(r).box;
    const auto moved = t.loadRoots({65536.0 + 131072.0, 65536.0, 100.0});
    CHECK(moved.size() == 9 && t.liveNodes() == 9);
    int shared = 0;
    for (TerrainNodeId r : moved) shared += before.count(r) && before[r] == t.node(r).box ? 1 : 0;
    CHECK(shared == 6);
    CHECK(TerrainTestAccess::nodesHoldingData(t).size() == 9);
}

// The surface height at a column: a tree whose viewpoint is far away stays
// in column nodes down to a chunk-sized column.
double surfaceHeight(const WorldPos& p) {
    Terrain far("tree test");
    far.loadRoots(p);
    far.setViewpoint({p.x, p.y, 1e7});
    const auto c = refineTo(far, p, cartographer::kChunkLog2);
    const auto& s = far.node(c.back()).surface;
    return (s.low + s.high) / 2.0;
}

void testRefinement() {
    WorldPos vp;
    {
        Terrain t("tree test");
        t.loadRoots({1000.0, 1000.0, 0.0});
        vp = landViewpoint(t);
    }
    vp.z = surfaceHeight(vp) + 2.0;
    Terrain g("tree test");
    g.loadRoots(vp);
    std::map<TerrainNodeId, std::size_t> visited;  // node -> its data's field count
    g.setVisitor([&](TerrainNodeId id, const cartographer::NodeData& d) { visited[id] = d.fields().size(); });
    const auto path = refineTo(g, vp, cartographer::kChunkLog2);
    CHECK(!path.empty());
    if (path.empty()) return;
    const TerrainNode& leaf = g.node(path.back());
    // Down to a chunk: column nodes above the cube ceiling, cube nodes below.
    CHECK(leaf.box.log2Size == cartographer::kChunkLog2 && leaf.box.kind == NodeKind::Cube);
    for (TerrainNodeId n : path) {
        const TerrainNode& node = g.node(n);
        CHECK((node.box.kind == NodeKind::Cube) == (node.box.log2Size <= cartographer::kCubeCeilingLog2));
        // Ancestors present, linked.
        if (!node.isRoot()) {
            const TerrainNode& parent = g.node(node.parent);
            CHECK(parent.live && !parent.isLeaf());
            const auto& sibs = g.siblings(parent.children).nodes;
            CHECK(std::find(sibs.begin(), sibs.end(), n) != sibs.end());
            CHECK(node.box.log2Size == parent.box.log2Size - 1);
        }
    }
    // Every child was visited with its data once; certain ones had none and
    // can't be refined.
    int certain = 0, cubes = 0, columnSets = 0, cubeSets = 0;
    for (TerrainNodeId n : path) {
        if (g.node(n).isLeaf()) continue;
        const SiblingSet& s = g.siblings(g.node(n).children);
        const NodeKind kind = g.node(s.nodes.front()).box.kind;
        (kind == NodeKind::Cube ? cubeSets : columnSets)++;
        if (g.node(n).box.kind == NodeKind::Column) CHECK(s.nodes.size() == 4 || kind == NodeKind::Cube);
        if (g.node(n).box.kind == NodeKind::Cube) CHECK(s.nodes.size() == 8);
        for (TerrainNodeId c : s.nodes) {
            CHECK(visited.count(c) == 1);
            const TerrainNode& cn = g.node(c);
            cubes += cn.box.kind == NodeKind::Cube ? 1 : 0;
            if (cn.certainty != Certainty::Mixed) {
                ++certain;
                CHECK(visited[c] == 0 && !cn.refinable() && cn.isLeaf());
                CHECK(fires([&] { (void)g.refine(c); }));
            }
        }
    }
    // Column children for 2¹⁷ to 2¹⁴; cube children from 2¹⁴'s (2¹³) down.
    CHECK(columnSets == 3 && cubeSets == 8 && certain > 0);
    CHECK(fires([&] { (void)g.refine(path[1]); }));  // already refined
    // Only the roots hold data between requests.
    CHECK(TerrainTestAccess::nodesHoldingData(g).size() == g.roots().size());
    std::printf("  tree: %zu nodes, %zu sibling sets, %d cubes, %d certain\n", g.liveNodes(), g.liveSets(), cubes, certain);

    // Determinism: the same seed and refinements give the same tree.
    Terrain again("tree test");
    again.loadRoots(vp);
    const auto path2 = refineTo(again, vp, cartographer::kChunkLog2);
    CHECK(path2.size() == path.size());
    for (std::size_t i = 0; i < path.size() && i < path2.size(); ++i) {
        CHECK(again.node(path2[i]).box == g.node(path[i]).box);
        CHECK(again.node(path2[i]).certainty == g.node(path[i]).certainty);
    }

    // Far from the viewpoint (rule 1 doesn't hold): columns all the way down.
    WorldPos far = vp;
    far.x += 40000.0;
    const auto farPath = refineTo(g, far, cartographer::kChunkLog2);
    for (TerrainNodeId n : farPath) CHECK(g.node(n).box.kind == NodeKind::Column);
    CHECK(g.node(farPath.back()).box.log2Size == cartographer::kChunkLog2);
    // Coarsening frees everything below the roots, and ids are reused.
    const std::size_t nodesBefore = g.liveNodes();
    CHECK(nodesBefore > g.roots().size());
    for (TerrainNodeId r : g.roots()) g.coarsen(r);
    CHECK(g.liveNodes() == g.roots().size() && g.liveSets() == 0);
    const SiblingSetId reused = g.refine(g.roots().front());
    CHECK(reused < 64);  // from the free list, not a new slot far out
}

// Rule 3: the edited leaf's ancestors are 3D down to it, however far.
void testEditedLeaf() {
    Terrain t("tree test");
    t.loadRoots({1000.0, 1000.0, 0.0});
    const WorldPos vp = landViewpoint(t);
    t.setViewpoint({vp.x + 60000.0, vp.y, 0.0});  // far away
    const NodeBox chunk{NodeKind::Cube, {static_cast<std::int64_t>(vp.x) & ~std::int64_t{63}, static_cast<std::int64_t>(vp.y) & ~std::int64_t{63}, 0}, 6};
    t.setEditedLeaf(chunk);
    const WorldPos at{static_cast<double>(chunk.min.x) + 1, static_cast<double>(chunk.min.y) + 1, 1.0};
    const auto path = refineTo(t, at, cartographer::kChunkLog2);
    CHECK(!path.empty() && t.node(path.back()).box == chunk);
    for (TerrainNodeId n : path) {
        CHECK(t.node(n).edited);
        CHECK((t.node(n).box.kind == NodeKind::Cube) == (t.node(n).box.log2Size <= cartographer::kCubeCeilingLog2));
    }
}

}  // namespace

void runTerrainTreeTests() {
    testRoots();
    testRefinement();
    testEditedLeaf();
}
