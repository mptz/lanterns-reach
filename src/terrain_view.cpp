// The terrain as the game shows it (terrain_view.h).

#include "terrain_view.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numbers>
#include <set>

#include "bitmask_mesh.h"
#include "cartographer/terrain.h"
#include "packed_quad.h"
#include "slope_normal.h"
#include "surface_mesh.h"
#include "chunk_walk.h"
#include "fatal.h"
#include "cartographer/terra_toy.h"
#include "log.h"
#include "occupancy.h"
#include "profiling.h"

TerrainView::TerrainView(const std::string& seed, const BlockRegistry& registry, std::uint32_t firstItem,
                         SurveyorRules rules)
    : registry_(registry),
      states_(registry.states()),
      translation_(cartographer::terra::palette(), registry.states()),
      terrain_(seed),
      surveyor_(terrain_, rules),
      nextItem_(firstItem) {
    // The probes' block (octree step 5, stage 1: opaque magenta).
    if (const auto t = registry_.find("probe")) probeState_ = registry_.state(*t, orient::kIdentity);
    // Held meshes reinstalled (octree step 5): a downgrade's replacement,
    // or a node merged back, whose sub-cubes the view holds.
    terrain_.setReinstall([this](TerrainNodeId id) {
        if (heldNodes_.count(id) == 0) return false;
        SubCubes sc = takeCubes(held_, heldNodes_, id);  // its seen octants kept: the same meshes were seen
        std::vector<WorldMesh> meshes;
        std::vector<int> which;
        for (int o = 0; o < sub_cubes::kOctants; ++o) {
            SubCube& c = sc[static_cast<std::size_t>(o)];
            c.item = 0;
            if (c.quads == 0) continue;
            meshes.push_back(c.mesh == SubMesh::Fine ? c.fine : c.mesh == SubMesh::Probe ? probeMesh(id, c) : c.coarse);
            which.push_back(o);
        }
        std::uint8_t nonEmpty = 0;  // a child's seen folded in where the parent's octant draws nothing: not kept
        for (int o : which) nonEmpty = static_cast<std::uint8_t>(nonEmpty | (1u << o));
        terrain_.clearSeen(id, nonEmpty);
        installSubCubes(id, std::move(sc), meshes, which);
        return true;
    });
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
                    far_tolerance::forNode(d.box().log2Size, rules.levelRule(), rules.farPixels, rules.blockSpacingMax), true));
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
        const MeshContext context{registry_, states_};
        // The fine Brick's occupancy field (octree step 5b): the fine mesh's
        // slope normals, and the coarse mesh's and the caps' from it too, so
        // both sides of a seam light a slope alike.
        std::optional<slope::Field> fineField;
        auto meshBrick = [&](const Brick<cartographer::WorldgenMaterial>& from, int cellLog2, bool coarse) {
            const std::unique_ptr<Brick<StateId>> states = translation_.translate(from.clone());
            WorldMesh out;
            out.origin = {static_cast<double>(d.box().min.x), static_cast<double>(d.box().min.y), static_cast<double>(d.box().min.z)};
            out.cellLog2 = cellLog2;
            if (const auto* uniform = dynamic_cast<const UniformBrick<StateId>*>(states.get())) {
                if (uniform->state() != kAirState) bitmaskMeshUniform(uniform->state(), context, true, out);
            } else if (const auto* palette = dynamic_cast<const PaletteBrick<StateId>*>(states.get())) {
                // A coarse Brick's faces carry its slope normals (v0.2.15 step d2),
                // a coarse mesh's from the fine Brick's field.
                if (!coarse) fineField.emplace(*palette, states_);
                std::vector<std::uint8_t> normals;
                if (quad::slopeNormals(out.cellLog2))
                    normals = !coarse ? slope::ofBrick(*fineField) : fineField ? slope::ofCoarse(*fineField, *palette, states_) : slope::ofBrick(*palette, states_);
                // A coarse Brick's cells are its low 32³ (sub_cubes::downsample): the mesher reads that corner alone.
                bitmaskMeshPalette(*palette, context, true, out, normals.empty() ? nullptr : normals.data(), coarse ? kChunkSize / 2 : kChunkSize);
            }
            return out;
        };
        WorldMesh m = meshBrick(*brick, d.box().log2Size - cartographer::kChunkLog2, false);
        // A coarse mesh's bits 33–40 are slope normals: no frames in it.
        if (quad::slopeNormals(m.cellLog2))
            for (std::uint64_t raw : m.translucentQuads)
                FATAL_UNLESS(quad::normalCode(quad::unpack(raw)) == 0, "a coarse mesh with connected frames (its bits are slope normals)");
        stats_.chunkMeshMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        ++stats_.chunks;
        stats_.chunkQuads += m.quads.size() + m.translucentQuads.size() + m.cutoutQuads.size();
        if (m.quads.empty() && m.translucentQuads.empty() && m.cutoutQuads.empty()) return;  // nothing to draw
        // A uniform Brick (a water box): one item, no sub-cubes
        // (design/terrain-states.md: water boxes stay one item). A certain solid
        // chunk has sub-cubes like any node (octree step 6e), at probes.
        if (node.content != cartographer::Content::Solid && dynamic_cast<const UniformBrick<cartographer::WorldgenMaterial>*>(brick)) {
            terrain_.clearSeen(id);  // no sub-cubes for a sample to land on
            eraseCubes(subCubes_, subCubeNodes_, id);
            std::vector<WorldMesh> one;
            one.push_back(std::move(m));
            addItems(id, one);
            chunks_[{d.box().min.x, d.box().min.y}].insert(id);
            return;
        }
        // Its sub-cubes (design/terrain-states.md; octree steps 4 and 5):
        // each octant's fine mesh (the node's, split at the octant
        // boundaries) and coarse one (the Brick downsampled, at twice the
        // cell size), each with its seam caps, made together and held; an item per
        // octant with fine quads, installed coarse (fine for an always fine
        // node, or where the coarse mesh is empty) until it is seen.
        eraseCubes(held_, heldNodes_, id);  // meshed anew: nothing held supersedes it
        const auto t1 = std::chrono::steady_clock::now();  // the sub-cubes' meshing (Stats::subCubeMs)
        const std::vector<cartographer::WorldgenMaterial> coarseCells = sub_cubes::downsample(*brick);
        const auto appearance = [&](cartographer::WorldgenMaterial mat, int face) {
            return states_.appearance(translation_.state(mat), static_cast<orient::Face>(face));
        };
        sub_cubes::CapNormal fineNormal, coarseNormal;
        if (fineField) {
            if (quad::slopeNormals(m.cellLog2)) fineNormal = [&](glm::ivec3 c) { return fineField->code(c); };
            coarseNormal = [&](glm::ivec3 c) { return fineField->blockCode(c); };
        }
        sub_cubes::addFineCaps(m, *brick, coarseCells, appearance, fineNormal);
        std::array<WorldMesh, sub_cubes::kOctants> fine = sub_cubes::splitByOctant(m);
        const std::unique_ptr<Brick<cartographer::WorldgenMaterial>> coarseBrick = cartographer::buildBrick(coarseCells, kChunkSize / 2);
        WorldMesh coarseWhole = meshBrick(*coarseBrick, m.cellLog2 + 1, true);
        sub_cubes::addCaps(coarseWhole, *brick, coarseCells, appearance, coarseNormal);
        std::array<WorldMesh, sub_cubes::kOctants> coarse = sub_cubes::splitByOctant(coarseWhole, 16);
        const bool fineNow = node.alwaysFine;
        // A node made for no sighting (the sweep's) stands at probes until seen
        // (octree step 6e), unless it is always fine (next to the viewpoint:
        // installed fine at once), or something is drawn over it already (a held
        // parent's mesh, in an upgrade): that area is on screen, and a probe would
        // replace visible terrain.
        const std::int64_t half = (std::int64_t{1} << d.box().log2Size) / 2;
        const bool probe = node.unseen && !fineNow && probeState_.value != 0 &&
                           terrain_.drawnAt(d.box().min.x + half, d.box().min.y + half, d.box().min.z + half) == kNoTerrainNode;
        SubCubes sc;
        std::vector<WorldMesh> meshes;
        std::vector<int> which;
        for (int o = 0; o < sub_cubes::kOctants; ++o) {
            SubCube& c = sc[static_cast<std::size_t>(o)];
            c = {};
            WorldMesh& f = fine[static_cast<std::size_t>(o)];
            c.quads = static_cast<int>(f.quads.size() + f.translucentQuads.size() + f.cutoutQuads.size());
            c.coarse = std::move(coarse[static_cast<std::size_t>(o)]);
            if (c.quads == 0) continue;
            c.fine = f;
            c.mesh = probe ? SubMesh::Probe : fineNow || c.coarse.empty() ? SubMesh::Fine : SubMesh::Coarse;
            c.locked = !fineNow && subCubeDistance(node, o) > fineReach(node);  // step 5b
            meshes.push_back(c.mesh == SubMesh::Fine ? std::move(f) : c.mesh == SubMesh::Probe ? probeMesh(id, c) : c.coarse);
            which.push_back(o);
        }
        stats_.subCubeMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count();
        // Meshed anew (merged back with no held meshes): what was seen of it
        // stays seen where there is still something to draw.
        std::uint8_t nonEmpty = 0;
        for (int o : which) nonEmpty = static_cast<std::uint8_t>(nonEmpty | (1u << o));
        terrain_.clearSeen(id, nonEmpty);
        installSubCubes(id, std::move(sc), meshes, which);
    });
    terrain_.setEvictVisitor([this](TerrainNodeId id) {
        eraseCubes(subCubes_, subCubeNodes_, id);
        eraseCubes(held_, heldNodes_, id);
        retireProbe(id);  // a probe standing for it (its held parent's octant probes went with eraseCubes)
        if (!dropItems(id)) return;
        // Its meshes gone: neither installed nor drawn (v0.2.16 b8,
        // invariant 1; the view writes these).
        terrain_.reportDraw(id, false, false);
        reported_.erase(id);
    });
}

