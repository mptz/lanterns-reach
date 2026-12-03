// The terrain as the game shows it (terrain_view.h).

#include "terrain_view.h"

#include <chrono>

#include "cartographer/terra_toy.h"
#include "log.h"
#include "profiling.h"

namespace {

SurveyorRules viewRules() {
    SurveyorRules r;
    r.threeD = false;  // 2D everywhere for now (owner: one layer at a time)
    r.stopWhere3D = false;
    return r;
}

}  // namespace

TerrainView::TerrainView(const std::string& seed, StateTable& states, std::uint32_t firstItem)
    : states_(states),
      translation_(cartographer::terra::palette(), states),
      terrain_(seed),
      surveyor_(terrain_, viewRules()),
      nextItem_(firstItem) {
    terrain_.setVisitor([this](TerrainNodeId id, const cartographer::NodeData& d) {
        const cartographer::ColumnTop* top = d.top();
        if (!top) return;  // cube nodes: the 3D layer's
        // Roots aren't meshed: their grids are the roots' own (128² at 1,024
        // units), and within the view radius every root splits (its spacing,
        // 2,048, is coarser than any distance under 2¹⁷ allows), so none is
        // ever drawn.
        if (d.box().log2Size == cartographer::kRootLog2) return;
        const auto t0 = std::chrono::steady_clock::now();
        std::vector<WorldMesh> slabs = meshColumnNode(d.box(), *top, translation_, states_);
        stats_.meshMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        for (WorldMesh& m : slabs) {
            const std::uint32_t item = nextItem_++;
            items_[id].push_back(item);
            made_.push_back({item, std::move(m), true});
        }
    });
}

std::vector<TerrainView::Item> TerrainView::plan(const WorldPos& viewpoint) {
    ZoneScopedN("terrain.view.plan");
    made_.clear();
    stats_ = {};
    surveyor_.setViewpoint(viewpoint);
    const PlanStats ps = surveyor_.plan();
    stats_.planMs = ps.milliseconds;
    stats_.treeBytes = ps.treeBytes;
    // Leaves are drawn; their ancestors' meshes stay resident, undrawn.
    std::map<std::uint32_t, bool> drawn;
    std::vector<TerrainNodeId> stack(terrain_.roots().begin(), terrain_.roots().end());
    while (!stack.empty()) {
        const TerrainNodeId id = stack.back();
        stack.pop_back();
        const TerrainNode& n = terrain_.node(id);
        ++stats_.nodes;
        if (n.isLeaf()) ++stats_.leaves;
        if (auto it = items_.find(id); it != items_.end())
            for (std::uint32_t item : it->second) drawn[item] = n.isLeaf();
        if (!n.isLeaf())
            for (TerrainNodeId c : terrain_.siblings(n.children).nodes) stack.push_back(c);
    }
    for (Item& it : made_) {
        it.drawn = drawn.count(it.item) ? drawn[it.item] : false;
        const std::size_t q = it.mesh.quads.size() + it.mesh.translucentQuads.size() + it.mesh.cutoutQuads.size();
        stats_.items++;
        stats_.quads += q;
        stats_.translucentQuads += it.mesh.translucentQuads.size();
        stats_.meshBytes += q * sizeof(std::uint64_t);
        if (it.drawn) {
            stats_.drawnItems++;
            stats_.drawnQuads += q;
            stats_.drawnMeshBytes += q * sizeof(std::uint64_t);
        }
    }
    LOG_INFO(World, "terrain: %zu nodes (%zu leaves), %zu meshes (%zu drawn), %zu quads (%zu drawn, %.1f MiB; %.1f MiB with ancestors); plan %.0f ms, meshing %.0f ms",
             stats_.nodes, stats_.leaves, stats_.items, stats_.drawnItems, stats_.quads, stats_.drawnQuads,
             static_cast<double>(stats_.drawnMeshBytes) / (1024.0 * 1024.0), static_cast<double>(stats_.meshBytes) / (1024.0 * 1024.0),
             stats_.planMs, stats_.meshMs);
    return std::move(made_);
}
