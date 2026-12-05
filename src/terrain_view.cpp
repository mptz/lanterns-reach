// The terrain as the game shows it (terrain_view.h).

#include "terrain_view.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <set>

#include "bitmask_mesh.h"
#include "chunk_walk.h"
#include "cartographer/terra_toy.h"
#include "log.h"
#include "profiling.h"

TerrainView::TerrainView(const std::string& seed, const BlockRegistry& registry, std::uint32_t firstItem,
                         SurveyorRules rules)
    : registry_(registry),
      states_(registry.states()),
      translation_(cartographer::terra::palette(), registry.states()),
      terrain_(seed),
      surveyor_(terrain_, rules),
      nextItem_(firstItem) {
    terrain_.setVisitor([this](TerrainNodeId id, const cartographer::NodeData& d) {
        if (const cartographer::ColumnTop* top = d.top()) {
            // Roots aren't meshed: their grids are the roots' own (128² at
            // 1,024 units), and within the view radius every root splits,
            // so none is ever drawn.
            if (d.box().log2Size == cartographer::kRootLog2) return;
            const auto t0 = std::chrono::steady_clock::now();
            std::vector<WorldMesh> slabs = meshColumnNode(d.box(), *top, translation_, states_);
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
        for (std::uint32_t item : it->second) retire(item);
        items_.erase(it);
    });
}

void TerrainView::addItems(TerrainNodeId id, std::vector<WorldMesh>& meshes) {
    std::vector<std::uint32_t>& items = items_[id];
    for (WorldMesh& m : meshes) {
        const std::uint32_t item = takeItem();
        items.push_back(item);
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

double TerrainView::lowest2DTop() {
    static const double top = cartographer::terra::lowestSurface() -
                              0.5 * static_cast<double>((std::int64_t{1} << cartographer::kRootLog2) / cartographer::kGridSamples);
    return top;
}

double TerrainView::gapSlope(double z) {
    return std::max(0.0, (z - lowest2DTop()) / static_cast<double>(std::int64_t{1} << cartographer::kRootLog2));
}

std::vector<TerrainView::Upload> TerrainView::update(const WorldPos& viewpoint, double budgetMs, double budget3DMs) {
    ZoneScopedN("terrain.view.update");
    below2D_ = viewpoint.z < lowest2DTop();
    made_.clear();
    stats_ = {};
    // Retiring nodes no longer drawn go first (the ids drawFlags held are
    // still the same nodes: nothing has been planned since).
    stats_.released = terrain_.release([&](TerrainNodeId id) { return held_.count(id) > 0; });
    bool moved = !plannedAt_;
    if (plannedAt_) {
        const glm::dvec3 d = viewpoint - *plannedAt_;
        moved = std::sqrt(glm::dot(d, d)) >= kReplanDistance;
    }
    if (moved) {
        surveyor_.setViewpoint(viewpoint);
        stats_.plan = surveyor_.plan();
        stats_.planned = true;
        plannedAt_ = viewpoint;
    }
    if (stats_.planned || !terrain_.idle()) {
        terrain_.setFocus(viewpoint);
        stats_.build = terrain_.build(budgetMs, budget3DMs);
    } else {
        stats_.build.idle = true;
    }
    if (stats_.planned || stats_.build.nodesMade > 0 || stats_.items > 0 || stats_.retired > 0 || stats_.released > 0)
        signalDirty_ = true;
    if (stats_.build.requests > 0 || stats_.plan.merges > 0)
        LOG_DEBUG(World, "terrain: %d requests (%d nodes, %d chunks), %d merges, %zu meshes made, %zu retired, %.1f ms%s",
                  stats_.build.requests, stats_.build.nodesMade, stats_.build.chunksMade, stats_.plan.merges, stats_.items,
                  stats_.retired, stats_.build.milliseconds, stats_.build.idle ? "" : " (more to build)");
    return std::move(made_);
}

void TerrainView::signal(const WorldPos& camera, const glm::mat4& invViewProj, std::uint32_t width, std::uint32_t height,
                         const std::vector<gap::Pick>& picks, double now) {
    ZoneScopedN("terrain.view.signal");
    const auto t0 = std::chrono::steady_clock::now();
    signalStats_ = {};
    terrain_.expireWanted(now);
    // Back to every frame when the camera has moved or a chunk was made.
    int made = 0;
    for (int n : terrain_.madeBy()) made += n;
    bool reset = made != madeSeen_;
    if (signalledAt_) {
        const glm::dvec3 d = camera - *signalledAt_;
        reset = reset || std::sqrt(glm::dot(d, d)) >= kResetMove;
    }
    if (reset) interval_ = 1, skip_ = 0;
    signalStats_.interval = interval_;
    if (skip_ > 0 || picks.empty() || width == 0 || height == 0) {
        if (skip_ > 0) --skip_;
        return;
    }
    signalStats_.ran = true;
    madeSeen_ = made;
    signalledAt_ = camera;
    const double reach = surveyor_.rules().realBlocks;
    auto state = [&](const ChunkMin& c) { return terrain_.chunkState(c.x, c.y, c.z); };
    const std::size_t n = std::min<std::size_t>(kWalksPerFrame, picks.size());
    for (std::size_t k = 0; k < n; ++k) {
        const gap::Pick& p = picks[(rotate_ + k) % picks.size()];
        const glm::vec2 ndc{(static_cast<float>(p.x) + 0.5f) / static_cast<float>(width) * 2.0f - 1.0f,
                            (static_cast<float>(p.y) + 0.5f) / static_cast<float>(height) * 2.0f - 1.0f};
        const glm::vec4 q = invViewProj * glm::vec4(ndc, 1.0f, 1.0f);  // on the near plane
        const glm::dvec3 dir = glm::dvec3(glm::vec3(q) / q.w);
        ++signalStats_.walks;
        // A face's unmade neighbour lies before the face but may straddle the
        // sphere: a face's walk reaches a chunk's diagonal further.
        const double r = p.face ? reach + 64.0 * std::sqrt(3.0) : reach;
        if (const std::optional<ChunkMin> c = walkToUnmade(camera, dir, r, state))
            if (terrain_.want(c->x, c->y, c->z, p.face ? Why::Face : Why::Gap, now)) ++signalStats_.found;
    }
    rotate_ += n;
    // Found nothing: wait twice as long before the next batch.
    interval_ = signalStats_.found > 0 ? 1 : std::min(2 * interval_, kMaxSkip);
    skip_ = interval_ - 1;
    signalStats_.interval = interval_;
    signalStats_.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

std::vector<std::pair<std::uint32_t, std::uint8_t>> TerrainView::signalFlags() {
    std::vector<std::pair<std::uint32_t, std::uint8_t>> out;
    if (!signalDirty_) return out;
    signalDirty_ = false;
    static constexpr std::int64_t kStep[6][3] = {{64, 0, 0}, {-64, 0, 0}, {0, 64, 0}, {0, -64, 0}, {0, 0, 64}, {0, 0, -64}};
    for (const auto& [id, items] : items_) {
        const TerrainNode& n = terrain_.node(id);
        std::uint8_t flags = 0;
        if (n.box.kind == cartographer::NodeKind::Cube) {
            flags = 1;
            for (int f = 0; f < 6; ++f)
                if (terrain_.chunkState(n.box.min.x + kStep[f][0], n.box.min.y + kStep[f][1], n.box.min.z + kStep[f][2]) !=
                    ChunkState::Unmade)
                    flags = static_cast<std::uint8_t>(flags | (2u << f));
        }
        for (std::uint32_t item : items) out.emplace_back(item, flags);
    }
    for (std::uint32_t item : freeItems_) out.emplace_back(item, std::uint8_t{0});
    return out;
}

std::vector<std::pair<std::uint32_t, bool>> TerrainView::drawFlags(const Installed& installed, std::vector<TerrainNodeId>* drawnNodes) const {
    std::vector<std::pair<std::uint32_t, bool>> out;
    std::map<TerrainNodeId, bool> nodeOn;  // the last setting wins, as with the items
    auto itemsOf = [&](TerrainNodeId id) -> const std::vector<std::uint32_t>* {
        const auto it = items_.find(id);
        return it == items_.end() ? nullptr : &it->second;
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
    // The 3D: each Full chunk drawn once installed; a chunk column is
    // covered while one of its Full chunks is. Retiring chunks wait for the
    // 2D (below).
    std::set<Column> covered;
    std::vector<std::pair<TerrainNodeId, Column>> retiring;
    for (const auto& [col, ids] : chunks_)
        for (TerrainNodeId id : ids) {
            const bool r = ready(id);
            if (terrain_.node(id).detail == Detail::None) {
                if (r) {
                    retiring.emplace_back(id, col);
                    continue;
                }
            }
            const bool on = r && terrain_.node(id).detail != Detail::None;
            if (drawnNodes) nodeOn[id] = on;
            for (std::uint32_t item : *itemsOf(id)) out.emplace_back(item, on);
            if (on) covered.insert(col);
        }
    std::vector<cartographer::NodeBox> drawnColumns;  // for the retiring chunks
    // Sets a column node's items drawn or not. A node with a drawn chunk
    // over its footprint is hidden whole (owner, 2026-12-04: the 2D is
    // coarse, cheap and far; the gap around the 3D's edge is accepted).
    auto underChunk = [&](const cartographer::NodeBox& b) {
        const std::int64_t size = std::int64_t{1} << b.log2Size;
        for (auto it = covered.lower_bound({b.min.x, b.min.y}); it != covered.end() && it->first < b.min.x + size; ++it)
            if (it->second >= b.min.y && it->second < b.min.y + size) return true;
        return false;
    };
    auto set = [&](TerrainNodeId id, bool on) {
        on = on && !below2D_ && !underChunk(terrain_.node(id).box);
        if (on) drawnColumns.push_back(terrain_.node(id).box);
        if (drawnNodes) nodeOn[id] = on;
        if (const auto* items = itemsOf(id))
            for (std::uint32_t item : *items) out.emplace_back(item, on);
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
        // A leaf beyond the view radius counts as covered (its parent may
        // give way to it) but isn't drawn: the far edge is round.
        const bool r = ready(id);
        set(id, r && surveyor_.inView2D(n.box));
        return r;
    };
    // Retired items are hidden at once, before their empty meshes install.
    for (std::uint32_t item : freeItems_) out.emplace_back(item, false);
    for (TerrainNodeId r : terrain_.roots()) (void)cover(r, cover);
    // A retiring chunk stays drawn until the 2D under its column is: then
    // the two swap in this frame.
    held_.clear();
    for (const auto& [id, col] : retiring) {
        bool under2D = false;
        for (const cartographer::NodeBox& b : drawnColumns) {
            const std::int64_t s = std::int64_t{1} << b.log2Size;
            under2D = under2D || (col.first >= b.min.x && col.first < b.min.x + s && col.second >= b.min.y && col.second < b.min.y + s);
        }
        const bool on = !under2D;
        if (on) held_.insert(id);
        if (drawnNodes) nodeOn[id] = on;
        for (std::uint32_t item : *itemsOf(id)) out.emplace_back(item, on);
    }
    if (drawnNodes) {
        drawnNodes->clear();
        for (const auto& [id, on] : nodeOn)
            if (on) drawnNodes->push_back(id);
    }
    return out;
}