void TerrainView::installSubCubes(TerrainNodeId id, SubCubes&& sc, std::vector<WorldMesh>& meshes, const std::vector<int>& which) {
    addItems(id, meshes);
    const std::vector<std::uint32_t>& items = items_[id];
    for (std::size_t k = 0; k < which.size(); ++k) sc[static_cast<std::size_t>(which[k])].item = items[items.size() - which.size() + k];
    putCubes(subCubes_, subCubeNodes_, id, std::move(sc));
    const cartographer::NodeBox& b = terrain_.node(id).box;
    chunks_[{b.min.x, b.min.y}].insert(id);
}

bool TerrainView::dropItems(TerrainNodeId id) {
    const cartographer::NodeBox& b = terrain_.node(id).box;
    if (const auto c = chunks_.find({b.min.x, b.min.y}); c != chunks_.end()) {
        c->second.erase(id);
        if (c->second.empty()) chunks_.erase(c);
    }
    const auto it = items_.find(id);
    if (it == items_.end()) return false;
    for (std::uint32_t item : it->second) retire(item), itemNode_.erase(item);
    items_.erase(it);
    return true;
}

void TerrainView::addItems(TerrainNodeId id, std::vector<WorldMesh>& meshes) {
    std::vector<std::uint32_t>& items = items_[id];
    for (WorldMesh& m : meshes) {
        const std::uint32_t item = takeItem();
        items.push_back(item);
        itemNode_[item] = id;
        ++stats_.items;
        firstVersion_[item] = ++versions_[item];
        made_.push_back({item, versions_[item], std::move(m)});
        inFlight_.insert(item);
    }
    drawDirty_ = true;
}

TerrainView::SubCubes TerrainView::takeCubes(CubeMap& map, std::set<TerrainNodeId>& nodes, TerrainNodeId node) {
    SubCubes out;
    if (nodes.count(node) == 0) return out;
    const std::array<TerrainNodeId, 8>& octants = *terrain_.octantsIfAny(node);
    if (&map == &held_)
        for (TerrainNodeId octant : octants) retireHeldProbe(octant);  // the held mesh leaves: its octants' probes with it
    nodes.erase(node);
    for (std::size_t k = 0; k < sub_cubes::kOctants; ++k) {
        const auto it = map.find(octants[k]);
        out[k] = std::move(it->second);
        map.erase(it);
    }
    return out;
}

void TerrainView::putCubes(CubeMap& map, std::set<TerrainNodeId>& nodes, TerrainNodeId node, SubCubes&& cubes) {
    const std::array<TerrainNodeId, 8>& octants = terrain_.octantsOf(node);
    for (std::size_t k = 0; k < sub_cubes::kOctants; ++k) map[octants[k]] = std::move(cubes[k]);
    nodes.insert(node);
}

void TerrainView::eraseCubes(CubeMap& map, std::set<TerrainNodeId>& nodes, TerrainNodeId node) {
    if (nodes.count(node) == 0) return;
    if (&map == &held_)
        for (TerrainNodeId octant : *terrain_.octantsIfAny(node)) retireHeldProbe(octant);
    nodes.erase(node);
    for (TerrainNodeId octant : *terrain_.octantsIfAny(node)) map.erase(octant);
}

TerrainNodeId TerrainView::octantOfItem(std::uint32_t item) const {
    const auto node = itemNode_.find(item);
    if (node == itemNode_.end() || subCubeNodes_.count(node->second) == 0) return kNoTerrainNode;
    for (TerrainNodeId octant : *terrain_.octantsIfAny(node->second)) {
        const SubCube& c = subCubes_.at(octant);
        if (c.quads > 0 && c.item == item) return octant;
    }
    return kNoTerrainNode;
}

