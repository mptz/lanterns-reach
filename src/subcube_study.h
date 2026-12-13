#pragma once
// The sub-cube study (proposals/octree-overhaul.md, plan step 1: measure
// the gamble first; branch `octree`): no change to the game unless
// `terrain.subcubeStudy` asks. Each 3D node's mesh is drawn as 8 items, one
// per octant (its quads split at the octant boundaries, so close to what
// meshing each 32³ sub-cube alone would give), with a coarse mesh per
// octant made from the node's Brick downsampled 2× (a 2×2×2 block solid if
// any cell is, as its topmost solid cell; else water if any; else air),
// held off the GPU. The renderer's visibility bits (conservative: the box
// test against the depth pyramid) say which octants are seen. Reported:
// today's items and quads against the proposal's estimate (seen octants
// fine, unseen octants of a seen node coarse, a node with no seen octant a
// placeholder with a probe), and the quads below the surface. On request,
// the estimate swapped in, so the GPU's cost can be measured with it.

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <vector>

#include "brick.h"
#include "cartographer/worldgen_material.h"
#include "terrain_tree.h"
#include "world_query.h"

namespace subcube {

// A mesh's quads by octant of its cells (index x + 2y + 4z by the half each
// cell lies in, `half` cells: 32 for a node's own cells, 16 for its coarse
// mesh's), quads crossing an octant boundary split there.
std::array<WorldMesh, 8> splitByOctant(const WorldMesh& m, int half = 32);

// A Brick's cells downsampled 2×: the coarse 32³ in the low corner of a
// 64³ cell array (index brickCellIndex), the rest air.
std::vector<cartographer::WorldgenMaterial> downsample(const Brick<cartographer::WorldgenMaterial>& b);

// How many of a mesh's quads lie below the surface: the quad's highest
// point a cell or more under the surface at its middle column. `surface`
// takes a column's cell indices (0–63) in the mesh's cells. With `depths`,
// those quads also counted by how far under (units): 1–8, 8–16, 16–32,
// 32–64, 64 or more.
inline constexpr int kDepthBands = 5;
int quadsBelow(const WorldMesh& m, const std::function<double(int i, int j)>& surface, std::array<int, kDepthBands>* depths = nullptr);

struct Octant {
    std::uint32_t item = 0;  // its fine mesh's item (0 quads: none)
    int fineQuads = 0, coarseQuads = 0, below = 0;
    std::array<int, kDepthBands> depths{};
    bool buried = false;  // its top under the lowest surface over its columns
    WorldMesh coarse;
    bool seen = false;
};

class Study {
public:
    void addNode(TerrainNodeId id, std::array<Octant, 8> octants);
    void forgetNode(TerrainNodeId id) { nodes_.erase(id); }
    // A visibility read-back: each octant's item seen if visible.
    void noteVisible(const std::function<bool(std::uint32_t item)>& visible);
    // The report over the nodes `drawn` says are drawn, as log lines.
    void report(const std::function<bool(TerrainNodeId)>& drawn) const;
    // The estimate swapped in, over the drawn nodes: the coarse mesh to
    // install for each unseen octant of a seen node, and the items to hide
    // (every octant of an unseen node, and unseen octants whose coarse mesh
    // is empty).
    struct Swap {
        std::vector<std::pair<std::uint32_t, WorldMesh>> install;
        std::vector<std::uint32_t> hide;
    };
    Swap swap(const std::function<bool(TerrainNodeId)>& drawn);
    bool swapped() const { return swapped_; }

private:
    std::map<TerrainNodeId, std::array<Octant, 8>> nodes_;
    bool swapped_ = false;
};

}  // namespace subcube
