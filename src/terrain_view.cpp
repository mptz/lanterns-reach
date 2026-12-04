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

namespace {

constexpr std::int64_t kChunk = std::int64_t{1} << cartographer::kChunkLog2;

std::int64_t floorTo(double v, std::int64_t step) {
    return static_cast<std::int64_t>(std::floor(v / static_cast<double>(step))) * step;
}

}  // namespace

SurveyorRules TerrainView::defaultRules() { return SurveyorRules{}; }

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
            // 1,024 units), and within the view radius every root splits,
            // so none is ever drawn.
            if (d.box().log2Size == cartographer::kRootLog2) return;
            const auto t0 = std::chrono::steady_clock::now();
            // At the 2D's cap, in pieces of a chunk column, each hidden alone
            // under 3D. No skirts (owner, 2026-12-03: see how the seams look
            // first).
            const double spacing = static_cast<double>(std::int64_t{1} << d.box().log2Size) / cartographer::kGridSamples;
            const bool pieces = surveyor_.capSpacing() > 0 && spacing <= surveyor_.capSpacing();
            const ColumnMeshOptions options{.skirts = false, .cutCells = pieces ? static_cast<int>(kChunk / static_cast<std::int64_t>(spacing)) : 0};
            std::vector<WorldMesh> slabs = meshColumnNode(d.box(), *top, translation_, states_, options);
            stats_.meshMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            addItems(id, slabs, pieces);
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
        addItems(id, one, false);
        chunks_[{d.box().min.x, d.box().min.y}].insert(id);
    });
    terrain_.setEvictVisitor([this](TerrainNodeId id) {
        const TerrainNode& n = terrain_.node(id);
        if (n.box.kind == cartographer::NodeKind::Cube) {
            const auto c = chunks_.find({n.box.min.x, n.box.min.y});
            if (c != chunks_.end()) {
                c->second.erase(id);
                if (c->second.empty()) chunks_.erase(c);
            }
        }
        const auto it = items_.find(id);
        if (it == items_.end()) return;
        for (std::uint32_t item : it->second.items) {
            pieceColumn_.erase(item);
            retire(item);
        }
        items_.erase(it);
    });
}

void TerrainView::addItems(TerrainNodeId id, std::vector<WorldMesh>& meshes, bool pieces) {
    NodeItems& ni = items_[id];
    for (WorldMesh& m : meshes) {
        const std::uint32_t item = takeItem();
        ni.items.push_back(item);
        if (pieces) pieceColumn_[item] = {floorTo(m.origin.x, kChunk), floorTo(m.origin.y, kChunk)};
        const std::size_t q = m.quads.size() + m.translucentQuads.size() + m.cutoutQuads.size();
        ni.quads += q;
        stats_.quads += q;
        stats_.translucentQuads += m.translucentQuads.size();
        stats_.meshBytes += q * sizeof(std::uint64_t);
        ++stats_.items;
        made_.push_back({item, ++versions_[item], std::move(m)});
    }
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
    ZoneScopedN("terrain.view.update");
    made_.clear();
    stats_ = {};
    bool moved = !plannedAt_;
    if (plannedAt_) {
        const glm::dvec3 d = viewpoint - *plannedAt_;
        moved = std::sqrt(glm::dot(d, d)) >= kReplanDistance;
    }
    if (moved || force) {
        surveyor_.setViewpoint(viewpoint);
        stats_.plan = surveyor_.plan();
        stats_.planned = true;
        plannedAt_ = viewpoint;
        ++passes_;
    }
    if (stats_.planned || !terrain_.idle()) {
        terrain_.setFocus(viewpoint);
        stats_.build = terrain_.build(budgetMs, budget3DMs);
    } else {
        stats_.build.idle = true;
    }
    for (const auto& [id, ni] : items_) stats_.residentQuads += ni.quads;
    if (stats_.build.requests > 0 || stats_.plan.merges > 0)
        LOG_DEBUG(World, "terrain: %d requests (%d nodes, %d chunks), %d merges, %zu meshes made, %zu retired, %.1f ms%s",
                  stats_.build.requests, stats_.build.nodesMade, stats_.build.chunksMade, stats_.plan.merges, stats_.items,
                  stats_.retired, stats_.build.milliseconds, stats_.build.idle ? "" : " (more to build)");
    return std::move(made_);
}

std::vector<std::pair<std::uint32_t, bool>> TerrainView::drawFlags(const Installed& installed, std::vector<TerrainNodeId>* drawnNodes) const {
    std::vector<std::pair<std::uint32_t, bool>> out;
    std::map<TerrainNodeId, bool> nodeOn;  // the last setting wins, as with the items
    auto itemsOf = [&](TerrainNodeId id) -> const std::vector<std::uint32_t>* {
        const auto it = items_.find(id);
        return it == items_.end() ? nullptr : &it->second.items;
    };
    // A node is ready when its items are all installed at their latest
    // version (a node with none never is).
    auto ready = [&](TerrainNodeId id) {
        const auto* items = itemsOf(id);
        if (!items || items->empty()) return false;
        for (std::uint32_t item : *items)
            if (installed(item) < versions_.at(item)) return false;
        return true;
    };
    // The 3D: each chunk drawn once installed; a chunk column is covered
    // while one of its chunks is.
    std::set<Column> covered;
    for (const auto& [col, ids] : chunks_)
        for (TerrainNodeId id : ids) {
            const bool r = ready(id);
            if (drawnNodes) nodeOn[id] = r;
            for (std::uint32_t item : *itemsOf(id)) out.emplace_back(item, r);
            if (r) covered.insert(col);
        }
    // Sets a column node's items drawn or not (a piece under a covered
    // chunk column stays hidden).
    auto set = [&](TerrainNodeId id, bool on) {
        if (drawnNodes) nodeOn[id] = on;
        if (const auto* items = itemsOf(id))
            for (std::uint32_t item : *items) {
                const auto p = pieceColumn_.find(item);
                out.emplace_back(item, on && (p == pieceColumn_.end() || !covered.count(p->second)));
            }
    };
    auto hideAll = [&](TerrainNodeId id, auto&& self) -> void {
        set(id, false);
        const TerrainNode& n = terrain_.node(id);
        if (!n.isLeaf())
            for (TerrainNodeId c : terrain_.siblings(n.children).nodes) self(c, self);
    };
    // Whether a column node's area is covered by drawn meshes: its
    // children's, if they all are; else its own, if ready (its descendants
    // then undrawn, so nothing overlaps); else not.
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
