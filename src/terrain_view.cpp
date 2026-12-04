// The terrain as the game shows it (terrain_view.h).

#include "terrain_view.h"

#include <chrono>
#include <cmath>
#include <set>

#include "bitmask_mesh.h"
#include "cartographer/terra_toy.h"
#include "fatal.h"
#include "log.h"
#include "profiling.h"

SurveyorRules TerrainView::defaultRules() {
    SurveyorRules r;
    r.threeD = true;
    r.full3D = true;  // one chunk per column within the real-block radius (owner, 2026-12-03)
    return r;
}

TerrainView::TerrainView(const std::string& seed, const BlockRegistry& registry, std::uint32_t firstItem,
                         std::optional<SurveyorRules> rules)
    : registry_(registry),
      states_(registry.states()),
      translation_(cartographer::terra::palette(), registry.states()),
      terrain_(seed),
      surveyor_(terrain_, rules ? *rules : defaultRules()),
      nextItem_(firstItem) {
    terrain_.setVisitor([this](TerrainNodeId id, const cartographer::NodeData& d) {
        if (const cartographer::ColumnTop* top = d.top()) {
            // Roots aren't meshed: their grids are the roots' own (128² at
            // 1,024 units), and within the view radius every root splits
            // (its spacing, 2,048, is coarser than any distance under 2¹⁷
            // allows), so none is ever drawn.
            if (d.box().log2Size == cartographer::kRootLog2) return;
            const auto t0 = std::chrono::steady_clock::now();
            // No skirts (owner, 2026-12-03: see how the seams look first).
            std::vector<WorldMesh> slabs = meshColumnNode(d.box(), *top, translation_, states_, ColumnMeshOptions{.skirts = false});
            stats_.meshMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            addItems(id, slabs);
            return;
        }
        // A 3D chunk: its Brick translated and meshed as a chunk is.
        const auto* brick = d.brick();
        if (!brick || d.box().log2Size != cartographer::kChunkLog2) return;
        const auto t0 = std::chrono::steady_clock::now();
        const std::unique_ptr<Brick<StateId>> states = translation_.translate(brick->clone());
        WorldMesh m;
        m.origin = {static_cast<double>(d.box().min.x), static_cast<double>(d.box().min.y), static_cast<double>(d.box().min.z)};
        const MeshContext context{registry_, states_};
        if (const auto* uniform = dynamic_cast<const UniformBrick<StateId>*>(states.get())) {
            if (uniform->state() != kAirState) bitmaskMeshUniform(uniform->state(), context, true, m);
        } else if (const auto* palette = dynamic_cast<const PaletteBrick<StateId>*>(states.get())) {
            bitmaskMeshPalette(*palette, context, true, m);
        }
        stats_.chunkMeshMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        ++stats_.chunks;
        stats_.chunkQuads += m.quads.size() + m.translucentQuads.size() + m.cutoutQuads.size();
        if (m.quads.empty() && m.translucentQuads.empty() && m.cutoutQuads.empty()) return;  // nothing to draw
        std::vector<WorldMesh> one;
        one.push_back(std::move(m));
        addItems(id, one);
    });
    terrain_.setUnmadeVisitor([this](TerrainNodeId id) {  // its mesh goes; the node stays (its box)
        const auto it = items_.find(id);
        if (it == items_.end()) return;
        for (std::uint32_t item : it->second.items) retire(item);
        items_.erase(it);
    });
    terrain_.setEvictVisitor([this](TerrainNodeId id) {
        // A converted column's cube children going: it is 2D again.
        const TerrainNode& n = terrain_.node(id);
        if (n.box.kind == cartographer::NodeKind::Cube && !n.isRoot() &&
            terrain_.node(n.parent).box.kind == cartographer::NodeKind::Column) {
            pending_.erase(n.parent);
            swapped_.erase(n.parent);
        }
        pending_.erase(id);
        swapped_.erase(id);
        const auto it = items_.find(id);
        if (it == items_.end()) return;
        for (std::uint32_t item : it->second.items) retire(item);
        items_.erase(it);
    });
}

