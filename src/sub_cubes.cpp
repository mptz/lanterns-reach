// A 3D node's sub-cubes (sub_cubes.h).

#include "sub_cubes.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "cartographer/terra_toy.h"
#include "packed_quad.h"

namespace sub_cubes {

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
                const WorldgenMaterial corner = b.at(static_cast<std::uint32_t>(brickCellIndex(2 * x, 2 * y, 2 * z)));
                WorldgenMaterial m = corner;
                // Solid: the corner's column's topmost solid cell in the block
                // (a top's grass, where the corner is the dirt under it; not a
                // neighbouring column's, whose dirt under a higher top would
                // show).
                if (corner != cartographer::kWorldgenAir && !cartographer::terra::isWater(corner)) {
                    const WorldgenMaterial above = b.at(static_cast<std::uint32_t>(brickCellIndex(2 * x, 2 * y, 2 * z + 1)));
                    if (above != cartographer::kWorldgenAir && !cartographer::terra::isWater(above)) m = above;
                }
                cells[brickCellIndex(x, y, z)] = m;
            }
    return cells;
}

std::array<int, kOctants> quadsByOctant(const WorldMesh& m, int half) {
    const std::array<WorldMesh, kOctants> split = splitByOctant(m, half);
    std::array<int, kOctants> out{};
    for (int o = 0; o < kOctants; ++o) {
        const WorldMesh& s = split[static_cast<std::size_t>(o)];
        out[static_cast<std::size_t>(o)] = static_cast<int>(s.quads.size() + s.translucentQuads.size() + s.cutoutQuads.size());
    }
    return out;
}

int octantAt(const cartographer::NodeBox& box, const glm::dvec3& p) {
    const double half = static_cast<double>(std::int64_t{1} << box.log2Size) / 2.0;
    const double mid[3] = {static_cast<double>(box.min.x) + half, static_cast<double>(box.min.y) + half,
                           static_cast<double>(box.min.z) + half};
    return (p.x >= mid[0] ? 1 : 0) + (p.y >= mid[1] ? 2 : 0) + (p.z >= mid[2] ? 4 : 0);
}

void addCaps(WorldMesh& coarse, const Brick<cartographer::WorldgenMaterial>& fine, const std::vector<cartographer::WorldgenMaterial>& coarseCells,
             const std::function<std::uint32_t(cartographer::WorldgenMaterial, int face)>& appearance, const CapNormal& normal) {
    using cartographer::WorldgenMaterial;
    auto solid = [](WorldgenMaterial m) { return m != cartographer::kWorldgenAir && !cartographer::terra::isWater(m); };
    auto coarseAt = [&](int x, int y, int z) { return coarseCells[brickCellIndex(x, y, z)]; };
    auto fineAt = [&](int x, int y, int z) { return fine.at(static_cast<std::uint32_t>(brickCellIndex(x, y, z))); };
    for (int a = 0; a < 3; ++a) {
        const int u = (a + 1) % 3, v = (a + 2) % 3;
        for (int side = 0; side < 2; ++side) {  // 0: the cell below the plane (coarse 15) facing +a; 1: above (16) facing −a
            const int self = side == 0 ? kHalf / 2 - 1 : kHalf / 2, across = side == 0 ? kHalf / 2 : kHalf / 2 - 1;
            const int fineAcross = side == 0 ? kHalf : kHalf - 1;  // the fine layer just across the plane
            const int face = 2 * a + side;  // orient::Face: +x −x +y −y +z −z
            for (int i = 0; i < kHalf; ++i)
                for (int j = 0; j < kHalf; ++j) {
                    int c[3], d[3];
                    c[a] = self, c[u] = i, c[v] = j;
                    d[a] = across, d[u] = i, d[v] = j;
                    const WorldgenMaterial m = coarseAt(c[0], c[1], c[2]);
                    if (!solid(m) || !solid(coarseAt(d[0], d[1], d[2]))) continue;
                    bool open = false;
                    for (int di = 0; di < 2 && !open; ++di)
                        for (int dj = 0; dj < 2 && !open; ++dj) {
                            int f[3];
                            f[a] = fineAcross, f[u] = 2 * i + di, f[v] = 2 * j + dj;
                            open = !solid(fineAt(f[0], f[1], f[2]));
                        }
                    if (!open) continue;
                    quad::Quad q{.cell = {c[0], c[1], c[2]}, .w = 1, .h = 1, .face = static_cast<orient::Face>(face), .appearance = appearance(m, face)};
                    if (normal) quad::setNormalCode(q, normal(glm::ivec3(c[0], c[1], c[2])));
                    coarse.quads.push_back(quad::pack(q));
                }
        }
    }
}

void addFineCaps(WorldMesh& fine, const Brick<cartographer::WorldgenMaterial>& cells, const std::vector<cartographer::WorldgenMaterial>& coarseCells,
                 const std::function<std::uint32_t(cartographer::WorldgenMaterial, int face)>& appearance, const CapNormal& normal) {
    using cartographer::WorldgenMaterial;
    auto solid = [](WorldgenMaterial m) { return m != cartographer::kWorldgenAir && !cartographer::terra::isWater(m); };
    auto fineAt = [&](int x, int y, int z) { return cells.at(static_cast<std::uint32_t>(brickCellIndex(x, y, z))); };
    for (int a = 0; a < 3; ++a) {
        const int u = (a + 1) % 3, v = (a + 2) % 3;
        for (int side = 0; side < 2; ++side) {  // 0: the fine cell below the plane (31) facing +a; 1: above (32) facing −a
            const int self = side == 0 ? kHalf - 1 : kHalf, across = side == 0 ? kHalf : kHalf - 1;
            const int face = 2 * a + side;  // orient::Face: +x −x +y −y +z −z
            for (int i = 0; i < 2 * kHalf; ++i)
                for (int j = 0; j < 2 * kHalf; ++j) {
                    int c[3], d[3];
                    c[a] = self, c[u] = i, c[v] = j;
                    d[a] = across, d[u] = i, d[v] = j;
                    const WorldgenMaterial m = fineAt(c[0], c[1], c[2]);
                    if (!solid(m) || !solid(fineAt(d[0], d[1], d[2]))) continue;  // a face already, or nothing to cap
                    if (solid(coarseCells[brickCellIndex(d[0] / 2, d[1] / 2, d[2] / 2)])) continue;
                    quad::Quad q{.cell = {c[0], c[1], c[2]}, .w = 1, .h = 1, .face = static_cast<orient::Face>(face), .appearance = appearance(m, face)};
                    if (normal) quad::setNormalCode(q, normal(glm::ivec3(c[0], c[1], c[2])));
                    fine.quads.push_back(quad::pack(q));
                }
        }
    }
}

}  // namespace sub_cubes