void TerrainView::noteSamples(const std::vector<seen::Sample>& samples, double now) {
    for (const seen::Sample& s : samples) {
        if (s.item == 0) continue;
        const std::uint32_t item = s.item - 1;
        // A probe seen: its child requested (octree step 5).
        if (const auto p = probeChild_.find(item); p != probeChild_.end()) {
            bool* seenFlag = nullptr;
            if (const auto fp = frontierProbes_.find(p->second); fp != frontierProbes_.end()) {
                seenFlag = &fp->second.seen;
            } else {
                const auto h = held_.find(p->second);
                FATAL_UNLESS(h != held_.end(), "a probe item with no frontier probe and no held octant");
                seenFlag = &h->second.probeSeen;
            }
            bool& seen = *seenFlag;
            if (!seen) seen = true, ++probesSeen_;
            const TerrainNode& c = terrain_.node(p->second);
            const std::int64_t h = (std::int64_t{1} << c.box.log2Size) / 2;
            if (c.live && !c.classified) (void)terrain_.request(c.box.min.x + h, c.box.min.y + h, c.box.min.z + h, Why::Probe, now);
            continue;
        }
        const TerrainNodeId octant = octantOfItem(item);
        if (octant == kNoTerrainNode) continue;  // not a sub-cube's (a column node's, a water box's), or retired since
        if (!terrain_.node(terrain_.node(octant).parent).meshed) continue;
        subCubes_.at(octant).seenAt = now;
        if (!terrain_.node(octant).seen) terrain_.reportSeen(octant);
    }
    refreshSubCubes(now);
}

