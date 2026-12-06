// A column node as a far surface (surface_mesh.h).

#include "surface_mesh.h"

#include <algorithm>
#include <bit>
#include <cmath>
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

WorldMesh meshColumnSurface(const NodeBox& box, const ColumnTop& top, const WorldgenTranslation& translation,
                            const StateTable& states) {
    constexpr int kCells = cartographer::kGridSamples;  // 64
    constexpr int kApron = cartographer::kApronSamples;
    constexpr int kSide = kCells + 1;  // vertices a side
    const int n = top.top.size()[0];
    FATAL_UNLESS(n == kCells + 1 + 2 * kApron && top.top.size()[1] == n && top.surface.size() == static_cast<std::size_t>(n * n),
                 "a far surface from a grid that isn't a node's");
    const std::int64_t s = top.top.spacing();
    FATAL_UNLESS(std::has_single_bit(static_cast<std::uint64_t>(s)), "a column node's spacing isn't a power of two");
    auto z = [&](int i, int j) { return static_cast<double>(top.surface[static_cast<std::size_t>(i + n * j)]); };

    double lo = z(kApron, kApron), hi = lo;
    for (int j = 0; j < kSide; ++j)
        for (int i = 0; i < kSide; ++i) {
            lo = std::min(lo, z(i + kApron, j + kApron));
            hi = std::max(hi, z(i + kApron, j + kApron));
        }
    const double base = std::floor(lo);
    FATAL_UNLESS((hi - base) / surface::kHeightStep <= surface::kMaxHeight, "a far surface's heights span more than 16 bits hold");

    WorldMesh m;
    m.origin = {static_cast<double>(box.min.x), static_cast<double>(box.min.y), base};
    m.cellLog2 = std::countr_zero(static_cast<std::uint64_t>(s));
    m.extentZ = static_cast<float>(hi - base) + 1.0f;
    std::map<WorldgenMaterial, std::uint32_t> materials;  // to its index in the appearances
    m.surfaceVertices.reserve(kSide * kSide);
    const double twoS = 2.0 * static_cast<double>(s);
    for (int j = 0; j < kSide; ++j)
        for (int i = 0; i < kSide; ++i) {
            const int si = i + kApron, sj = j + kApron;
            const WorldgenMaterial mat = top.material[static_cast<std::size_t>(si + n * sj)];
            auto [it, added] = materials.try_emplace(mat, static_cast<std::uint32_t>(m.surfaceAppearances.size()));
            if (added) {
                FATAL_UNLESS(m.surfaceAppearances.size() < surface::kMaxMaterials, "a far surface with more materials than a byte names");
                m.surfaceAppearances.push_back(states.appearance(translation.state(mat), orient::PosZ));
            }
            // The smooth normal by central differences (the apron holds the
            // neighbours of the edge samples).
            const glm::dvec3 normal(-(z(si + 1, sj) - z(si - 1, sj)) / twoS, -(z(si, sj + 1) - z(si, sj - 1)) / twoS, 1.0);
            surface::Vertex v{.x = i, .y = j, .material = it->second,
                              .height = static_cast<std::uint32_t>(std::lround((z(si, sj) - base) / surface::kHeightStep))};
            surface::encodeNormal(normal, v.nx, v.ny);
            m.surfaceVertices.push_back(surface::pack(v));
        }
    // Two triangles a cell, counter-clockwise from above, each led by the
    // cell's minimum corner (its material).
    m.surfaceIndices.reserve(std::size_t{6} * kCells * kCells);
    for (int j = 0; j < kCells; ++j)
        for (int i = 0; i < kCells; ++i) {
            const auto a = static_cast<std::uint16_t>(i + kSide * j);
            const auto b = static_cast<std::uint16_t>(a + 1), c = static_cast<std::uint16_t>(a + 1 + kSide),
                       d = static_cast<std::uint16_t>(a + kSide);
            for (std::uint16_t k : {a, b, c, a, c, d}) m.surfaceIndices.push_back(k);
        }
    return m;
}
