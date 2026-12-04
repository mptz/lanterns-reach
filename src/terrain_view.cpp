// The terrain as the game shows it (terrain_view.h).

#include "terrain_view.h"

#include <chrono>
#include <cmath>
#include <set>

#include "cartographer/terra_toy.h"
#include "fatal.h"
#include "log.h"
#include "packed_quad.h"
#include "profiling.h"

namespace {

SurveyorRules viewRules() {
    SurveyorRules r;
    // No 3D in the view yet: with the toy noise, the 3D patch at full detail
    // takes minutes to plan (beacon_tests --time-3d; RELEASES.md v0.2.12).
    r.threeD = false;
    r.stopWhere3D = true;  // the 2D plan stops where 3D would start; placeholders there
    return r;
}

}  // namespace

TerrainView::TerrainView(const std::string& seed, StateTable& states, std::uint32_t firstItem)
    : states_(states),
      translation_(cartographer::terra::palette(), states),
      terrain_(seed),
      surveyor_(terrain_, viewRules()),
      nextItem_(firstItem) {
    for (int k = 0; k < 2; ++k) {
        // By canonical state text, the blocks' ULIDs (assets/blocks/lamp.json, brick.json).
        const std::optional<StateId> s = states.parse(k == 0 ? "01M8F3N34M3986D3R50903C7NQ" : "01M8F3N34KP3V5GR6YZN05KRG2");
        FATAL_UNLESS(s.has_value(), "terrain view: the placeholder blocks (lamp, brick) aren't known");
        placeholderStates_[k] = *s;
    }
    terrain_.setVisitor([this](TerrainNodeId id, const cartographer::NodeData& d) {
        const cartographer::ColumnTop* top = d.top();
        if (!top) return;  // cube nodes: the 3D layer's
        // Roots aren't meshed: their grids are the roots' own (128² at 1,024
        // units), and within the view radius every root splits (its spacing,
        // 2,048, is coarser than any distance under 2¹⁷ allows), so none is
        // ever drawn.
        if (d.box().log2Size == cartographer::kRootLog2) return;
        const auto t0 = std::chrono::steady_clock::now();
        // No skirts (owner, 2026-12-03: see how the seams look first).
        std::vector<WorldMesh> slabs = meshColumnNode(d.box(), *top, translation_, states_, ColumnMeshOptions{.skirts = false});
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
        if (const auto p = placeholders_.find(id); p != placeholders_.end()) {
            retire(p->second);
            placeholders_.erase(p);
        }
        if (it == items_.end()) return;
        for (std::uint32_t item : it->second.items) retire(item);
        items_.erase(it);
    });
}

void TerrainView::retire(std::uint32_t item) {
    made_.push_back({item, ++versions_[item], WorldMesh{}});  // an empty mesh
    freeItems_.push_back(item);
    ++stats_.retired;
}

void TerrainView::settlePlaceholders() {
    std::set<TerrainNodeId> want;
    std::vector<TerrainNodeId> stack(terrain_.roots().begin(), terrain_.roots().end());
    while (!stack.empty()) {
        const TerrainNodeId id = stack.back();
        stack.pop_back();
        const TerrainNode& n = terrain_.node(id);
        if (!n.isLeaf()) {
            for (TerrainNodeId c : terrain_.siblings(n.children).nodes) stack.push_back(c);
            continue;
        }
        if (surveyor_.wantsConvert(n)) want.insert(id);
    }
    for (auto it = placeholders_.begin(); it != placeholders_.end();) {
        if (want.count(it->first)) {
            ++it;
            continue;
        }
        retire(it->second);
        it = placeholders_.erase(it);
    }
    for (TerrainNodeId id : want) {
        if (placeholders_.count(id)) continue;
        const TerrainNode& n = terrain_.node(id);
        const int log2 = n.box.log2Size, cellLog2 = log2 - 6;
        const double s = static_cast<double>(std::int64_t{1} << cellLog2);
        WorldMesh m;
        // One 64×64-cell top face; the cell under it is z = 0, so the face
        // is at the origin plus one cell: at or below the surface's low point.
        m.origin = {static_cast<double>(n.box.min.x), static_cast<double>(n.box.min.y), (std::floor(n.surface.low / s) - 1.0) * s};
        m.cellLog2 = cellLog2;
        const std::int64_t parity = ((n.box.min.x >> log2) + (n.box.min.y >> log2)) & 1;
        quad::Quad q;
        q.cell = {0, 0, 0};
        q.w = 64;
        q.h = 64;
        q.face = orient::PosZ;
        q.appearance = states_.appearance(placeholderStates_[parity], orient::PosZ);
        m.quads.push_back(quad::pack(q));
        const std::uint32_t item = takeItem();
        placeholders_[id] = item;
        made_.push_back({item, ++versions_[item], std::move(m)});
    }
}

