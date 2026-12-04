// The terrain as the game shows it (terrain_view.h).

#include "terrain_view.h"

#include <chrono>
#include <cmath>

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
        NodeItems& ni = items_[id];
        for (WorldMesh& m : slabs) {
            const std::uint32_t item = takeItem();
            ni.items.push_back(item);
            const std::size_t q = m.quads.size() + m.translucentQuads.size() + m.cutoutQuads.size();
            ni.quads += q;
            stats_.quads += q;
            stats_.translucentQuads += m.translucentQuads.size();
            stats_.meshBytes += q * sizeof(std::uint64_t);
            ++stats_.items;
            made_.push_back({item, ++versions_[item], std::move(m)});
        }
    });
    terrain_.setEvictVisitor([this](TerrainNodeId id) {
        const auto it = items_.find(id);
        if (it == items_.end()) return;
        for (std::uint32_t item : it->second.items) {
            made_.push_back({item, ++versions_[item], WorldMesh{}});  // retired: an empty mesh
            freeItems_.push_back(item);
            ++stats_.retired;
        }
        items_.erase(it);
    });
}

std::uint32_t TerrainView::takeItem() {
    if (!freeItems_.empty()) {
        const std::uint32_t item = freeItems_.back();
        freeItems_.pop_back();
        return item;
    }
    return nextItem_++;
}

std::vector<TerrainView::Upload> TerrainView::update(const WorldPos& viewpoint, double budgetMs, bool force) {
    if (!force && complete_ && plannedAt_) {
        const glm::dvec3 d = viewpoint - *plannedAt_;
        if (std::sqrt(glm::dot(d, d)) < kReplanDistance) return {};
    }
    ZoneScopedN("terrain.view.update");
    made_.clear();
    stats_ = {};
    ++passes_;
    surveyor_.setViewpoint(viewpoint);
    stats_.plan = surveyor_.plan(budgetMs);
    complete_ = stats_.plan.complete;
    if (complete_) plannedAt_ = viewpoint;
    for (const auto& [id, ni] : items_) stats_.residentQuads += ni.quads;
    if (stats_.plan.splits + stats_.plan.merges > 0 || !complete_)
        LOG_DEBUG(World, "terrain: %d splits, %d merges, %zu meshes made, %zu retired, %.1f ms%s", stats_.plan.splits,
                  stats_.plan.merges, stats_.items, stats_.retired, stats_.plan.milliseconds, complete_ ? "" : " (unfinished)");
    return std::move(made_);
}

std::vector<std::pair<std::uint32_t, bool>> TerrainView::drawFlags(const Installed& installed) const {
    std::vector<std::pair<std::uint32_t, bool>> out;
    // A node is ready when all its meshes are installed at their latest
    // version (a node with no meshes, a root, is never drawn itself).
    auto ready = [&](TerrainNodeId id) {
        const auto it = items_.find(id);
        if (it == items_.end()) return false;
        for (std::uint32_t item : it->second.items)
            if (installed(item) < versions_.at(item)) return false;
        return true;
    };
    auto setAll = [&](TerrainNodeId id, bool drawn, auto&& self) -> void {
        if (const auto it = items_.find(id); it != items_.end())
            for (std::uint32_t item : it->second.items) out.emplace_back(item, drawn);
        const TerrainNode& n = terrain_.node(id);
        if (!n.isLeaf())
            for (TerrainNodeId c : terrain_.siblings(n.children).nodes) self(c, false, self);
    };
    // Whether a node's area is covered by drawn meshes: its children's, if
    // they all are; else its own, if ready (its descendants then undrawn, so
    // nothing overlaps); else not.
    auto cover = [&](TerrainNodeId id, auto&& self) -> bool {
        const TerrainNode& n = terrain_.node(id);
        if (!n.isLeaf()) {
            bool all = true;
            std::vector<TerrainNodeId> kids = terrain_.siblings(n.children).nodes;
            std::vector<bool> covered;
            for (TerrainNodeId c : kids) covered.push_back(self(c, self));
            for (bool c : covered) all = all && c;
            if (all) {
                if (const auto it = items_.find(id); it != items_.end())
                    for (std::uint32_t item : it->second.items) out.emplace_back(item, false);
                return true;
            }
            if (ready(id)) {
                setAll(id, false, setAll);
                if (const auto it = items_.find(id); it != items_.end())
                    for (std::uint32_t item : it->second.items) out.emplace_back(item, true);
                return true;
            }
            if (const auto it = items_.find(id); it != items_.end())
                for (std::uint32_t item : it->second.items) out.emplace_back(item, false);
            return false;  // children partly drawn; the gap fills when they are ready
        }
        const bool r = ready(id);
        if (const auto it = items_.find(id); it != items_.end())
            for (std::uint32_t item : it->second.items) out.emplace_back(item, r);
        return r;
    };
    // Retired items are hidden at once, before their empty meshes install.
    for (std::uint32_t item : freeItems_) out.emplace_back(item, false);
    for (TerrainNodeId r : terrain_.roots()) (void)cover(r, cover);
    return out;
}
