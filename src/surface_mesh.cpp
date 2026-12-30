// A column node as a far surface (surface_mesh.h).

#include "surface_mesh.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <map>

#include "fatal.h"

using cartographer::ColumnTop;
using cartographer::NodeBox;
using cartographer::WorldgenMaterial;

namespace surface {

void encodeNormal(const glm::dvec3& n, std::uint32_t& x, std::uint32_t& y) {
    const double l1 = std::abs(n.x) + std::abs(n.y) + std::abs(n.z);
    double ex = n.x / l1, ey = n.y / l1;
    if (n.z < 0.0) {
        const double fx = (1.0 - std::abs(ey)) * (ex >= 0.0 ? 1.0 : -1.0);
        const double fy = (1.0 - std::abs(ex)) * (ey >= 0.0 ? 1.0 : -1.0);
        ex = fx;
        ey = fy;
    }
    auto q = [](double e) { return static_cast<std::uint32_t>(std::clamp(std::lround((e * 0.5 + 0.5) * 255.0), 0L, 255L)); };
    x = q(ex);
    y = q(ey);
}

glm::dvec3 decodeNormal(std::uint32_t x, std::uint32_t y) {
    const double ex = static_cast<double>(x) / 255.0 * 2.0 - 1.0, ey = static_cast<double>(y) / 255.0 * 2.0 - 1.0;
    glm::dvec3 n(ex, ey, 1.0 - std::abs(ex) - std::abs(ey));
    const double t = std::clamp(-n.z, 0.0, 1.0);
    n.x -= t * (n.x >= 0.0 ? 1.0 : -1.0);
    n.y -= t * (n.y >= 0.0 ? 1.0 : -1.0);
    return n / std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
}

}  // namespace surface

namespace {

constexpr int kCells = cartographer::kGridSamples;  // 64
constexpr int kSide = kCells + 1;                  // samples a side
constexpr int kLevels = 13;                        // two root triangles down to two a cell

// A triangle of the bisection by its corners in grid samples: a and b end
// its long edge, c is its right angle.
struct Tri {
    int ax, ay, bx, by, cx, cy;
    int mid() const { return (ax + bx) / 2 + kSide * ((ay + by) / 2); }  // its long edge's midpoint
    // Its two halves, each with its long edge on a leg of this one.
    Tri left() const { return {cx, cy, ax, ay, (ax + bx) / 2, (ay + by) / 2}; }
    Tri right() const { return {bx, by, cx, cy, (ax + bx) / 2, (ay + by) / 2}; }
};
constexpr Tri kRoots[2] = {{0, 0, kCells, kCells, kCells, 0}, {kCells, kCells, 0, 0, 0, kCells}};

}  // namespace