void TerrainView::nodeItems(TerrainNodeId id, std::vector<std::uint32_t>& drawn, std::vector<std::uint32_t>& hidden) const {
    drawn.clear();
    hidden.clear();
    const auto it = items_.find(id);
    const auto p = placeholders_.find(id);
    const bool asPlaceholder = p != placeholders_.end() && terrain_.node(id).isLeaf();
    if (it != items_.end()) (asPlaceholder ? hidden : drawn) = it->second.items;
    if (p != placeholders_.end()) (asPlaceholder ? drawn : hidden).push_back(p->second);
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
    if (complete_) {
        plannedAt_ = viewpoint;
        settlePlaceholders();
    }
    stats_.placeholders = placeholders_.size();
    for (const auto& [id, item] : placeholders_) stats_.placeholderSizes[std::int64_t{1} << terrain_.node(id).box.log2Size]++;
    for (const auto& [id, ni] : items_) stats_.residentQuads += ni.quads;
    if (stats_.plan.splits + stats_.plan.merges > 0 || !complete_)
        LOG_DEBUG(World, "terrain: %d splits, %d merges, %zu meshes made, %zu retired, %zu 3D placeholders, %.1f ms%s",
                  stats_.plan.splits, stats_.plan.merges, stats_.items, stats_.retired, stats_.placeholders,
                  stats_.plan.milliseconds, complete_ ? "" : " (unfinished)");
    return std::move(made_);
}

std::vector<std::pair<std::uint32_t, bool>> TerrainView::drawFlags(const Installed& installed, std::vector<TerrainNodeId>* drawnNodes) const {
    std::vector<std::pair<std::uint32_t, bool>> out;
    std::vector<std::uint32_t> drawn, hidden;
    std::map<TerrainNodeId, bool> nodeOn;  // the last setting wins, as with the items
    // Sets a node's own items: those it is drawn by to `on`, the rest off.
    auto set = [&](TerrainNodeId id, bool on) {
        if (drawnNodes) nodeOn[id] = on;
        nodeItems(id, drawn, hidden);
        for (std::uint32_t item : drawn) out.emplace_back(item, on);
        for (std::uint32_t item : hidden) out.emplace_back(item, false);
    };
    // A node is ready when the items it is drawn by are all installed at
    // their latest version (a node with none, a root, never is).
    auto ready = [&](TerrainNodeId id) {
        nodeItems(id, drawn, hidden);
        if (drawn.empty()) return false;
        for (std::uint32_t item : drawn)
            if (installed(item) < versions_.at(item)) return false;
        return true;
    };
    auto hideAll = [&](TerrainNodeId id, auto&& self) -> void {
        set(id, false);
        const TerrainNode& n = terrain_.node(id);
        if (!n.isLeaf())
            for (TerrainNodeId c : terrain_.siblings(n.children).nodes) self(c, self);
    };
    // Whether a node's area is covered by drawn meshes: its children's, if
    // they all are; else its own, if ready (its descendants then undrawn, so
    // nothing overlaps); else not.
    auto cover = [&](TerrainNodeId id, auto&& self) -> bool {
        const TerrainNode& n = terrain_.node(id);
        if (!n.isLeaf()) {
            bool all = true;
            for (TerrainNodeId c : terrain_.siblings(n.children).nodes) all = self(c, self) && all;
            if (all) {
                set(id, false);
                return true;
            }
            if (ready(id)) {
                hideAll(id, hideAll);
                set(id, true);
                return true;
            }
            set(id, false);
            return false;  // children partly drawn; the gap fills when they are ready
        }
        const bool r = ready(id);
        set(id, r);
        return r;
    };
    // Retired items are hidden at once, before their empty meshes install.
    for (std::uint32_t item : freeItems_) out.emplace_back(item, false);
    for (TerrainNodeId r : terrain_.roots()) (void)cover(r, cover);
    if (drawnNodes) {
        drawnNodes->clear();
        for (const auto& [id, on] : nodeOn)
            if (on) drawnNodes->push_back(id);
    }
    return out;
}