void TerrainView::requestFromSamples(const WorldPos& camera, const glm::mat4& invViewProj, std::uint32_t width, std::uint32_t height,
                                     const std::vector<seen::Sample>& samples, double now) {
    ZoneScopedN("terrain.view.requestFromSamples");
    sampleStats_ = {};
    if (width == 0 || height == 0) return;
    const auto t0 = std::chrono::steady_clock::now();
    // A sample's world point: its pixel's ray through the near plane (view
    // z = near, camera-relative), scaled out to its view distance.
    auto ray = [&](const seen::Sample& s) {
        const glm::vec2 ndc{(static_cast<float>(s.x) + 0.5f) / static_cast<float>(width) * 2.0f - 1.0f,
                            (static_cast<float>(s.y) + 0.5f) / static_cast<float>(height) * 2.0f - 1.0f};
        const glm::vec4 q = invViewProj * glm::vec4(ndc, 1.0f, 1.0f);
        return glm::dvec3(glm::vec3(q) / q.w);
    };
    auto cell = [](double v) { return static_cast<std::int64_t>(std::floor(v)); };
    std::vector<const seen::Sample*> threeD;
    for (const seen::Sample& s : samples) {
        if (s.item == 0 || s.distance <= 0.0) continue;
        const auto node = itemNode_.find(s.item - 1);
        if (node == itemNode_.end()) continue;  // a probe's, or retired since
        const TerrainNode& n = terrain_.node(node->second);
        if (n.box.kind == cartographer::NodeKind::Column) {
            ++sampleStats_.twoD;
            if ((terrainKind(node->second) & (kTerrain2D | kTerrainInReach)) != (kTerrain2D | kTerrainInReach)) continue;
            const glm::dvec3 p = glm::dvec3(camera.x, camera.y, camera.z) + ray(s) * (s.distance / seen::kSampleNear);
            if (terrain_.request(cell(p.x), cell(p.y), cell(p.z), Why::Sample2D, now)) ++sampleStats_.found2D;
        } else {
            ++sampleStats_.threeD;
            threeD.push_back(&s);
        }
    }
    const std::size_t n = std::min<std::size_t>(kSampleWalks, threeD.size());
    for (std::size_t k = 0; k < n; ++k) {
        const seen::Sample& s = *threeD[(sampleRotate_ + k) % threeD.size()];
        const glm::dvec3 dir = ray(s);
        const double reach = glm::length(dir) * (s.distance / seen::kSampleNear) - 1.0;  // to just before its point
        if (reach <= 0.0) continue;
        ++sampleStats_.walks;
        const std::optional<WalkEnd> e = terrain_.firstAlong(camera, dir, reach);
        if (!e || e->state != CellPass::Want) continue;
        // Only where the 2D stands as a probe for the missing 3D (the quadtree's finest nodes in
        // reach), the same boundary as Sample2D's exact slot: beyond it the 2D is the blend.
        const TerrainNodeId col = terrain_.columnOver(cartographer::NodeBox{cartographer::NodeKind::Cube, {e->at.x, e->at.y, e->at.z}, cartographer::kChunkLog2});
        if (col == kNoTerrainNode || (terrainKind(col) & kTerrain2DProbe) == 0) continue;
        if (terrain_.request(e->at.x + 32, e->at.y + 32, e->at.z + 32, Why::Sample3D, now)) ++sampleStats_.found3D;
    }
    sampleRotate_ += n;
    sampleStats_.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

double TerrainView::subCubeDistance(const TerrainNode& n, int octant) const {
    const double q = static_cast<double>(std::int64_t{1} << n.box.log2Size) / 4;
    const glm::dvec3 centre(static_cast<double>(n.box.min.x) + q * ((octant & 1) != 0 ? 3 : 1),
                            static_cast<double>(n.box.min.y) + q * ((octant & 2) != 0 ? 3 : 1),
                            static_cast<double>(n.box.min.z) + q * ((octant & 4) != 0 ? 3 : 1));
    const glm::dvec3 d = centre - glm::dvec3(viewpoint_.x, viewpoint_.y, viewpoint_.z);
    return std::sqrt(glm::dot(d, d));
}

double TerrainView::fineReach(const TerrainNode& n) const {
    return surveyor_.rules().fineReach * surveyor_.bandRadius(n.box.log2Size) / 2;
}

void TerrainView::switchMesh(SubCube& c, SubMesh to) {
    c.mesh = to;
    pending_.push_back({c.item, ++versions_[c.item], to == SubMesh::Fine ? c.fine : c.coarse});
    inFlight_.insert(c.item);
    if (to == SubMesh::Fine) ++switches_;
}

void TerrainView::dropUnseenFine() {
    // A node no longer always fine (the plan moved its eager chunks): its
    // sub-cubes fine only for that, never seen, go coarse now (invariant 16),
    // not at the next readback, and it counts as no timeout.
    for (TerrainNodeId id : subCubeNodes_) {
        const TerrainNode& n = terrain_.node(id);
        if (n.alwaysFine || !n.meshed) continue;
        for (TerrainNodeId octant : *terrain_.octantsIfAny(id)) {
            SubCube& c = subCubes_.at(octant);
            if (c.mesh == SubMesh::Fine && !c.coarse.empty() && !std::isfinite(c.seenAt)) switchMesh(c, SubMesh::Coarse);
        }
    }
}

void TerrainView::refreshSubCubes(double now) {
    const SurveyorRules& rules = surveyor_.rules();
    for (TerrainNodeId id : subCubeNodes_) {
        const TerrainNode& n = terrain_.node(id);
        if (!n.meshed) continue;
        const std::array<TerrainNodeId, 8>& octants = *terrain_.octantsIfAny(id);
        const double reach = fineReach(n);  // (an always fine node's sub-cubes go fine below, before it is read)
        for (int o = 0; o < sub_cubes::kOctants; ++o) {
            SubCube& c = subCubes_.at(octants[static_cast<std::size_t>(o)]);
            if (c.mesh == SubMesh::Probe) {  // a seen sample brings the real mesh
                if (std::isfinite(c.seenAt)) switchMesh(c, c.coarse.empty() ? SubMesh::Fine : SubMesh::Coarse);
                continue;
            }
            if (c.mesh == SubMesh::None || c.coarse.empty()) continue;  // nothing, or fine for want of a coarse mesh
            if (n.alwaysFine) {
                c.locked = false;
                if (c.mesh == SubMesh::Coarse) switchMesh(c, SubMesh::Fine);
                continue;
            }
            // The fine reach, with the rungs' hysteresis.
            const double d = subCubeDistance(n, o);
            if (!c.locked && d > reach * (1 + rules.hysteresis)) c.locked = true;
            else if (c.locked && d < reach) c.locked = false;
            if (c.timeout <= 0.0) c.timeout = rules.coarsenAfter;
            const bool recent = now - c.seenAt <= c.timeout;
            if (c.mesh == SubMesh::Fine && !(recent && !c.locked)) {
                if (!c.locked) c.coarsenedAt = now, ++coarsened_;  // by timeout: counts toward the backoff
                switchMesh(c, SubMesh::Coarse);
            } else if (c.mesh == SubMesh::Coarse && recent && !c.locked) {
                // Back to fine; seen again soon after a timeout: T doubles.
                if (c.coarsenedAt >= 0.0) {
                    if (now - c.coarsenedAt < 2 * c.timeout) c.timeout = std::min(2 * c.timeout, rules.coarsenAfterMax), ++backoffs_;
                    else c.timeout = rules.coarsenAfter;
                    c.coarsenedAt = -1.0;
                }
                switchMesh(c, SubMesh::Fine);
            }
        }
    }
}

TerrainView::Memory TerrainView::memory(const std::function<std::uint64_t(std::uint32_t item)>& itemBytes) const {
    using cartographer::NodeKind;
    // Rows by (kind, size): column then cube, largest first.
    std::map<std::pair<int, int>, MemoryRow> rows;
    auto row = [&](const cartographer::NodeBox& b) -> MemoryRow& {
        MemoryRow& r = rows[{b.kind == NodeKind::Column ? 0 : 1, -b.log2Size}];
        r.kind = b.kind;
        r.log2Size = b.log2Size;
        return r;
    };
    for (TerrainNodeId id = 0; id < static_cast<TerrainNodeId>(terrain_.nodeSlots()); ++id) {
        const TerrainNode& n = terrain_.node(id);
        if (!n.live) continue;
        MemoryRow& r = row(n.box);
        ++r.nodes;
        r.recordBytes += sizeof(TerrainNode);
        if (n.occupancy) r.occupancyBytes += sizeof(occupancy::Grid);
    }
    auto meshBytes = [](const WorldMesh& m) { return 8 * (m.quads.size() + m.translucentQuads.size() + m.cutoutQuads.size()); };
    // Sub-cubes are keyed by their octant nodes; they draw their parent.
    for (const CubeMap* map : {&subCubes_, &held_})
        for (const auto& [octant, c] : *map) {
            const TerrainNode& o = terrain_.node(octant);
            const bool parent = o.live && o.parent != kNoTerrainNode && terrain_.node(o.parent).live;
            MemoryRow& r = row(parent ? terrain_.node(o.parent).box : o.box);
            r.fineBytes += meshBytes(c.fine);
            r.coarseBytes += meshBytes(c.coarse);
            if (c.probeItem != 0) ++r.probes, r.vram += itemBytes(c.probeItem);
        }
    for (const auto& [id, items] : items_) {
        MemoryRow& r = row(terrain_.node(id).box);
        for (std::uint32_t item : items) r.vram += itemBytes(item);
    }
    for (const auto& [id, p] : frontierProbes_) {
        MemoryRow& r = row(terrain_.node(id).box);
        ++r.probes;
        r.vram += itemBytes(p.item);
    }
    Memory out;
    for (auto& [key, r] : rows) out.rows.push_back(r);
    out.slabBytes = terrain_.bytes();
    out.keyRegions = terrain_.cartographer().keys().size();
    out.keyBytes = terrain_.cartographer().keys().bytes();
    return out;
}

TerrainView::SubCubeStats TerrainView::subCubeStats() const {
    SubCubeStats st;
    for (const auto& [octant, c] : subCubes_) {
        st.coarse += c.mesh == SubMesh::Coarse ? 1 : 0, st.fine += c.mesh == SubMesh::Fine ? 1 : 0;
        st.locked += c.mesh == SubMesh::Coarse && c.locked ? 1 : 0;
    }
    // The meshes held off the GPU (both of every sub-cube, and held nodes'),
    // by their quads' bytes.
    auto bytes = [](const WorldMesh& m) { return 8 * (m.quads.size() + m.translucentQuads.size() + m.cutoutQuads.size()); };
    for (const auto* map : {&subCubes_, &held_})
        for (const auto& [octant, c] : *map) st.bytes += bytes(c.fine) + bytes(c.coarse);
    st.probes = static_cast<int>(frontierProbes_.size());
    for (const auto& [octant, c] : held_) st.probes += c.probeItem != 0 ? 1 : 0;
    for (const auto& [octant, c] : subCubes_) st.subProbes += c.mesh == SubMesh::Probe ? 1 : 0;
    st.held = static_cast<int>(heldNodes_.size());
    st.switches = switches_;
    st.coarsened = coarsened_;
    st.backoffs = backoffs_;
    st.probesSeen = probesSeen_;
    return st;
}

WorldMesh TerrainView::boxMesh(const cartographer::NodeBox& b, const int lo[3], const int hi[3], StateId state, const StateTable& states) {
    WorldMesh m;
    m.origin = {static_cast<double>(b.min.x), static_cast<double>(b.min.y), static_cast<double>(b.min.z)};
    m.cellLog2 = b.log2Size - cartographer::kChunkLog2;
    for (int face = 0; face < 6; ++face) {
        const int a = face / 2, bit = quad::kBitAxis[face], row = quad::kRowAxis[face];
        quad::Quad q;
        q.face = static_cast<orient::Face>(face);
        q.cell[a] = face % 2 == 0 ? hi[a] - 1 : lo[a];
        q.cell[bit] = lo[bit];
        q.cell[row] = lo[row];
        q.w = hi[bit] - lo[bit];
        q.h = hi[row] - lo[row];
        q.appearance = states.appearance(state, q.face);
        m.quads.push_back(quad::pack(q));
    }
    return m;
}

WorldMesh TerrainView::probeMesh(TerrainNodeId parent, const SubCube& c) const {
    const cartographer::NodeBox& b = terrain_.node(parent).box;
    const MeshBounds bounds = meshBounds(c.fine);
    if (bounds.empty()) {
        WorldMesh m;
        m.origin = {static_cast<double>(b.min.x), static_cast<double>(b.min.y), static_cast<double>(b.min.z)};
        m.cellLog2 = b.log2Size - cartographer::kChunkLog2;
        return m;
    }
    const double cell = static_cast<double>(std::int64_t{1} << (b.log2Size - cartographer::kChunkLog2));
    int lo[3], hi[3];
    for (int a = 0; a < 3; ++a) {
        lo[a] = std::clamp(static_cast<int>(std::floor(static_cast<double>(bounds.lo[a]) / cell)), 0, 63);
        hi[a] = std::clamp(static_cast<int>(std::ceil(static_cast<double>(bounds.hi[a]) / cell)), lo[a] + 1, 64);
    }
    return boxMesh(b, lo, hi, probeState_, states_);
}

void TerrainView::syncFrontierProbes() {
    if (probeState_.value == 0) return;
    // Retired where the Surveyor no longer wants one (a made node's is retired by
    // sweepProbes once its meshes are installed).
    std::vector<TerrainNodeId> drop;
    for (const auto& [child, p] : frontierProbes_) {
        const TerrainNode& n = terrain_.node(child);
        if (!n.live || !n.isLeaf() || (!n.probeWanted && !n.classified)) drop.push_back(child);  // a made node's stands until installed; a split one's goes
    }
    for (TerrainNodeId child : drop) retireProbe(child);
    // Made where it does, over the node's whole box.
    static constexpr int kLo[3] = {0, 0, 0}, kHi[3] = {64, 64, 64};
    std::vector<TerrainNodeId> stack(terrain_.cubeRoots().begin(), terrain_.cubeRoots().end());
    while (!stack.empty()) {
        const TerrainNodeId id = stack.back();
        stack.pop_back();
        const TerrainNode& n = terrain_.node(id);
        if (!n.isLeaf()) {
            for (TerrainNodeId c : terrain_.siblings(n.children).nodes) stack.push_back(c);
            continue;
        }
        if (!n.probeWanted || n.classified || probeOf(id)) continue;
        const std::uint32_t item = takeItem();
        frontierProbes_[id] = {item, n.parent, false};
        probeChild_[item] = id;
        chunkFlagsDirty_ = true;  // its flags set (chunkFlags)
        firstVersion_[item] = ++versions_[item];
        pending_.push_back({item, versions_[item], boxMesh(n.box, kLo, kHi, probeState_, states_)});
        drawDirty_ = true;
    }
}

void TerrainView::addProbes(TerrainNodeId parent) {
    const TerrainNode& p = terrain_.node(parent);
    if (heldNodes_.count(parent) == 0 || p.isLeaf() || probeState_.value == 0) return;
    const std::array<TerrainNodeId, 8>& octants = *terrain_.octantsIfAny(parent);
    const std::vector<TerrainNodeId>& kids = terrain_.siblings(p.children).nodes;
    for (std::size_t k = 0; k < kids.size() && k < 8; ++k) {
        const TerrainNodeId child = kids[k];
        FATAL_UNLESS(child == octants[k], "invariant 18: a held node's child not its octant node");
        const TerrainNode& c = terrain_.node(child);
        SubCube& sc = held_.at(child);
        if (c.classified || c.detail == Detail::None || sc.quads == 0 || probeOf(child)) continue;
        WorldMesh mesh = probeMesh(parent, sc);
        if (mesh.empty()) continue;
        const std::uint32_t item = takeItem();
        sc.probeItem = item;
        probeChild_[item] = child;
        chunkFlagsDirty_ = true;  // its flags set (chunkFlags)
        firstVersion_[item] = ++versions_[item];
        pending_.push_back({item, versions_[item], std::move(mesh)});
    }
    drawDirty_ = true;
}

void TerrainView::retireProbe(TerrainNodeId child) {
    if (const auto it = frontierProbes_.find(child); it != frontierProbes_.end()) {
        probeChild_.erase(it->second.item);
        retire(it->second.item);
        frontierProbes_.erase(it);
    }
    retireHeldProbe(child);
}

void TerrainView::retireHeldProbe(TerrainNodeId octant) {
    if (const auto h = held_.find(octant); h != held_.end() && h->second.probeItem != 0) {
        probeChild_.erase(h->second.probeItem);
        retire(h->second.probeItem);
        h->second.probeItem = 0;
        h->second.probeSeen = false;
    }
}

void TerrainView::sweepProbes(const Installed& installed) {
    std::vector<TerrainNodeId> done;
    std::vector<std::pair<TerrainNodeId, TerrainNodeId>> standing;  // (node, the node its probe's mesh is held under, or none)
    for (const auto& [child, p] : frontierProbes_) standing.emplace_back(child, p.parent);
    for (const auto& [octant, sc] : held_)
        if (sc.probeItem != 0) standing.emplace_back(octant, terrain_.node(octant).parent);
    for (const auto& [child, parent] : standing) {
        const TerrainNode& c = terrain_.node(child);
        bool gone = !c.live || c.detail == Detail::None || c.parent != parent;
        if (!gone && c.classified) {
            // Made: retired once its meshes are installed, or at once if it
            // has none (air, or meshed empty).
            const auto it = items_.find(child);
            bool ready = true;
            if (it != items_.end())
                for (std::uint32_t item : it->second) ready = ready && installed(item) >= firstVersion_.at(item);
            gone = ready;
        }
        if (gone) done.push_back(child);
    }
    for (TerrainNodeId child : done) retireProbe(child);
}

std::vector<std::string> TerrainView::validate() const {
    std::vector<std::string> out;
    auto fail = [&](const char* what, TerrainNodeId id) {
        const cartographer::NodeBox& b = terrain_.node(id).box;
        char line[160];
        std::snprintf(line, sizeof line, "%s (node log2 %d at %lld %lld %lld)", what, b.log2Size, static_cast<long long>(b.min.x),
                      static_cast<long long>(b.min.y), static_cast<long long>(b.min.z));
        out.emplace_back(line);
    };
    for (TerrainNodeId id : subCubeNodes_) {
        const TerrainNode& n = terrain_.node(id);
        const std::array<TerrainNodeId, 8>& octants = *terrain_.octantsIfAny(id);
        std::uint8_t nonEmpty = 0;
        for (int o = 0; o < sub_cubes::kOctants; ++o) {
            const SubCube& c = subCubes_.at(octants[static_cast<std::size_t>(o)]);
            // 14. a sub-cube holds a mesh only if its node is meshed.
            if (c.mesh != SubMesh::None && !n.meshed) fail("14: a sub-cube with a mesh on a node not meshed", id);
            if (c.quads > 0) nonEmpty = static_cast<std::uint8_t>(nonEmpty | (1u << o));
        }
        // 16. fine only if seen, or its node always fine, or for want of a
        // coarse mesh (how recently is refreshSubCubes's, by the clock).
        for (int o = 0; o < sub_cubes::kOctants; ++o) {
            const SubCube& c = subCubes_.at(octants[static_cast<std::size_t>(o)]);
            if (c.mesh == SubMesh::Fine && !n.alwaysFine && !c.coarse.empty() && !std::isfinite(c.seenAt)) fail("16: fine, never seen, not always fine", id);
        }
        // 15. seen octants among its non-empty sub-cubes.
        if ((terrain_.seenOctants(id) & ~nonEmpty) != 0) fail("15: a seen octant with nothing to draw", id);
    }
    // 17 (step 5; unified nodes stage 3b). A probe stands for a live node: an
    // upgrade's, on a held sub-cube with quads whose octant node is a live child
    // of the held node (invariant 18); a frontier one (octree step 6e) for a live
    // leaf the Surveyor wants one for, or made and awaiting its meshes.
    for (const auto& [child, p] : frontierProbes_) {
        const TerrainNode& c = terrain_.node(child);
        if (!(c.live && c.parent == p.parent && c.isLeaf())) fail("17: a frontier probe for no leaf", child);
        else if (c.detail == Detail::None || c.installed) fail("17: a frontier probe for a node not wanted, or installed", child);
    }
    for (const auto& [octant, sc] : held_) {
        if (sc.probeItem == 0) continue;
        const TerrainNode& c = terrain_.node(octant);
        const bool ok = c.live && heldNodes_.count(c.parent) != 0 && !terrain_.node(c.parent).isLeaf() && sc.quads > 0 &&
                        probeChild_.count(sc.probeItem) != 0 && probeChild_.at(sc.probeItem) == octant;
        if (!ok) fail("17: a held octant's probe for no live child of a held node, or with no quads", octant);
        else if (c.detail == Detail::None || c.installed) fail("17: a held octant's probe for a node not wanted, or installed", octant);
    }
    // The view's own bookkeeping: what it holds is for live nodes, each record
    // in one place (eviction leaves nothing behind).
    for (const std::set<TerrainNodeId>* nodes : {&subCubeNodes_, &heldNodes_})
        for (TerrainNodeId id : *nodes)
            if (!terrain_.node(id).live || !terrain_.octantsIfAny(id)) fail("view: sub-cubes for a node not live, or with no octant nodes", id);
    if (subCubes_.size() != 8 * subCubeNodes_.size() || held_.size() != 8 * heldNodes_.size())
        out.emplace_back("view: sub-cubes keyed by an octant of no node with them");
    for (TerrainNodeId id : heldNodes_) {
        if (subCubeNodes_.count(id) != 0) fail("view: a node's sub-cubes both installed and held", id);
        if (items_.count(id) != 0) fail("view: a held node with items", id);
    }
    for (const auto& [id, items] : items_) {
        if (!terrain_.node(id).live) fail("view: items for a node not live", id);
        for (std::uint32_t item : items)
            if (const auto it = itemNode_.find(item); it == itemNode_.end() || it->second != id) fail("view: an item not mapped to its node", id);
    }
    if (itemNode_.size() != [&] { std::size_t n = 0; for (const auto& [id, items] : items_) n += items.size(); return n; }())
        out.emplace_back("view: an item mapped to a node that doesn't hold it");
    std::size_t owned = frontierProbes_.size();
    for (const auto& [child, p] : frontierProbes_)
        if (const auto it = probeChild_.find(p.item); it == probeChild_.end() || it->second != child) fail("view: a frontier probe's item not mapped to it", child);
    for (const auto& [octant, sc] : held_) owned += sc.probeItem != 0 ? 1 : 0;
    if (probeChild_.size() != owned) out.emplace_back("view: a probe item no frontier probe or held octant owns");
    return out;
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

std::vector<TerrainView::Upload> TerrainView::update(const WorldPos& viewpoint, double budgetMs, double budget3DMs,
                                                    std::optional<double> now) {
    ZoneScopedN("terrain.view.update");
    const bool below = viewpoint.z < lowest2DTop();
    if (below != below2D_) drawDirty_ = true;
    below2D_ = below;
    viewpoint_ = viewpoint;
    if (now) terrain_.expireRequests(*now);  // what no sample or sweep has renewed
    // made_ already holds what was retired since the last update (the draw
    // flags' drops, the samples' probes): kept, so the renderer frees them.
    for (Upload& u : pending_) made_.push_back(std::move(u));  // switches and probes since the last
    pending_.clear();
    stats_ = {};
    // Retiring nodes go first, except those still drawn (v0.2.16 b4: held
    // until what replaces them is drawn; the view's report).
    stats_.released = terrain_.release([this](TerrainNodeId id) { return terrain_.node(id).drawn; });
    bool moved = !planViewpoint_;
    if (planViewpoint_) {
        const glm::dvec3 d = viewpoint - *planViewpoint_;
        moved = std::sqrt(glm::dot(d, d)) >= kReplanDistance;
    }
    // Refinement left by the last plan: again once kRefineWait has passed.
    if (surveyor_.refinementLeft()) moved = moved || !now || !plannedTime_ || *now - *plannedTime_ >= kRefineWait;
    if (moved) {
        surveyor_.setViewpoint(viewpoint);
        stats_.plan = surveyor_.plan();
        stats_.planned = true;
        planViewpoint_ = viewpoint;
        plannedTime_ = now;
        dropUnseenFine();
    }
    // The sweep's requests are built against a credit that accrues at its
    // share of each frame (Terrain::accrueSweepCredit).
    {
        const double dt = now && lastUpdateAt_ ? std::clamp(*now - *lastUpdateAt_, 0.0, 0.1) : 1.0 / 60.0;
        lastUpdateAt_ = now;
        terrain_.accrueSweepCredit(dt * 1000.0 * surveyor_.rules().sweepBuildShare);
    }
    if (stats_.planned || !terrain_.idle() || (terrain_.requestCount() > 0 && terrain_.sweepCredit() >= 0.0)) {
        terrain_.setFocus(viewpoint);
        stats_.build = terrain_.build(budgetMs, budget3DMs);
    } else {
        stats_.build.idle = true;
    }
    // The frontier probes (octree step 6e): the Surveyor's intent after a plan or
    // after nodes are made (the frontier moves), the view's items from it.
    if (stats_.planned || stats_.build.nodesMade > 0) {
        const auto scanStart = std::chrono::steady_clock::now();
        surveyor_.markFrontierProbes();
        stats_.frontierMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - scanStart).count();
        stats_.frontierScanned = true;
        syncFrontierProbes();
    }
    if (stats_.planned || stats_.build.nodesMade > 0 || stats_.released > 0) syncWaterBoxes();
    if (stats_.planned || stats_.build.nodesMade > 0 || stats_.items > 0 || stats_.retired > 0 || stats_.released > 0) {
        chunkFlagsDirty_ = true;
        drawDirty_ = true;  // the view radius and "within reach3D" follow the viewpoint as it plans
    }
    if (stats_.build.requests > 0 || stats_.plan.merges > 0)
        LOG_DEBUG(World, "terrain: %d requests (%d nodes, %d chunks), %d merges, %zu meshes made, %zu retired, %.1f ms%s",
                  stats_.build.requests, stats_.build.nodesMade, stats_.build.chunksMade, stats_.plan.merges, stats_.items,
                  stats_.retired, stats_.build.milliseconds, stats_.build.idle ? "" : " (more to build)");
    return std::exchange(made_, {});
}

namespace {
// SplitMix64: a seeded sequence the same on every platform (the sweep's
// directions, so runs reproduce).
std::uint64_t nextRandom(std::uint64_t& state) {
    std::uint64_t z = (state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
double unit(std::uint64_t& state) { return static_cast<double>(nextRandom(state) >> 11) * 0x1.0p-53; }
}  // namespace

glm::dvec3 TerrainView::sweepDirection(std::uint64_t& rng, const glm::dvec3& velocity) {
    const double speed = glm::length(velocity);
    const double follow = std::min(kSweepMotionMax, speed / (speed + kSweepSpeed));
    const double pick = unit(rng), u1 = unit(rng), u2 = unit(rng);
    if (speed > 0.0 && pick < follow) {
        // Within the cone about the motion: uniform in the cap's solid angle.
        const glm::dvec3 w = velocity / speed;
        const glm::dvec3 a = std::abs(w.z) < 0.9 ? glm::dvec3(0, 0, 1) : glm::dvec3(1, 0, 0);
        const glm::dvec3 b = glm::normalize(glm::cross(w, a)), c = glm::cross(w, b);
        const double cosT = 1.0 - u1 * (1.0 - std::cos(kSweepCone)), sinT = std::sqrt(1.0 - cosT * cosT), phi = 2.0 * std::numbers::pi * u2;
        return w * cosT + (b * std::cos(phi) + c * std::sin(phi)) * sinT;
    }
    // Around the sphere, weighted toward the horizon: the height's sine the
    // square of a uniform number, its sign a coin (more rays near 0 than a
    // uniform sphere's, whose sine is uniform).
    const double sign = unit(rng) < 0.5 ? -1.0 : 1.0;
    const double z = sign * u1 * u1, r = std::sqrt(1.0 - z * z), phi = 2.0 * std::numbers::pi * u2;
    return {r * std::cos(phi), r * std::sin(phi), z};
}

void TerrainView::sweep(const WorldPos& camera, double now) {
    ZoneScopedN("terrain.view.sweep");
    sweepStats_ = {};
    const int rays = surveyor_.rules().sweepRays;
    // The viewpoint's velocity, smoothed over the calls (a frame's jitter).
    if (sweepAt_ && now > sweepTime_) {
        const glm::dvec3 v = glm::dvec3(camera.x - sweepAt_->x, camera.y - sweepAt_->y, camera.z - sweepAt_->z) / (now - sweepTime_);
        sweepVelocity_ = 0.9 * sweepVelocity_ + 0.1 * v;
    }
    sweepAt_ = camera;
    sweepTime_ = now;
    if (rays <= 0) return;
    const auto t0 = std::chrono::steady_clock::now();
    // The region meant to be 3D (the handover); the band beyond it is the
    // 2D/3D handoff's and the 2D's samples'.
    const double reach = surveyor_.rules().handover;
    for (int k = 0; k < rays; ++k) {
        const glm::dvec3 dir = sweepDirection(sweepRng_, sweepVelocity_);
        ++sweepStats_.rays;
        // No pixel has seen past what is made: the walk stops at the first
        // unmade node, and at a made one it has no line-of-sight through.
        const std::optional<WalkEnd> e = terrain_.firstVisibleAlong(camera, dir, reach);
        if (!e) continue;
        const ChunkMin& c = e->at;
        if (e->state == CellPass::Want) {
            if (terrain_.request(c.x + 32, c.y + 32, c.z + 32, Why::Sweep, now)) ++sweepStats_.found;
        }
    }
    sweepStats_.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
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
            dropItems(id);
        }
    }
}

std::uint8_t TerrainView::terrainKind(TerrainNodeId id) const {
    const cartographer::NodeBox& b = terrain_.node(id).box;
    if (b.kind != cartographer::NodeKind::Column) return 0;
    // In the reach where its footprint meets a cube root's (the 3D's extent).
    const std::int64_t s = std::int64_t{1} << b.log2Size;
    for (TerrainNodeId r : terrain_.cubeRoots()) {
        const cartographer::NodeBox& rb = terrain_.node(r).box;
        const std::int64_t rs = std::int64_t{1} << rb.log2Size;
        if (rb.min.x < b.min.x + s && b.min.x < rb.min.x + rs && rb.min.y < b.min.y + s && b.min.y < rb.min.y + rs) {
            // The quadtree's finest size (the cap, with 3D on: spacing 8, 512 units) stands as a
            // probe for the missing 3D: it is visible only where the 3D drew nothing (octree step 6e).
            const bool finest = surveyor_.capSpacing() > 0.0 && static_cast<double>(s) / cartographer::kGridSamples <= surveyor_.capSpacing();
            return static_cast<std::uint8_t>(kTerrain2D | kTerrainInReach | (finest ? kTerrain2DProbe : 0));
        }
    }
    return kTerrain2D;
}

std::vector<std::pair<std::uint32_t, std::uint8_t>> TerrainView::chunkFlags() {
    std::vector<std::pair<std::uint32_t, std::uint8_t>> out;
    if (!chunkFlagsDirty_) return out;
    chunkFlagsDirty_ = false;
    kindsChanged_.clear();
    for (const auto& [id, items] : items_) {
        const TerrainNode& n = terrain_.node(id);
        const std::uint8_t kind = terrainKind(id);
        for (std::uint32_t item : items) kindsChanged_.emplace_back(item, kind);
        const std::uint8_t flags = n.box.kind == cartographer::NodeKind::Cube ? 1 : 0;  // a 3D terrain chunk
        for (std::uint32_t item : items) out.emplace_back(item, flags);
    }
    for (std::uint32_t item : freeItems_) out.emplace_back(item, std::uint8_t{0}), kindsChanged_.emplace_back(item, std::uint8_t{0});
    // A probe is no terrain chunk and no 2D: its item may have been another
    // node's, retired and taken again before this ran, so set, not assumed.
    for (const auto& [item, node] : probeChild_) out.emplace_back(item, std::uint8_t{0}), kindsChanged_.emplace_back(item, std::uint8_t{0});
    return out;
}

std::vector<std::pair<std::uint32_t, bool>> TerrainView::drawFlags(const Installed& installed, std::vector<TerrainNodeId>* drawnNodes) {
    ZoneScopedN("terrain.view.drawFlags");
    if (!probeChild_.empty()) {
        const std::size_t before = probeChild_.size();
        sweepProbes(installed);
        if (probeChild_.size() != before) drawDirty_ = true;
    }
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
        for (const auto& [item, on] : computeDrawFlags(installed, &nodes, &drop)) now[item] = on;  // the last setting wins
        for (const auto& [item, on] : now) {
            const auto it = drawnItems_.find(item);
            if (it == drawnItems_.end() || it->second != on) changed.emplace_back(item, on);
            drawnItems_[item] = on;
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
            dropItems(id);
            // Its sub-cube meshes held off the GPU, for retreating (octree
            // step 5), and probes for its unmade children whose octants had
            // quads.
            if (subCubeNodes_.count(id) != 0) {
                SubCubes sc = takeCubes(subCubes_, subCubeNodes_, id);  // invariant 14: no installed sub-cube on a node not meshed
                for (SubCube& c : sc) c.item = 0;
                putCubes(held_, heldNodes_, id, std::move(sc));
            }
            terrain_.reportDraw(id, false, false);  // invariant 1: its meshes gone
            reported_.erase(id);
            terrain_.reportUnmeshed(id);
            addProbes(id);
        }
    }
    if (drawnNodes) *drawnNodes = drawnNodes_;
    return changed;
}

