// The sub-cube study (subcube_study.h).

#include "subcube_study.h"

#include <algorithm>

#include "cartographer/terra_toy.h"
#include "log.h"
#include "packed_quad.h"

namespace subcube {

namespace {

constexpr int kHalf = 32;

void splitInto(const std::vector<std::uint64_t>& from, std::array<WorldMesh, 8>& out, std::vector<std::uint64_t> WorldMesh::*list,
               int half) {
    for (const std::uint64_t raw : from) {
        const quad::Quad q = quad::unpack(raw);
        const int f = static_cast<int>(q.face);
        const int bit = quad::kBitAxis[f], row = quad::kRowAxis[f];
        // Pieces along the bit and row axes, split at the half.
        auto pieces = [half](int start, int extent) {
            std::vector<std::pair<int, int>> p;
            if (start < half && start + extent > half) p = {{start, half - start}, {half, start + extent - half}};
            else p = {{start, extent}};
            return p;
        };
        for (const auto& [b0, bw] : pieces(q.cell[bit], q.w))
            for (const auto& [r0, rh] : pieces(q.cell[row], q.h)) {
                quad::Quad p = q;
                p.cell[bit] = b0;
                p.cell[row] = r0;
                p.w = bw;
                p.h = rh;
                const int o = (p.cell.x >= half ? 1 : 0) + (p.cell.y >= half ? 2 : 0) + (p.cell.z >= half ? 4 : 0);
                (out[static_cast<std::size_t>(o)].*list).push_back(quad::pack(p));
            }
    }
}

int quadCount(const WorldMesh& m) { return static_cast<int>(m.quads.size() + m.translucentQuads.size() + m.cutoutQuads.size()); }

}  // namespace

std::array<WorldMesh, 8> splitByOctant(const WorldMesh& m, int half) {
    std::array<WorldMesh, 8> out;
    for (WorldMesh& o : out) {
        o.origin = m.origin;
        o.cellLog2 = m.cellLog2;
    }
    splitInto(m.quads, out, &WorldMesh::quads, half);
    splitInto(m.translucentQuads, out, &WorldMesh::translucentQuads, half);
    splitInto(m.cutoutQuads, out, &WorldMesh::cutoutQuads, half);
    return out;
}

std::vector<cartographer::WorldgenMaterial> downsample(const Brick<cartographer::WorldgenMaterial>& b) {
    using cartographer::WorldgenMaterial;
    std::vector<WorldgenMaterial> cells(kBrickCells, cartographer::kWorldgenAir);
    for (int z = 0; z < kHalf; ++z)
        for (int y = 0; y < kHalf; ++y)
            for (int x = 0; x < kHalf; ++x) {
                WorldgenMaterial solid = cartographer::kWorldgenAir, water = cartographer::kWorldgenAir;
                bool anySolid = false, anyWater = false;
                for (int dz = 1; dz >= 0; --dz)  // the top first: the topmost solid wins
                    for (int dy = 0; dy < 2; ++dy)
                        for (int dx = 0; dx < 2; ++dx) {
                            const WorldgenMaterial m =
                                b.at(static_cast<std::uint32_t>(brickCellIndex(2 * x + dx, 2 * y + dy, 2 * z + dz)));
                            if (m == cartographer::kWorldgenAir) continue;
                            if (cartographer::terra::isWater(m)) {
                                if (!anyWater) water = m, anyWater = true;
                            } else if (!anySolid) {
                                solid = m, anySolid = true;
                            }
                        }
                cells[brickCellIndex(x, y, z)] = anySolid ? solid : anyWater ? water : cartographer::kWorldgenAir;
            }
    return cells;
}

int quadsBelow(const WorldMesh& m, const std::function<double(int i, int j)>& surface, std::array<int, kDepthBands>* depths) {
    const double s = static_cast<double>(1 << m.cellLog2);
    int n = 0;
    auto count = [&](const std::vector<std::uint64_t>& list) {
        for (const std::uint64_t raw : list) {
            const quad::Quad q = quad::unpack(raw);
            int i = q.cell.x, j = q.cell.y, top = 0;
            switch (q.face) {
                case orient::PosZ: top = q.cell.z + 1; i += q.w / 2; j += q.h / 2; break;
                case orient::NegZ: top = q.cell.z; i += q.w / 2; j += q.h / 2; break;
                case orient::PosX:
                case orient::NegX: top = q.cell.z + q.h; j += q.w / 2; break;
                default: top = q.cell.z + q.h; i += q.w / 2; break;  // ±y
            }
            const double zTop = m.origin.z + s * top;
            const double under = surface(std::clamp(i, 0, 63), std::clamp(j, 0, 63)) - zTop;
            if (under >= s) {
                ++n;
                if (depths) ++(*depths)[under < 8 ? 0 : under < 16 ? 1 : under < 32 ? 2 : under < 64 ? 3 : 4];
            }
        }
    };
    count(m.quads);
    count(m.translucentQuads);
    count(m.cutoutQuads);
    return n;
}

void Study::addNode(TerrainNodeId id, std::array<Octant, 8> octants) {
    for (Octant& o : octants) {
        o.fineQuads = std::max(o.fineQuads, 0);
        o.coarseQuads = quadCount(o.coarse);
    }
    nodes_[id] = std::move(octants);
}

void Study::noteVisible(const std::function<bool(std::uint32_t)>& visible) {
    for (auto& [id, octants] : nodes_)
        for (Octant& o : octants)
            if (o.fineQuads > 0 && visible(o.item)) o.seen = true;
}

void Study::report(const std::function<bool(TerrainNodeId)>& drawn) const {
    long nodes = 0, seenNodes = 0, itemsToday = 0, itemsSplit = 0, itemsNew = 0, probes = 0;
    long quadsToday = 0, quadsNew = 0, quadsSeenFine = 0, quadsUnseenCoarse = 0, quadsUnseenFine = 0;
    long belowAll = 0, belowUnseenOctants = 0, belowUnseenNodes = 0;
    long octantsWithQuads = 0, octantsSeen = 0;
    for (const auto& [id, octants] : nodes_) {
        if (!drawn(id)) continue;
        ++nodes;
        bool any = false, has = false;
        for (const Octant& o : octants) {
            any = any || o.seen;
            has = has || o.fineQuads > 0;
        }
        if (has) ++itemsToday;
        seenNodes += any ? 1 : 0;
        probes += any ? 0 : 1;
        for (const Octant& o : octants) {
            if (o.fineQuads == 0) continue;
            ++octantsWithQuads;
            ++itemsSplit;
            quadsToday += o.fineQuads;
            belowAll += o.below;
            if (!any) {
                belowUnseenNodes += o.below;
                continue;
            }
            ++itemsNew;
            if (o.seen) {
                ++octantsSeen;
                quadsNew += o.fineQuads;
                quadsSeenFine += o.fineQuads;
            } else {
                quadsNew += o.coarseQuads;
                quadsUnseenCoarse += o.coarseQuads;
                quadsUnseenFine += o.fineQuads;
                belowUnseenOctants += o.below;
            }
        }
    }
    // Where the below-surface quads are: by depth, and by octant (one
    // holding the surface, or wholly under it), and buried octants seen.
    std::array<long, kDepthBands> depth{};
    long belowSurfaceOctants = 0, belowBuriedOctants = 0, buried = 0, buriedSeen = 0, belowBuriedSeen = 0;
    for (const auto& [id, octants] : nodes_) {
        if (!drawn(id)) continue;
        for (const Octant& o : octants) {
            if (o.fineQuads == 0) continue;
            for (int b = 0; b < kDepthBands; ++b) depth[static_cast<std::size_t>(b)] += o.depths[static_cast<std::size_t>(b)];
            if (o.buried) {
                ++buried;
                belowBuriedOctants += o.below;
                if (o.seen) ++buriedSeen, belowBuriedSeen += o.below;
            } else {
                belowSurfaceOctants += o.below;
            }
        }
    }
    LOG_INFO(World, "subcube study: below-surface quads by depth: 1-8 %ld, 8-16 %ld, 16-32 %ld, 32-64 %ld, 64+ %ld", depth[0], depth[1],
             depth[2], depth[3], depth[4]);
    LOG_INFO(World, "subcube study: below-surface quads in octants holding the surface %ld, in buried octants %ld; buried octants %ld, "
             "%ld seen by the box test (holding %ld of those quads)",
             belowSurfaceOctants, belowBuriedOctants, buried, buriedSeen, belowBuriedSeen);
    LOG_INFO(World, "subcube study: %ld drawn 3D nodes, %ld seen (some octant), %ld unseen (a probe each)", nodes, seenNodes, probes);
    LOG_INFO(World, "subcube study: octants with quads %ld, seen %ld", octantsWithQuads, octantsSeen);
    LOG_INFO(World, "subcube study: items today %ld, split %ld, estimate %ld (+%ld probes)", itemsToday, itemsSplit, itemsNew, probes);
    LOG_INFO(World, "subcube study: quads today %ld, estimate %ld (seen fine %ld, unseen octants coarse %ld for %ld fine)", quadsToday,
             quadsNew, quadsSeenFine, quadsUnseenCoarse, quadsUnseenFine);
    LOG_INFO(World, "subcube study: quads below the surface %ld (%.1f%%); in unseen octants of seen nodes %ld, in unseen nodes %ld", belowAll,
             quadsToday > 0 ? 100.0 * static_cast<double>(belowAll) / static_cast<double>(quadsToday) : 0.0, belowUnseenOctants,
             belowUnseenNodes);
}

Study::Swap Study::swap(const std::function<bool(TerrainNodeId)>& drawn) {
    Swap out;
    for (auto& [id, octants] : nodes_) {
        if (!drawn(id)) continue;
        bool any = false;
        for (const Octant& o : octants) any = any || o.seen;
        for (Octant& o : octants) {
            if (o.fineQuads == 0 || o.seen) continue;
            if (any && !o.coarse.empty()) out.install.emplace_back(o.item, o.coarse);
            else out.hide.push_back(o.item);
        }
    }
    swapped_ = true;
    return out;
}

}  // namespace subcube
