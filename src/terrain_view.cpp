// The terrain as the game shows it (terrain_view.h).

#include "terrain_view.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <set>

#include "bitmask_mesh.h"
#include "packed_quad.h"
#include "slope_normal.h"
#include "surface_mesh.h"
#include "chunk_walk.h"
#include "fatal.h"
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
            // Blocks, then far surfaces from SurveyorRules::blockSpacingMax
            // (v0.2.15; owner, 2026-12-05: from the handover, 1,024).
            std::vector<WorldMesh> slabs;
            // A far surface to its size's tolerance (step d).
            const SurveyorRules& rules = surveyor_.rules();
            if (top->top.spacing() > rules.blockSpacingMax)
                slabs.push_back(meshColumnSurface(
                    d.box(), *top, translation_, states_,
                    far_tolerance::forNode(d.box().log2Size, rules.levelK, rules.farPixels, rules.blockSpacingMax)));
            else slabs = meshColumnNode(d.box(), *top, translation_, states_);
            stats_.meshMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            addItems(id, slabs);
            return;
        }
        // A 3D chunk: its Brick translated and meshed as a chunk is.
        // (v0.2.14 step b) A coarse leaf's Brick too, at its cell size; an
        // inner node given a Brick by its sibling set's request isn't drawn.
        const auto* brick = d.brick();
        if (!brick || d.box().kind != cartographer::NodeKind::Cube) return;
        const TerrainNode& node = terrain_.node(id);
        if (d.box().log2Size != cartographer::kChunkLog2 && !node.atRungSize()) return;  // a draw node, or a downgrade's replacement
        const auto t0 = std::chrono::steady_clock::now();
        const std::unique_ptr<Brick<StateId>> states = translation_.translate(brick->clone());
        WorldMesh m;
        m.origin = {static_cast<double>(d.box().min.x), static_cast<double>(d.box().min.y), static_cast<double>(d.box().min.z)};
        m.cellLog2 = d.box().log2Size - cartographer::kChunkLog2;
        const MeshContext context{registry_, states_};
        if (const auto* uniform = dynamic_cast<const UniformBrick<StateId>*>(states.get())) {
            if (uniform->state() != kAirState) bitmaskMeshUniform(uniform->state(), context, true, m);
        } else if (const auto* palette = dynamic_cast<const PaletteBrick<StateId>*>(states.get())) {
            // A coarse Brick's faces carry its slope normals (v0.2.15 step d2).
            std::vector<std::uint8_t> normals;
            if (quad::slopeNormals(m.cellLog2)) normals = slope::ofBrick(*palette, states_);
            bitmaskMeshPalette(*palette, context, true, m, normals.empty() ? nullptr : normals.data());
        }
        // A coarse mesh's bits 33–40 are slope normals: no frames in it.
        if (quad::slopeNormals(m.cellLog2))
            for (std::uint64_t raw : m.translucentQuads)
                FATAL_UNLESS(quad::normalCode(quad::unpack(raw)) == 0, "a coarse mesh with connected frames (its bits are slope normals)");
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
        inFlight_.insert(item);
    }
    drawDirty_ = true;
}

void TerrainView::retire(std::uint32_t item) {
    made_.push_back({item, ++versions_[item], WorldMesh{}});  // an empty mesh
    freeItems_.push_back(item);
    inFlight_.erase(item);  // hidden at once; its empty mesh needn't be watched
    drawDirty_ = true;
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
    static const double top = cartographer::terra::kSurfaceFloor -
                              0.5 * static_cast<double>((std::int64_t{1} << cartographer::kRootLog2) / cartographer::kGridSamples);
    return top;
}

double TerrainView::gapSlope(double z) {
    return std::max(0.0, (z - lowest2DTop()) / static_cast<double>(std::int64_t{1} << cartographer::kRootLog2));
}