std::vector<std::pair<std::uint32_t, bool>> TerrainView::drawFlagsFull(const Installed& installed,
                                                                       std::vector<TerrainNodeId>* drawnNodes) const {
    std::map<TerrainNodeId, NodeDraw> nodes;
    auto out = computeDrawFlags(installed, &nodes, nullptr);
    if (drawnNodes) {
        drawnNodes->clear();
        for (const auto& [id, d] : nodes)
            if (d.drawn) drawnNodes->push_back(id);
    }
    return out;
}

std::vector<std::pair<std::uint32_t, bool>> TerrainView::computeDrawFlags(const Installed& installed,
                                                                          std::map<TerrainNodeId, NodeDraw>* nodeState,
                                                                          std::vector<TerrainNodeId>* drop) const {
    std::vector<std::pair<std::uint32_t, bool>> out;
    std::map<TerrainNodeId, NodeDraw>& nodeOn = *nodeState;  // the last setting wins, as with the items
    auto itemsOfNode = [&](TerrainNodeId id) -> const std::vector<std::uint32_t>* {
        const auto it = items_.find(id);
        return it == items_.end() ? nullptr : &it->second;
    };
    // A node is ready when its items are all installed at their latest
    // version (a node with none never is).
    auto ready = [&](TerrainNodeId id) {
        const auto* items = itemsOfNode(id);
        if (!items || items->empty()) return false;
        for (std::uint32_t item : *items)
            if (installed(item) < firstVersion_.at(item)) return false;  // a mesh installed (a switch keeps the old drawn)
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
    // no replacement above isn't drawn, a held split node included. A node covers its area when drawn,
    // when it has nothing to draw (uniform, or meshed empty), or when its
    // children all do.
    // "No 3D" changes only what reaches the renderer: the nodes' state and
    // reports stay as if drawn.
    auto set3 = [&](TerrainNodeId id, bool on) {
        nodeOn[id] = {ready(id), on};
        if (const auto* items = itemsOfNode(id))
            for (std::uint32_t item : *items) out.emplace_back(item, on && shown3D_);
    };
    auto hide3 = [&](TerrainNodeId id, auto&& self) -> void {
        const TerrainNode& n = terrain_.node(id);
        if (itemsOfNode(id)) set3(id, false);
        if (!n.isLeaf())
            for (TerrainNodeId c : terrain_.siblings(n.children).nodes) self(c, self);
    };
    // What a node's area has: `all`, covered or not waited for (as the swap
    // counts it); `real`, covered by drawn meshes or by having nothing to draw
    // (octree, unified nodes stage 3: the swap per octant needs the difference,
    // since a child the swap doesn't wait for has nothing drawn yet).
    struct Cover {
        bool all, real;
    };
    // `heldAbove`: under a split node still holding its meshes (an upgrade held).
    auto cover3 = [&](TerrainNodeId id, bool replacementAbove, bool heldAbove, auto&& self) -> Cover {
        const TerrainNode& n = terrain_.node(id);
        const auto* items = itemsOfNode(id);
        const bool has = items && !items->empty();
        if (n.isLeaf()) {
            const bool on = n.detail == Detail::None ? replacementAbove && ready(id) : ready(id) && (n.atDrawSize() || n.waterBox());
            if (items) set3(id, on);
            const bool nothing = n.detail != Detail::None && n.classified && (n.uniform() || (n.meshed && !has));
            // Under a held node, an unmade draw node the swap doesn't wait
            // for (neither eager nor a seen child, Terrain::swapWants) is left
            // out: it doesn't keep the held node drawn.
            const bool left = heldAbove && !n.classified && n.detail != Detail::None && n.atDrawSize() && !terrain_.swapWants(id);
            return {on || nothing || left, on || nothing};
        }
        bool retiringBelow = true;
        for (TerrainNodeId c : terrain_.siblings(n.children).nodes) retiringBelow = retiringBelow && terrain_.node(c).detail == Detail::None;
        const bool replacement = n.detail != Detail::None && n.atRungSize() && retiringBelow;
        if (replacement && ready(id)) {  // a downgrade's replacement, drawn
            for (TerrainNodeId c : terrain_.siblings(n.children).nodes) hide3(c, hide3);
            set3(id, true);
            return {true, true};
        }
        const bool pending = replacementAbove || (replacement && !n.uniform());
        const std::vector<TerrainNodeId>& kids = terrain_.siblings(n.children).nodes;
        std::array<Cover, 8> covers{};
        bool all = true, real = true;
        for (std::size_t k = 0; k < kids.size() && k < 8; ++k) {
            covers[k] = self(kids[k], pending, heldAbove || n.meshed, self);
            all = all && covers[k].all;
            real = real && covers[k].real;
        }
        if (all) {
            if (items) set3(id, false);
            if (has && !replacement && drop) drop->push_back(id);  // an upgrade done
            return {true, real};
        }
        // An upgrade held: drawn until its children cover it. Retiring, only
        // as a retiring leaf is, under a replacement still to come (owner,
        // 2026-12-11: else, with nothing above to replace it, as after a
        // teleport, it stayed drawn and release never freed it).
        if (ready(id) && !replacement && (n.detail != Detail::None || replacementAbove)) {
            // The swap per octant (unified nodes stage 3): a child that covers its
            // octant by drawing is shown and the held node's mesh for that octant
            // is not; a child that doesn't is hidden and the held node's mesh shows.
            const auto* octants = terrain_.octantsIfAny(id);
            bool anyOn = false;
            for (std::size_t k = 0; k < kids.size() && k < 8; ++k)
                if (!covers[k].real) hide3(kids[k], hide3);
            if (items) {
                for (std::uint32_t item : *items) {
                    bool on = true;  // an item not found among the octants (none expected) stays drawn
                    if (octants)
                        for (std::size_t k = 0; k < 8; ++k) {
                            const auto sc = subCubes_.find((*octants)[k]);
                            if (sc != subCubes_.end() && sc->second.quads > 0 && sc->second.item == item) on = !covers[k].real;
                        }
                    anyOn = anyOn || on;
                    out.emplace_back(item, on && shown3D_);
                }
            }
            nodeOn[id] = {ready(id), anyOn || !items};
            return {true, true};
        }
        if (items) set3(id, false);
        return {false, false};
    };
    for (TerrainNodeId r : terrain_.cubeRoots()) (void)cover3(r, false, false, cover3);
    // Sets a column node's items drawn or not. Where the 3D draws too, the
    // stencil decides per pixel (octree step 6a: the 3D drawn before the 2D,
    // the 2D only where the 3D drew nothing); no 2D below the 2D's lowest top.
    auto set = [&](TerrainNodeId id, bool on) {
        on = on && !below2D_ && shown2D_;
        nodeOn[id] = {ready(id), on};
        if (const auto* items = itemsOfNode(id))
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
        // Not wanted: never drawn.
        if (n.detail == Detail::None) {
            set(id, false);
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
    // Probes (octree step 5): drawn while they stand (a hidden 3D draws none).
    for (const auto& [item, node] : probeChild_) out.emplace_back(item, shown3D_);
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