WorldMesh meshColumnSurface(const NodeBox& box, const ColumnTop& top, const WorldgenTranslation& translation,
                            const StateTable& states, double tolerance, bool skirts) {
    constexpr int kApron = cartographer::kApron2D;  // its grids are 2D
    const int n = top.top.size()[0];
    FATAL_UNLESS(n == kCells + 1 + 2 * kApron && top.top.size()[1] == n && top.surface.size() == static_cast<std::size_t>(n * n) &&
                     top.slopeX.size() == top.surface.size() && top.slopeY.size() == top.surface.size(),
                 "a far surface from a grid that isn't a node's (or without its slopes)");
    const std::int64_t s = top.top.spacing();
    FATAL_UNLESS(std::has_single_bit(static_cast<std::uint64_t>(s)), "a column node's spacing isn't a power of two");
    auto sample = [&](int i, int j) { return static_cast<std::size_t>(i + kApron + n * (j + kApron)); };
    auto z = [&](int i, int j) { return static_cast<double>(top.surface[sample(i, j)]); };
    auto material = [&](int i, int j) { return top.material[sample(i, j)]; };

    // Each midpoint's error, finest level first: the most the grid strays
    // from either triangle whose long edge it halves, at any sample the
    // triangle covers (an exact bound, not the classic estimate from the
    // midpoint alone), and at least its halves' midpoints' errors (so a
    // triangle splits wherever its halves would).
    std::vector<double> error(static_cast<std::size_t>(kSide * kSide), 0.0);
    if (tolerance >= 0.0) {
        std::vector<std::vector<Tri>> levels(kLevels);
        levels[0] = {kRoots[0], kRoots[1]};
        for (int l = 1; l < kLevels; ++l) {
            levels[static_cast<std::size_t>(l)].reserve(2 * levels[static_cast<std::size_t>(l - 1)].size());
            for (const Tri& t : levels[static_cast<std::size_t>(l - 1)]) {
                levels[static_cast<std::size_t>(l)].push_back(t.left());
                levels[static_cast<std::size_t>(l)].push_back(t.right());
            }
        }
        for (int l = kLevels - 2; l >= 0; --l)  // the finest level's long edges have no midpoint sample
            for (const Tri& t : levels[static_cast<std::size_t>(l)]) {
                const double za = z(t.ax, t.ay), zb = z(t.bx, t.by), zc = z(t.cx, t.cy);
                // Twice the signed area, and each sample's barycentric weights
                // by edge functions (integers: exact).
                const int area = (t.bx - t.ax) * (t.cy - t.ay) - (t.by - t.ay) * (t.cx - t.ax);
                double e = 0.0;
                const int x0 = std::min({t.ax, t.bx, t.cx}), x1 = std::max({t.ax, t.bx, t.cx});
                const int y0 = std::min({t.ay, t.by, t.cy}), y1 = std::max({t.ay, t.by, t.cy});
                for (int y = y0; y <= y1; ++y)
                    for (int x = x0; x <= x1; ++x) {
                        const int wa = (t.bx - x) * (t.cy - y) - (t.by - y) * (t.cx - x);
                        const int wb = (t.cx - x) * (t.ay - y) - (t.cy - y) * (t.ax - x);
                        const int wc = area - wa - wb;
                        if (area > 0 ? (wa < 0 || wb < 0 || wc < 0) : (wa > 0 || wb > 0 || wc > 0)) continue;  // outside
                        const double plane = (wa * za + wb * zb + wc * zc) / area;
                        e = std::max(e, std::abs(z(x, y) - plane));
                    }
                double& m = error[static_cast<std::size_t>(t.mid())];
                m = std::max(m, e);
                if (l + 1 < kLevels - 1) m = std::max({m, error[static_cast<std::size_t>(t.left().mid())], error[static_cast<std::size_t>(t.right().mid())]});
            }
    }
    // The triangles: split while a midpoint's error is over the tolerance
    // (or always, for a negative tolerance), down to two a cell.
    std::vector<Tri> leaves;
    auto split = [&](const Tri& t, int level, auto&& self) -> void {
        if (level < kLevels - 1 && (tolerance < 0.0 || error[static_cast<std::size_t>(t.mid())] > tolerance)) {
            self(t.left(), level + 1, self);
            self(t.right(), level + 1, self);
        } else {
            leaves.push_back(t);
        }
    };
    for (const Tri& r : kRoots) split(r, 0, split);

    // The vertices the triangles use, in grid order.
    std::vector<int> index(static_cast<std::size_t>(kSide * kSide), -1);
    for (const Tri& t : leaves)
        for (int k : {t.ax + kSide * t.ay, t.bx + kSide * t.by, t.cx + kSide * t.cy}) index[static_cast<std::size_t>(k)] = 0;
    double lo = std::numeric_limits<double>::infinity(), hi = -lo;
    int used = 0;
    for (int k = 0; k < kSide * kSide; ++k)
        if (index[static_cast<std::size_t>(k)] == 0) {
            index[static_cast<std::size_t>(k)] = used++;
            lo = std::min(lo, z(k % kSide, k / kSide));
            hi = std::max(hi, z(k % kSide, k / kSide));
        }
    // The skirts (surface_mesh.h): per edge (x = 0, x = 64, y = 0, y = 64),
    // its used vertices in order along it, and its depth.
    struct Edge {
        std::vector<int> along;  // the used vertices' positions along the edge (0–64), ascending
        double depth = 0.0;
    };
    Edge edges[4];
    if (skirts) {
        for (int e = 0; e < 4; ++e) {
            auto at = [&](int t) { return e < 2 ? std::pair{e == 0 ? 0 : kCells, t} : std::pair{t, e == 2 ? 0 : kCells}; };
            double rise = 0.0;
            for (int t = 0; t <= kCells; ++t) {
                const auto [i, j] = at(t);
                if (index[static_cast<std::size_t>(i + kSide * j)] >= 0) edges[e].along.push_back(t);
                if (t < kCells) rise = std::max(rise, std::abs(z(at(t + 1).first, at(t + 1).second) - z(i, j)));
            }
            edges[e].depth = std::max({kSkirtTolerances * std::max(tolerance, 0.0), kSkirtRise * rise, kMinSkirt});
            for (int t : edges[e].along) lo = std::min(lo, z(at(t).first, at(t).second) - edges[e].depth);
        }
    }
    // Heights in 16 bits above the base: a span past what they hold (rare:
    // the declared range is twice it) keeps the top and clamps the lowest
    // up (clamp, never fail, on rare extremes).
    const double maxSpan = surface::kMaxHeight * surface::kHeightStep;
    const double base = std::max(std::floor(lo), std::ceil(hi - maxSpan));

    WorldMesh m;
    m.origin = {static_cast<double>(box.min.x), static_cast<double>(box.min.y), base};
    m.cellLog2 = std::countr_zero(static_cast<std::uint64_t>(s));
    std::map<WorldgenMaterial, std::uint32_t> materials;  // to its index in the appearances
    m.surfaceVertices.reserve(static_cast<std::size_t>(used) + (skirts ? 4 * kSide : 0));
    for (int k = 0; k < kSide * kSide; ++k) {
        if (index[static_cast<std::size_t>(k)] < 0) continue;
        const int i = k % kSide, j = k / kSide;
        const WorldgenMaterial mat = material(i, j);
        auto [it, added] = materials.try_emplace(mat, static_cast<std::uint32_t>(m.surfaceAppearances.size()));
        if (added) {
            FATAL_UNLESS(m.surfaceAppearances.size() < surface::kMaxMaterials, "a far surface with more materials than a byte names");
            m.surfaceAppearances.push_back(states.appearance(translation.state(mat), orient::PosZ));
        }
        // The smooth normal: the drawn surface's slope there, from worldgen
        // (ColumnTop::slopeX; central differences, the apron holding the edge
        // samples' neighbours).
        const glm::dvec3 normal(-static_cast<double>(top.slopeX[sample(i, j)]), -static_cast<double>(top.slopeY[sample(i, j)]), 1.0);
        surface::Vertex v{.x = i, .y = j, .material = it->second,
                          .height = static_cast<std::uint32_t>(
                              std::clamp(std::lround((z(i, j) - base) / surface::kHeightStep), 0L, static_cast<long>(surface::kMaxHeight)))};
        surface::encodeNormal(normal, v.nx, v.ny);
        m.surfaceVertices.push_back(surface::pack(v));
    }
    // A skirt's vertices: each border vertex's copy, lowered by its edge's
    // depth (its height clamped to the base, so a span past 16 bits keeps the
    // top and shortens the skirt), edge by edge, in order along it.
    std::vector<int> skirtAt[4];  // each edge's skirt vertices, as indices
    if (skirts)
        for (int e = 0; e < 4; ++e)
            for (int t : edges[e].along) {
                const int i = e < 2 ? (e == 0 ? 0 : kCells) : t, j = e < 2 ? t : (e == 2 ? 0 : kCells);
                surface::Vertex v = surface::unpack(m.surfaceVertices[static_cast<std::size_t>(index[static_cast<std::size_t>(i + kSide * j)])]);
                v.height = static_cast<std::uint32_t>(
                    std::clamp(std::lround((z(i, j) - edges[e].depth - base) / surface::kHeightStep), 0L, static_cast<long>(surface::kMaxHeight)));
                skirtAt[e].push_back(static_cast<int>(m.surfaceVertices.size()));
                m.surfaceVertices.push_back(surface::pack(v));
            }
    // Counter-clockwise from above, led by the right angle (its material
    // the triangle's in the G-buffer's material id; the colour is
    // interpolated between the corners').
    m.surfaceIndices.reserve(3 * leaves.size() + (skirts ? 6 * 4 * kCells : 0));
    for (const Tri& t : leaves) {
        const bool ccw = (t.bx - t.ax) * (t.cy - t.ay) - (t.by - t.ay) * (t.cx - t.ax) > 0;
        const int a = t.ax + kSide * t.ay, b = t.bx + kSide * t.by, c = t.cx + kSide * t.cy;
        for (int k : {c, ccw ? a : b, ccw ? b : a}) m.surfaceIndices.push_back(static_cast<std::uint16_t>(index[static_cast<std::size_t>(k)]));
    }
    // The flaps: between consecutive border vertices p, q (ascending along
    // the edge) and their lowered copies p', q', facing out: counter-clockwise
    // seen from outside the node, which along the west and north edges is
    // (p, q, p') and (q, q', p'), along the east and south edges (p, p', q)
    // and (q, p', q').
    if (skirts)
        for (int e = 0; e < 4; ++e)
            for (std::size_t k = 0; k + 1 < edges[e].along.size(); ++k) {
                auto topOf = [&](int t) {
                    const int i = e < 2 ? (e == 0 ? 0 : kCells) : t, j = e < 2 ? t : (e == 2 ? 0 : kCells);
                    return static_cast<std::uint16_t>(index[static_cast<std::size_t>(i + kSide * j)]);
                };
                const std::uint16_t p = topOf(edges[e].along[k]), q = topOf(edges[e].along[k + 1]);
                const auto pl = static_cast<std::uint16_t>(skirtAt[e][k]), ql = static_cast<std::uint16_t>(skirtAt[e][k + 1]);
                const bool westOrNorth = e == 0 || e == 3;
                const std::array<std::array<std::uint16_t, 3>, 2> tris = {{westOrNorth ? std::array<std::uint16_t, 3>{p, q, pl} : std::array<std::uint16_t, 3>{p, pl, q},
                                                                           westOrNorth ? std::array<std::uint16_t, 3>{q, ql, pl} : std::array<std::uint16_t, 3>{q, pl, ql}}};
                for (const auto& tri : tris) m.surfaceIndices.insert(m.surfaceIndices.end(), tri.begin(), tri.end());
            }
    return m;
}
