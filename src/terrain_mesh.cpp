// A column node drawn as blocks (terrain_mesh.h).

#include "terrain_mesh.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <map>

#include "cartographer/terra_toy.h"
#include "fatal.h"
#include "packed_quad.h"
#include "slope_normal.h"

using cartographer::ColumnTop;
using cartographer::Grid;
using cartographer::NodeBox;
using cartographer::WorldgenMaterial;

namespace {

constexpr int kCells = 64;     // a tile's columns per axis (its grid's interior)
constexpr int kApron = cartographer::kApron2D;  // its grids are 2D
constexpr int kSkirtCells = 2;  // how far below a boundary neighbour's top an edge side reaches

// A face before it is cut into slabs: its cell (z absolute, in cells), its
// extents along the face's bit and row axes, and its appearance.
struct Face {
    glm::ivec3 cell;
    int w = 1, h = 1;
    orient::Face face = orient::PosZ;
    std::uint32_t appearance = 0;
    std::uint32_t normal = 0;  // a coarse mesh's slope normal code (slope_normal.h)
};


}  // namespace

std::vector<WorldMesh> meshColumnNode(const NodeBox& box, const ColumnTop& top, const WorldgenTranslation& translation,
                                      const StateTable& states) {
    const Grid& g = top.top;
    FATAL_UNLESS(g.size()[0] == kCells + 1 + 2 * kApron && g.size()[1] == kCells + 1 + 2 * kApron,
                 "meshing a column node whose grid isn't a node's");
    FATAL_UNLESS(top.beneath.size() == g.values().size() * static_cast<std::size_t>(cartographer::kBeneathRuns),
                 "meshing a column node without its side runs");
    const std::int64_t s = g.spacing();
    FATAL_UNLESS(std::has_single_bit(static_cast<std::uint64_t>(s)), "a column node's spacing isn't a power of two");
    const int cellLog2 = std::countr_zero(static_cast<std::uint64_t>(s));
    const int n = g.size()[0];
    // Heights in cells of the node's spacing: the top face of sample (i, j)
    // is at cells(i, j) · s.
    auto cells = [&](int i, int j) { return static_cast<std::int64_t>(std::llround(static_cast<double>(g.at(i, j)) / static_cast<double>(s))); };
    auto at = [&](const std::vector<WorldgenMaterial>& v, int i, int j) { return v[static_cast<std::size_t>(i + n * j)]; };

    std::vector<Face> faces;
    // Greedy rectangles over a 64² grid of (key, value): rows of equal
    // values first, then rows of equal runs; a key of 0 is no face.
    auto greedy = [&](const std::vector<std::int64_t>& level, const std::vector<std::uint32_t>& app) {
        std::vector<char> done(kCells * kCells, 0);
        for (int j = 0; j < kCells; ++j)
            for (int i = 0; i < kCells; ++i) {
                const auto k = static_cast<std::size_t>(i + kCells * j);
                if (done[k]) continue;
                auto same = [&](int x, int y) {
                    const auto q = static_cast<std::size_t>(x + kCells * y);
                    return !done[q] && level[q] == level[k] && app[q] == app[k];
                };
                int w = 1;
                while (i + w < kCells && same(i + w, j)) ++w;
                int hh = 1;
                while (j + hh < kCells) {
                    bool row = true;
                    for (int x = i; x < i + w && row; ++x) row = same(x, j + hh);
                    if (!row) break;
                    ++hh;
                }
                for (int y = j; y < j + hh; ++y)
                    for (int x = i; x < i + w; ++x) done[static_cast<std::size_t>(x + kCells * y)] = 1;
                faces.push_back({{i, j, static_cast<int>(level[k] - 1)}, w, hh, orient::PosZ, app[k]});
            }
    };
    // Top faces, merged where level and alike (the sea's too: opaque water
    // at sea level, a whole number of cells: 0).
    // A coarse mesh's slope normal per column (v0.2.15 step d2): the drawn
    // surface's slope from worldgen (ColumnTop::slopeX, v0.2.42 b), as the
    // far surfaces' normals.
    const bool slopes = quad::slopeNormals(cellLog2);
    std::vector<std::uint32_t> normal(kCells * kCells, slope::kNone);
    if (slopes) {
        FATAL_UNLESS(top.slopeX.size() == static_cast<std::size_t>(n * n) && top.slopeY.size() == top.slopeX.size(),
                     "a coarse column mesh from a top without its slopes");
        for (int j = 0; j < kCells; ++j)
            for (int i = 0; i < kCells; ++i) {
                const auto k = static_cast<std::size_t>(i + kApron + n * (j + kApron));
                normal[static_cast<std::size_t>(i + kCells * j)] =
                    slope::encode({-static_cast<double>(top.slopeX[k]), -static_cast<double>(top.slopeY[k]), 1.0});
            }
    }
    std::vector<std::int64_t> h(kCells * kCells);
    std::vector<std::uint32_t> topApp(kCells * kCells);
    for (int j = 0; j < kCells; ++j)
        for (int i = 0; i < kCells; ++i) {
            const auto k = static_cast<std::size_t>(i + kCells * j);
            h[k] = cells(i + kApron, j + kApron);
            topApp[k] = states.appearance(translation.state(at(top.material, i + kApron, j + kApron)), orient::PosZ);
        }
    greedy(h, topApp);
    // A merged top's normal is its columns' average: normals never split a
    // merge.
    if (slopes)
        for (Face& f : faces) {
            slope::Average mean;
            for (int y = f.cell.y; y < f.cell.y + f.h; ++y)
                for (int x = f.cell.x; x < f.cell.x + f.w; ++x) mean.add(normal[static_cast<std::size_t>(x + kCells * y)]);
            f.normal = mean.code();
        }
    // Sides: down to each lower neighbour; at the tile's edge, a skirt
    // reaching kSkirtCells further down.
    struct Dir {
        int dx, dy;
        orient::Face face;
    };
    static constexpr Dir kDirs[] = {{1, 0, orient::PosX}, {-1, 0, orient::NegX}, {0, 1, orient::PosY}, {0, -1, orient::NegY}};
    for (int j = 0; j < kCells; ++j)
        for (int i = 0; i < kCells; ++i) {
            const int si = i + kApron, sj = j + kApron;
            const std::int64_t mine = cells(si, sj);
            for (const Dir& d : kDirs) {
                const bool edge = i + d.dx < 0 || i + d.dx >= kCells || j + d.dy < 0 || j + d.dy >= kCells;
                const std::int64_t below = cells(si + d.dx, sj + d.dy) - (edge ? kSkirtCells : 0);
                if (below >= mine) continue;
                // The top cell's side shows the top material's side; below
                // it, the side runs down to the neighbour's top (v0.2.42 g1:
                // the layers' profile; cell k below the top cell is at
                // mine − 1 − k).
                const StateId topState = translation.state(at(top.material, si, sj));
                const std::uint32_t nc = normal[static_cast<std::size_t>(i + kCells * j)];
                faces.push_back({{i, j, static_cast<int>(mine - 1)}, 1, 1, d.face, states.appearance(topState, d.face), nc});
                const std::int64_t deepest = mine - 1 - below;  // cells below the top cell to draw
                std::int64_t from = 1;
                const auto runs = static_cast<std::size_t>(si + n * sj) * static_cast<std::size_t>(cartographer::kBeneathRuns);
                for (int r = 0; r < cartographer::kBeneathRuns && from <= deepest; ++r) {
                    const cartographer::SideRun& run = top.beneath[runs + static_cast<std::size_t>(r)];
                    const std::int64_t to = std::min<std::int64_t>(run.end, deepest);
                    if (to < from) continue;
                    const StateId under = translation.state(run.material);
                    faces.push_back({{i, j, static_cast<int>(mine - 1 - to)}, 1, static_cast<int>(to - from + 1), d.face,
                                     states.appearance(under, d.face), nc});
                    from = to + 1;
                }
            }
        }
    // Cut into slabs of 64 cells.
    std::map<std::int64_t, WorldMesh> slabs;
    auto emit = [&](const Face& f, int z, int height) {
        const std::int64_t slab = floorDiv(z, kCells);
        WorldMesh& m = slabs[slab];
        if (m.quads.empty()) {
            m.origin = {static_cast<double>(box.min.x), static_cast<double>(box.min.y), static_cast<double>(slab * kCells * s)};
            m.cellLog2 = cellLog2;
        }
        quad::Quad q;
        q.cell = {f.cell.x, f.cell.y, static_cast<int>(z - slab * kCells)};
        q.w = f.w;
        q.h = height;
        q.face = f.face;
        q.appearance = f.appearance;
        quad::setNormalCode(q, f.normal);
        m.quads.push_back(quad::pack(q));
    };
    for (const Face& f : faces) {
        if (f.face == orient::PosZ || f.face == orient::NegZ) {
            emit(f, f.cell.z, f.h);
            continue;
        }
        // A side spans cells z .. z + h − 1 along its row axis: cut at slab
        // boundaries.
        int z = f.cell.z, left = f.h;
        while (left > 0) {
            const std::int64_t slabEnd = (floorDiv(z, kCells) + 1) * kCells;
            const int part = static_cast<int>(std::min<std::int64_t>(left, slabEnd - z));
            emit(f, z, part);
            z += part;
            left -= part;
        }
    }
    std::vector<WorldMesh> out;
    for (auto& [k, m] : slabs) out.push_back(std::move(m));
    return out;
}
