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

}  // namespace sub_cubes