void TerrainView::addItems(TerrainNodeId id, std::vector<WorldMesh>& meshes) {
    NodeItems& ni = items_[id];
    for (WorldMesh& m : meshes) {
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
}

bool TerrainView::converted(TerrainNodeId id) const {
    const TerrainNode& n = terrain_.node(id);
    return n.box.kind == cartographer::NodeKind::Column && !n.isLeaf() &&
           terrain_.node(terrain_.siblings(n.children).nodes.front()).box.kind == cartographer::NodeKind::Cube;
}

void TerrainView::retire(std::uint32_t item) {
    made_.push_back({item, ++versions_[item], WorldMesh{}});  // an empty mesh
    freeItems_.push_back(item);
    ++stats_.retired;
}

std::uint32_t TerrainView::takeItem() {
    if (!freeItems_.empty()) {
        const std::uint32_t item = freeItems_.back();
        freeItems_.pop_back();
        return item;
    }
    return nextItem_++;
}

std::vector<TerrainView::Upload> TerrainView::update(const WorldPos& viewpoint, double budgetMs, double budget3DMs, bool force) {
    if (!force && complete_ && plannedAt_) {
        const glm::dvec3 d = viewpoint - *plannedAt_;
        if (std::sqrt(glm::dot(d, d)) < kReplanDistance) return {};
    }
    ZoneScopedN("terrain.view.update");
    made_.clear();
    stats_ = {};
    ++passes_;
    surveyor_.setViewpoint(viewpoint);
    stats_.plan = surveyor_.plan(budgetMs, budget3DMs);
    complete_ = stats_.plan.complete;
    if (complete_) {
        plannedAt_ = viewpoint;
        // Converted columns not yet drawing 3D may swap once installed.
        std::vector<TerrainNodeId> stack(terrain_.roots().begin(), terrain_.roots().end());
        while (!stack.empty()) {
            const TerrainNodeId id = stack.back();
            stack.pop_back();
            const TerrainNode& n = terrain_.node(id);
            if (n.isLeaf() || n.box.kind != cartographer::NodeKind::Column) continue;
            if (converted(id)) {
                if (!swapped_.count(id)) pending_.insert(id);
                continue;
            }
            for (TerrainNodeId c : terrain_.siblings(n.children).nodes) stack.push_back(c);
        }
    }
    for (const auto& [id, ni] : items_) stats_.residentQuads += ni.quads;
    if (stats_.plan.splits + stats_.plan.merges + stats_.plan.conversions > 0 || !complete_)
        LOG_DEBUG(World, "terrain: %d splits, %d conversions, %d merges, %zu meshes made (%zu 3D chunks), %zu retired, %.1f ms%s",
                  stats_.plan.splits, stats_.plan.conversions, stats_.plan.merges, stats_.items, stats_.chunks, stats_.retired,
                  stats_.plan.milliseconds, complete_ ? "" : " (unfinished)");
    return std::move(made_);
}

std::vector<std::pair<std::uint32_t, bool>> TerrainView::drawFlags(const Installed& installed, std::vector<TerrainNodeId>* drawnNodes) const {
    std::vector<std::pair<std::uint32_t, bool>> out;
    std::map<TerrainNodeId, bool> nodeOn;  // the last setting wins, as with the items
    auto itemsOf = [&](TerrainNodeId id) -> const std::vector<std::uint32_t>* {
        const auto it = items_.find(id);
        return it == items_.end() ? nullptr : &it->second.items;
    };
    // Sets a node's own items drawn or not.
    auto set = [&](TerrainNodeId id, bool on) {
        if (drawnNodes) nodeOn[id] = on;
        if (const auto* items = itemsOf(id))
            for (std::uint32_t item : *items) out.emplace_back(item, on);
    };
    // A node is ready when its items are all installed at their latest
    // version (a node with none, a root, never is).
    auto ready = [&](TerrainNodeId id) {
        const auto* items = itemsOf(id);
        if (!items || items->empty()) return false;
        for (std::uint32_t item : *items)
            if (installed(item) < versions_.at(item)) return false;
        return true;
    };
    auto hideAll = [&](TerrainNodeId id, auto&& self) -> void {
        set(id, false);
        const TerrainNode& n = terrain_.node(id);
        if (!n.isLeaf())
            for (TerrainNodeId c : terrain_.siblings(n.children).nodes) self(c, self);
    };
    // A swapped column's 3D: each cube leaf drawn once installed, the rest
    // nothing (a hole, filling in). Returns whether all is installed.
    auto draw3D = [&](TerrainNodeId id, auto&& self) -> bool {
        const TerrainNode& n = terrain_.node(id);
        if (n.isLeaf()) {
            const auto* items = itemsOf(id);
            if (!items) return true;  // nothing to draw
            const bool r = ready(id);
            set(id, r);
            return r;
        }
        set(id, false);
        bool all = true;
        for (TerrainNodeId c : terrain_.siblings(n.children).nodes) all = self(c, self) && all;
        return all;
    };
    // Whether a node's area is covered by drawn meshes: its children's, if
    // they all are; else its own, if ready (its descendants then undrawn, so
    // nothing overlaps); else not.
    auto cover = [&](TerrainNodeId id, auto&& self) -> bool {
        const TerrainNode& n = terrain_.node(id);
        if (converted(id)) {
            // 2D until a complete pass's chunks are all installed, then 3D.
            if (pending_.count(id)) {
                std::vector<std::pair<std::uint32_t, bool>> trial;
                trial.swap(out);
                const bool all = draw3D(id, draw3D);
                trial.swap(out);
                if (all) {
                    pending_.erase(id);
                    swapped_.insert(id);
                }
            }
            if (swapped_.count(id)) {
                set(id, false);
                (void)draw3D(id, draw3D);
                return true;
            }
            hideAll(id, hideAll);
            const bool r = ready(id);
            set(id, r);
            return r;
        }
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
