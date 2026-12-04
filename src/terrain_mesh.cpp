// A column node drawn as blocks (terrain_mesh.h).

#include "terrain_mesh.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <map>
#include <tuple>

#include "cartographer/terra_toy.h"
#include "fatal.h"
#include "packed_quad.h"

using cartographer::ColumnTop;
using cartographer::Grid;
using cartographer::NodeBox;
using cartographer::WorldgenMaterial;

namespace {

constexpr int kCells = 64;     // a tile's columns per axis (its grid's interior)
constexpr int kApron = cartographer::kApronSamples;
constexpr int kSkirtCells = 2;  // how far below a boundary neighbour's top a side reaches

// A face before it is cut into slabs: its cell (z absolute, in cells), its
// extents along the face's bit and row axes, and its appearance.
struct Face {
    glm::ivec3 cell;
    int w = 1, h = 1;
    orient::Face face = orient::PosZ;
    std::uint32_t appearance = 0;
    bool translucent = false;
};


}  // namespace

std::vector<WorldMesh> meshColumnNode(const NodeBox& box, const ColumnTop& top, const WorldgenTranslation& translation,
                                      const StateTable& states, ColumnMeshOptions options, ColumnMeshStats* stats) {
    const Grid& g = top.top;
    FATAL_UNLESS(g.size()[0] == kCells + 1 + 2 * kApron && g.size()[1] == kCells + 1 + 2 * kApron,
                 "meshing a column node whose grid isn't a node's");
    const std::int64_t s = g.spacing();
    FATAL_UNLESS(std::has_single_bit(static_cast<std::uint64_t>(s)), "a column node's spacing isn't a power of two");
    const int cellLog2 = std::countr_zero(static_cast<std::uint64_t>(s));
    const int n = g.size()[0];
    // Heights in cells of the node's spacing: the top face of sample (i, j)
    // is at cells(i, j) · s.
    auto cells = [&](int i, int j) { return static_cast<std::int64_t>(std::llround(static_cast<double>(g.at(i, j)) / static_cast<double>(s))); };
    auto at = [&](const std::vector<WorldgenMaterial>& v, int i, int j) { return v[static_cast<std::size_t>(i + n * j)]; };

    // Pieces (ColumnMeshOptions::cutCells): which piece a cell's row or
    // column is in; faces never cross one.
    const int cut = options.cutCells > 0 && options.cutCells < kCells ? options.cutCells : kCells;
    auto region = [&](int c) { return c / cut; };
    std::vector<Face> faces;
    ColumnMeshStats st;
    // Greedy rectangles over a 64² grid of (key, value): rows of equal
    // values first, then rows of equal runs; a key of 0 is no face.
    auto greedy = [&](const std::vector<std::int64_t>& level, const std::vector<std::uint32_t>& app,
                      const std::vector<char>& present, bool translucent, std::size_t& count) {
        std::vector<char> done(kCells * kCells, 0);
        for (int j = 0; j < kCells; ++j)
            for (int i = 0; i < kCells; ++i) {
                const auto k = static_cast<std::size_t>(i + kCells * j);
                if (done[k] || !present[k]) continue;
                auto same = [&](int x, int y) {
                    const auto q = static_cast<std::size_t>(x + kCells * y);
                    return !done[q] && present[q] && level[q] == level[k] && app[q] == app[k] && region(x) == region(i) &&
                           region(y) == region(j);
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
                faces.push_back({{i, j, static_cast<int>(level[k] - 1)}, w, hh, orient::PosZ, app[k], translucent});
                ++count;
            }
    };
    // Top faces, merged where level and alike; water over them, merged too
    // (sea level is a whole number of cells: 0).
    std::vector<std::int64_t> h(kCells * kCells), wl(kCells * kCells);
    std::vector<std::uint32_t> topApp(kCells * kCells), waterApp(kCells * kCells);
    std::vector<char> all(kCells * kCells, 1), wet(kCells * kCells, 0);
    const std::uint32_t water = states.appearance(translation.state(cartographer::terra::kWater), orient::PosZ);
    for (int j = 0; j < kCells; ++j)
        for (int i = 0; i < kCells; ++i) {
            const auto k = static_cast<std::size_t>(i + kCells * j);
            h[k] = cells(i + kApron, j + kApron);
            topApp[k] = states.appearance(translation.state(at(top.material, i + kApron, j + kApron)), orient::PosZ);
            wl[k] = static_cast<std::int64_t>(std::llround(static_cast<double>(top.water.at(i + kApron, j + kApron)) / static_cast<double>(s)));
            wet[k] = wl[k] > h[k] ? 1 : 0;
            waterApp[k] = water;
        }
    greedy(h, topApp, all, false, st.topQuads);
    greedy(wl, waterApp, wet, true, st.waterQuads);
    // Sides: down to each lower neighbour (a skirt deeper at the tile's edge).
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
                std::int64_t below = cells(si + d.dx, sj + d.dy);
                const bool edge = i + d.dx < 0 || i + d.dx >= kCells || j + d.dy < 0 || j + d.dy >= kCells;
                if (below >= mine) continue;
                if (edge && options.skirts) below -= kSkirtCells;
                // The top cell's side shows the top material's side; below
                // it, the material beneath.
                const StateId topState = translation.state(at(top.material, si, sj));
                const StateId under = translation.state(at(top.beneath, si, sj));
                faces.push_back({{i, j, static_cast<int>(mine - 1)}, 1, 1, d.face, states.appearance(topState, d.face), false});
                if (mine - 1 > below)
                    faces.push_back({{i, j, static_cast<int>(below)}, 1, static_cast<int>(mine - 1 - below), d.face,
                                     states.appearance(under, d.face), false});
                (edge ? st.skirtQuads : st.sideQuads) += 1;
            }
        }
    // Cut into slabs of 64 cells (and pieces, if asked).
    std::map<std::tuple<int, int, std::int64_t>, WorldMesh> slabs;
    auto emit = [&](const Face& f, int z, int height) {
        const std::int64_t slab = floorDiv(z, kCells);
        const int rx = region(f.cell.x), ry = region(f.cell.y);
        WorldMesh& m = slabs[{ry, rx, slab}];
        if (m.quads.empty() && m.translucentQuads.empty()) {
            m.origin = {static_cast<double>(box.min.x + static_cast<std::int64_t>(rx * cut) * s),
                        static_cast<double>(box.min.y + static_cast<std::int64_t>(ry * cut) * s), static_cast<double>(slab * kCells * s)};
            m.cellLog2 = cellLog2;
        }
        quad::Quad q;
        q.cell = {f.cell.x - rx * cut, f.cell.y - ry * cut, static_cast<int>(z - slab * kCells)};
        q.w = f.w;
        q.h = height;
        q.face = f.face;
        q.appearance = f.appearance;
        (f.translucent ? m.translucentQuads : m.quads).push_back(quad::pack(q));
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
    st.slabs = out.size();
    if (stats) *stats = st;
    return out;
}