std::vector<TerrainView::Upload> TerrainView::update(const WorldPos& viewpoint, double budgetMs, double budget3DMs) {
    ZoneScopedN("terrain.view.update");
    const bool below = viewpoint.z < lowest2DTop();
    if (below != below2D_) drawDirty_ = true;
    below2D_ = below;
    viewpoint_ = viewpoint;
    made_.clear();
    stats_ = {};
    // Retiring nodes go first, except those still drawn (v0.2.16 b4: held
    // until what replaces them is drawn; the view's report).
    stats_.released = terrain_.release([this](TerrainNodeId id) { return terrain_.node(id).drawn; });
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
    if (stats_.planned || stats_.build.nodesMade > 0 || stats_.released > 0) syncWaterBoxes();
    if (stats_.planned || stats_.build.nodesMade > 0 || stats_.items > 0 || stats_.retired > 0 || stats_.released > 0) {
        signalDirty_ = true;
        drawDirty_ = true;  // the view radius and "within rung8" follow the viewpoint as it plans
    }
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
    terrain_.expireRequests(now);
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
    // Out to the outermost rung (v0.2.14 step c), through leaves of any
    // size: each 64-unit cell of the walk asks for the leaf at its centre.
    const double reach = surveyor_.rules().rung8;
    auto state = [&](const ChunkMin& c) { return terrain_.leafAt(c.x + 32, c.y + 32, c.z + 32).state; };
    const std::size_t n = std::min<std::size_t>(kWalksPerFrame, picks.size());
    for (std::size_t k = 0; k < n; ++k) {
        const gap::Pick& p = picks[(rotate_ + k) % picks.size()];
        const glm::vec2 ndc{(static_cast<float>(p.x) + 0.5f) / static_cast<float>(width) * 2.0f - 1.0f,
                            (static_cast<float>(p.y) + 0.5f) / static_cast<float>(height) * 2.0f - 1.0f};
        const glm::vec4 q = invViewProj * glm::vec4(ndc, 1.0f, 1.0f);  // on the near plane
        const glm::dvec3 dir = glm::dvec3(glm::vec3(q) / q.w);
        ++signalStats_.walks;
        // A face's unmade neighbour lies before the face but may straddle the
        // outermost rung: a face's walk reaches an 8-unit leaf's diagonal
        // further.
        const double r = p.face ? reach + 512.0 * std::sqrt(3.0) : reach;
        const std::optional<WalkEnd> e = walkRay(camera, dir, r, state);
        if (!e) continue;
        const ChunkMin& c = e->at;
        if (e->state == ChunkState::Unmade) {
            if (terrain_.request(c.x + 32, c.y + 32, c.z + 32, p.face ? Why::Face : Why::Gap, now)) ++signalStats_.found;
        } else if (!p.face && e->clear && terrain_.reveal(c.x + 32, c.y + 32, c.z + 32, Why::Gap, now)) {
            // A gap's ray saw a solid node through empty cells alone (a
            // face's ray may run past its face, so it proves nothing):
            // drawn from now on, split by the next plan where it is large.
            ++signalStats_.found;
            ++signalStats_.revealed;
            plannedAt_.reset();
        }
    }
    rotate_ += n;
    // Found nothing: wait twice as long before the next batch.
    interval_ = signalStats_.found > 0 ? 1 : std::min(2 * interval_, kMaxSkip);
    skip_ = interval_ - 1;
    signalStats_.interval = interval_;
    signalStats_.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

void TerrainView::syncWaterBoxes() {
    ZoneScopedN("terrain.view.waterBoxes");
    const StateId water = translation_.state(cartographer::terra::kWater);
    const MeshContext context{registry_, states_};
    std::vector<TerrainNodeId> stack(terrain_.cubeRoots().begin(), terrain_.cubeRoots().end());
    while (!stack.empty()) {
        const TerrainNodeId id = stack.back();
        stack.pop_back();
        const TerrainNode& n = terrain_.node(id);
        // (Water nodes now split by distance, v0.2.15 step i: a box only on
        // an unsplit one, waterBox's rule, and none left on one split since.)
        if (!n.isLeaf())
            for (TerrainNodeId c : terrain_.siblings(n.children).nodes) stack.push_back(c);
        if (!n.uniform() || n.content != cartographer::Content::Water) continue;
        const bool have = items_.count(id) > 0;
        if (n.waterBox() && !have) {
            WorldMesh m;
            m.origin = {static_cast<double>(n.box.min.x), static_cast<double>(n.box.min.y), static_cast<double>(n.box.min.z)};
            m.cellLog2 = n.box.log2Size - cartographer::kChunkLog2;
            bitmaskMeshUniform(water, context, true, m);
            std::vector<WorldMesh> one;
            one.push_back(std::move(m));
            addItems(id, one);
            chunks_[{n.box.min.x, n.box.min.y}].insert(id);
        } else if (!n.waterBox() && have) {
            for (std::uint32_t item : items_[id]) retire(item);
            items_.erase(id);
            if (auto c = chunks_.find({n.box.min.x, n.box.min.y}); c != chunks_.end()) {
                c->second.erase(id);
                if (c->second.empty()) chunks_.erase(c);
            }
        }
    }
}

std::vector<std::pair<std::uint32_t, std::uint8_t>> TerrainView::signalFlags() {
    std::vector<std::pair<std::uint32_t, std::uint8_t>> out;
    if (!signalDirty_) return out;
    signalDirty_ = false;
    for (const auto& [id, items] : items_) {
        const TerrainNode& n = terrain_.node(id);
        std::uint8_t flags = 0;
        if (n.box.kind == cartographer::NodeKind::Cube) {
            // Per face (orient::Face order), the leaf just across its centre
            // (v0.2.14 step c: of any rung): no signal unless it is unmade.
            flags = 1;
            const std::int64_t s = std::int64_t{1} << n.box.log2Size, h = s / 2;
            const std::int64_t x = n.box.min.x, y = n.box.min.y, z = n.box.min.z;
            const std::int64_t across[6][3] = {{x + s, y + h, z + h}, {x - 1, y + h, z + h}, {x + h, y + s, z + h},
                                               {x + h, y - 1, z + h}, {x + h, y + h, z + s}, {x + h, y + h, z - 1}};
            for (int f = 0; f < 6; ++f)
                if (terrain_.leafAt(across[f][0], across[f][1], across[f][2]).state != ChunkState::Unmade)
                    flags = static_cast<std::uint8_t>(flags | (2u << f));
        } else if (n.hidden) {
            // A column node in a 3D tile (v0.2.16 b5): drawn where the 3D
            // doesn't cover it, its pixels picked as the gap the unmade 3D
            // would leave (else nothing would ask for the tile's 3D beyond
            // the eager chunks).
            flags = gap::kSignalPickSource;
        }
        for (std::uint32_t item : items) out.emplace_back(item, flags);
    }
    for (std::uint32_t item : freeItems_) out.emplace_back(item, std::uint8_t{0});
    return out;
}

std::vector<std::pair<std::uint32_t, bool>> TerrainView::drawFlags(const Installed& installed, std::vector<TerrainNodeId>* drawnNodes,
                                                                   std::vector<std::pair<std::uint32_t, float>>* sinks) {
    ZoneScopedN("terrain.view.drawFlags");
    // Installs: only the items in flight.
    for (auto it = inFlight_.begin(); it != inFlight_.end();) {
        if (installed(*it) >= versions_.at(*it)) {
            it = inFlight_.erase(it);
            drawDirty_ = true;
        } else {
            ++it;
        }
    }
    std::vector<std::pair<std::uint32_t, bool>> changed;
    if (drawDirty_) {
        drawDirty_ = false;
        std::map<TerrainNodeId, NodeDraw> nodes;
        std::vector<TerrainNodeId> drop;
        std::map<std::uint32_t, bool> now;
        std::map<std::uint32_t, float> sunk;
        for (const auto& [item, on] : computeDrawFlags(installed, &nodes, &drop, &sunk)) now[item] = on;  // the last setting wins
        for (const auto& [item, on] : now) {
            const auto it = drawnItems_.find(item);
            if (it == drawnItems_.end() || it->second != on) changed.emplace_back(item, on);
            drawnItems_[item] = on;
        }
        for (const auto& [item, units] : sunk) {
            const auto it = sunkItems_.find(item);
            if ((it == sunkItems_.end() && units != 0.0f) || (it != sunkItems_.end() && it->second != units)) sunkChanged_.emplace_back(item, units);
            sunkItems_[item] = units;
        }
        drawnNodes_.clear();
        std::set<TerrainNodeId> reported;
        for (const auto& [id, d] : nodes) {
            if (d.drawn) drawnNodes_.push_back(id);
            terrain_.reportDraw(id, d.installed, d.drawn);
            if (d.installed || d.drawn) reported.insert(id);
        }
        for (TerrainNodeId id : reported_)  // reported before, not seen now (evicted, or its items gone)
            if (!nodes.count(id)) terrain_.reportDraw(id, false, false);
        reported_ = std::move(reported);
        // Upgrades done (b4): a split node's meshes, held until its children
        // covered it, dropped (they are hidden already).
        for (TerrainNodeId id : drop) {
            const TerrainNode& n = terrain_.node(id);
            if (const auto c = chunks_.find({n.box.min.x, n.box.min.y}); c != chunks_.end()) {
                c->second.erase(id);
                if (c->second.empty()) chunks_.erase(c);
            }
            if (const auto it = items_.find(id); it != items_.end()) {
                for (std::uint32_t item : it->second) retire(item);
                items_.erase(it);
            }
            terrain_.reportUnmeshed(id);
        }
    }
    if (drawnNodes) *drawnNodes = drawnNodes_;
    if (sinks) {
        *sinks = std::move(sunkChanged_);
        sunkChanged_.clear();
    }
    return changed;
}

std::vector<std::pair<std::uint32_t, bool>> TerrainView::drawFlagsFull(const Installed& installed,
                                                                       std::vector<TerrainNodeId>* drawnNodes,
                                                                       std::map<std::uint32_t, float>* sinks) const {
    std::map<TerrainNodeId, NodeDraw> nodes;
    std::map<std::uint32_t, float> sunk;
    auto out = computeDrawFlags(installed, &nodes, nullptr, &sunk);
    if (sinks) *sinks = std::move(sunk);
    if (drawnNodes) {
        drawnNodes->clear();
        for (const auto& [id, d] : nodes)
            if (d.drawn) drawnNodes->push_back(id);
    }
    return out;
}

std::vector<std::pair<std::uint32_t, bool>> TerrainView::computeDrawFlags(const Installed& installed,
                                                                          std::map<TerrainNodeId, NodeDraw>* nodeState,
                                                                          std::vector<TerrainNodeId>* drop,
                                                                          std::map<std::uint32_t, float>* sinks) const {
    std::vector<std::pair<std::uint32_t, bool>> out;
    std::map<TerrainNodeId, NodeDraw>& nodeOn = *nodeState;  // the last setting wins, as with the items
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
    // The 3D (v0.2.16 b4, holding, as the 2D does): from each cube root
    // down, a draw node or water box is drawn once installed. A split node
    // still holding its meshes (an upgrade) is drawn, its descendants
    // hidden, until its children all cover its area; then it isn't, and its
    // meshes are dropped. A downgrade's replacement (a node at its rung's
    // size whose children all retire) is drawn once installed, its
    // descendants hidden; until then its retiring descendants stay drawn
    // (held), and release frees them once they aren't. A retiring node with
    // no replacement above isn't drawn. A node covers its area when drawn,
    // when it has nothing to draw (uniform, or meshed empty), or when its
    // children all do.
    auto set3 = [&](TerrainNodeId id, bool on) {
        nodeOn[id] = {ready(id), on};
        if (const auto* items = itemsOf(id))
            for (std::uint32_t item : *items) out.emplace_back(item, on);
    };
    auto hide3 = [&](TerrainNodeId id, auto&& self) -> void {
        const TerrainNode& n = terrain_.node(id);
        if (itemsOf(id)) set3(id, false);
        if (!n.isLeaf())
            for (TerrainNodeId c : terrain_.siblings(n.children).nodes) self(c, self);
    };
    auto cover3 = [&](TerrainNodeId id, bool replacementAbove, auto&& self) -> bool {
        const TerrainNode& n = terrain_.node(id);
        const auto* items = itemsOf(id);
        const bool has = items && !items->empty();
        if (n.isLeaf()) {
            const bool on = n.detail == Detail::None ? replacementAbove && ready(id) : ready(id) && (n.atDrawSize() || n.waterBox());
            if (items) set3(id, on);
            const bool nothing = n.detail != Detail::None && n.classified && (n.uniform() || (n.meshed && !has));
            return on || nothing;
        }
        bool retiringBelow = true;
        for (TerrainNodeId c : terrain_.siblings(n.children).nodes) retiringBelow = retiringBelow && terrain_.node(c).detail == Detail::None;
        const bool replacement = n.detail != Detail::None && n.atRungSize() && retiringBelow;
        if (replacement && ready(id)) {  // a downgrade's replacement, drawn
            for (TerrainNodeId c : terrain_.siblings(n.children).nodes) hide3(c, hide3);
            set3(id, true);
            return true;
        }
        const bool pending = replacementAbove || (replacement && !n.uniform());
        bool all = true;
        for (TerrainNodeId c : terrain_.siblings(n.children).nodes) all = self(c, pending, self) && all;
        if (all) {
            if (items) set3(id, false);
            if (has && !replacement && drop) drop->push_back(id);  // an upgrade done
            return true;
        }
        if (ready(id) && !replacement) {  // an upgrade held: drawn until its children cover it
            for (TerrainNodeId c : terrain_.siblings(n.children).nodes) hide3(c, hide3);
            set3(id, true);
            return true;
        }
        if (items) set3(id, false);
        return false;
    };
    for (TerrainNodeId r : terrain_.cubeRoots()) (void)cover3(r, false, cover3);
    // Where the 3D draws the surface (v0.2.16 b5): a chunk column is
    // covered when the drawn 3D nodes over it, stacked in z, hold the range
    // of its visible top (the ground, or the sea's surface over water),
    // that range taken from those nodes' own surface ranges (each over its
    // footprint, as its mesh was made: conservative where a larger node's
    // range is wider).
    struct Over {
        std::vector<std::pair<double, double>> spans;
        double lo = std::numeric_limits<double>::infinity(), hi = -std::numeric_limits<double>::infinity();
    };
    std::map<Column, Over> over;
    for (const auto& [id, d] : nodeOn) {
        if (!d.drawn) continue;
        const TerrainNode& n = terrain_.node(id);
        if (n.box.kind != cartographer::NodeKind::Cube) continue;
        const cartographer::NodeBox& b = n.box;
        const std::int64_t s = std::int64_t{1} << b.log2Size;
        const double z0 = static_cast<double>(b.min.z), z1 = z0 + static_cast<double>(s);
        const double lo = std::max(n.surface.low, cartographer::terra::kSeaLevel), hi = std::max(n.surface.high, cartographer::terra::kSeaLevel);
        for (std::int64_t y = b.min.y; y < b.min.y + s; y += 64)
            for (std::int64_t x = b.min.x; x < b.min.x + s; x += 64) {
                Over& o = over[{x, y}];
                o.spans.emplace_back(z0, z1);
                if (n.classified) o.lo = std::min(o.lo, lo), o.hi = std::max(o.hi, hi);
            }
    }
    std::set<Column> covered;
    for (auto& [c, o] : over) {
        if (!(o.lo <= o.hi)) continue;
        std::sort(o.spans.begin(), o.spans.end());
        double from = o.spans.front().first, to = o.spans.front().second;
        bool holds = false;
        for (std::size_t k = 0; k <= o.spans.size(); ++k) {
            if (k < o.spans.size() && o.spans[k].first <= to) {
                to = std::max(to, o.spans[k].second);
                continue;
            }
            holds = holds || (from <= o.lo && to > o.hi);  // one run of spans, the top's range inside it
            if (k < o.spans.size()) from = o.spans[k].first, to = o.spans[k].second;
        }
        if (holds) covered.insert(c);
    }
    // Of a column node's chunk columns, how many are covered.
    auto coverage = [&](const cartographer::NodeBox& b) {
        const std::int64_t size = std::int64_t{1} << b.log2Size;
        std::int64_t n = 0;
        for (auto it = covered.lower_bound({b.min.x, b.min.y}); it != covered.end() && it->first < b.min.x + size; ++it)
            if (it->second >= b.min.y && it->second < b.min.y + size) ++n;
        const std::int64_t side = std::max<std::int64_t>(1, size / 64);
        return std::pair<std::int64_t, std::int64_t>{n, side * side};
    };
    // A column node's own error (the most its drawn top can lie off the
    // surface): half its cell for blocks, its tolerance for a far surface.
    auto error = [&](const cartographer::NodeBox& b) {
        const SurveyorRules& r = surveyor_.rules();
        const double spacing = static_cast<double>((std::int64_t{1} << b.log2Size) / cartographer::kGridSamples);
        return spacing > static_cast<double>(r.blockSpacingMax) ? far_tolerance::forNode(b.log2Size, r.levelK, r.farPixels, r.blockSpacingMax)
                                                                : spacing / 2.0;
    };
    // Sets a column node's items drawn or not (v0.2.16 b5: the surface by
    // one tree, everything else by the 3D): a column node is hidden only
    // when the 3D covers its whole footprint; partly covered, it is drawn
    // sunk by its own error, so where both are drawn the 3D's surface is the
    // one seen. The 3D tiles no longer decide what is drawn, only what is
    // made: a tile whose 3D isn't drawn yet, or doesn't reach, shows its 2D.
    // A column node shown by the dev features: its square's nearest point
    // within rung8 of the viewpoint (in x and y).
    auto shown = [&](const cartographer::NodeBox& b) {
        if (shown2D_ == Shown2D::All) return true;
        if (shown2D_ == Shown2D::None) return false;
        const double size = static_cast<double>(std::int64_t{1} << b.log2Size);
        const double dx = std::max({0.0, static_cast<double>(b.min.x) - viewpoint_.x, viewpoint_.x - static_cast<double>(b.min.x) - size});
        const double dy = std::max({0.0, static_cast<double>(b.min.y) - viewpoint_.y, viewpoint_.y - static_cast<double>(b.min.y) - size});
        return dx * dx + dy * dy < surveyor_.rules().rung8 * surveyor_.rules().rung8;
    };
    auto set = [&](TerrainNodeId id, bool on) {
        const cartographer::NodeBox& b = terrain_.node(id).box;
        const auto [cov, total] = coverage(b);
        on = on && !below2D_ && cov < total && shown(b);
        nodeOn[id] = {ready(id), on};
        if (const auto* items = itemsOf(id))
            for (std::uint32_t item : *items) {
                out.emplace_back(item, on);
                if (sinks) (*sinks)[item] = on && cov > 0 ? static_cast<float>(error(b)) : 0.0f;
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
        // Not wanted: never drawn. (Hidden, inside a 3D tile, is drawn if
        // the 3D doesn't cover it: set.)
        if (n.detail == Detail::None) {
            set(id, false);
            return true;
        }
        // Covered by the 3D, whole: not drawn, nor anything under it.
        if (const auto [cov, total] = coverage(n.box); cov == total) {
            hideAll(id, hideAll);
            return true;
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
        // A leaf beyond the view radius counts as covered (its parent may
        // give way to it) but isn't drawn: the far edge is round.
        const bool r = ready(id);
        set(id, r && surveyor_.inView2D(n.box));
        return r;
    };
    // Retired items are hidden at once, before their empty meshes install.
    for (std::uint32_t item : freeItems_) out.emplace_back(item, false);
    for (TerrainNodeId r : terrain_.roots()) (void)cover(r, cover);
    return out;
}

std::optional<WorldPos> TerrainView::groundAlong(const WorldPos& from, const glm::dvec3& dir) {
    const double len = glm::length(dir);
    if (!(len > 0.0)) return std::nullopt;
    const glm::dvec3 d = dir / len;
    const auto at = [&](double t) { return WorldPos{from.x + t * d.x, from.y + t * d.y, from.z + t * d.z}; };
    const auto above = [&](double t) {
        const WorldPos p = at(t);
        return p.z - standingHeight(p.x, p.y);
    };
    double t = 0.0, clear = above(0.0);
    if (clear <= 0.0) return std::nullopt;
    const double horizontal = std::hypot(d.x, d.y), reach = static_cast<double>(std::int64_t{1} << cartographer::kRootLog2);
    const double lowest = cartographer::terra::kSurfaceFloor;  // the declared floor
    for (;;) {
        const double next = t + std::max({2.0, 0.002 * t, 0.25 * clear});
        if (horizontal * next > reach || next > 4.0 * reach) return std::nullopt;  // out of the view (or straight up)
        if (at(next).z < lowest) return std::nullopt;  // below anything (cannot happen past the surface)
        const double c = above(next);
        if (c <= 0.0) {
            double lo = t, hi = next;  // above at lo, at or below at hi
            for (int i = 0; i < 32 && hi - lo > 0.01; ++i) {
                const double mid = 0.5 * (lo + hi);
                (above(mid) > 0.0 ? lo : hi) = mid;
            }
            const WorldPos p = at(hi);
            return WorldPos{p.x, p.y, standingHeight(p.x, p.y)};
        }
        t = next;
        clear = c;
    }
}
