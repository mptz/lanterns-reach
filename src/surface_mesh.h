#pragma once
// A far surface (versions.md v0.2.15 step c; render/terrain, "Far: a
// simplified surface"): a column node beyond the 8-unit rung drawn as
// triangles over its grid instead of blocks. Its mesh is three arrays,
// pulled by the vertex shaders through buffer device addresses (no vertex
// attributes; shaders/surface.glsl mirrors this file, which defines the bits):
//   - appearances: the top-face appearance id (state_table.h) of each
//     material the mesh uses, 32 bits each; a vertex names one by its index;
//   - vertices, 8 bytes each:
//       bits  0–6   x, the grid column (0–64), in cells of the node's spacing
//       bits  7–13  y, the grid row (0–64)
//       bits 14–21  material: an index into the mesh's appearances
//       bits 32–47  height in eighths of a unit above the mesh origin's z
//       bits 48–55  the normal, octahedral x (0–255 over [−1, 1])
//       bits 56–63  the normal, octahedral y
//   - 16-bit indices into the vertices, three a triangle, counter-clockwise
//     from above; drawn indexed (the pool buffer bound as the index buffer).
// A triangle's material (for the G-buffer's material id and surface
// constants) is its provoking (first) vertex's; its colour is interpolated
// between its corners' block colours.

#include <cstdint>

#include <glm/vec3.hpp>

#include "cartographer/grid.h"
#include "far_tolerance.h"
#include "state_table.h"
#include "world_query.h"
#include "worldgen_translation.h"

namespace surface {

inline constexpr int kHeightFractionBits = 3;  // eighths of a unit
inline constexpr double kHeightStep = 1.0 / (1 << kHeightFractionBits);
inline constexpr std::uint32_t kMaxHeight = 0xFFFFu;
inline constexpr std::uint32_t kMaxMaterials = 256;

struct Vertex {
    int x = 0, y = 0;            // grid column and row, 0–64
    std::uint32_t material = 0;  // index into the mesh's appearances
    std::uint32_t height = 0;    // eighths of a unit above the origin
    std::uint32_t nx = 128, ny = 128;  // octahedral normal, 8 bits each
    constexpr bool operator==(const Vertex&) const = default;
};

constexpr std::uint64_t pack(const Vertex& v) {
    using U = std::uint64_t;
    return U(v.x & 127) | U(v.y & 127) << 7 | U(v.material & 255u) << 14 | U(v.height & 0xFFFFu) << 32 |
           U(v.nx & 255u) << 48 | U(v.ny & 255u) << 56;
}

constexpr Vertex unpack(std::uint64_t w) {
    Vertex v;
    v.x = static_cast<int>(w & 127);
    v.y = static_cast<int>((w >> 7) & 127);
    v.material = static_cast<std::uint32_t>((w >> 14) & 255);
    v.height = static_cast<std::uint32_t>((w >> 32) & 0xFFFF);
    v.nx = static_cast<std::uint32_t>((w >> 48) & 255);
    v.ny = static_cast<std::uint32_t>((w >> 56) & 255);
    return v;
}

// The octahedral encoding (shaders/common.glsl octEncode) at 8 bits a
// component, and its decoding.
void encodeNormal(const glm::dvec3& n, std::uint32_t& x, std::uint32_t& y);
glm::dvec3 decodeNormal(std::uint32_t x, std::uint32_t y);

}  // namespace surface


// The node's grid as a far surface by right-triangle bisection (versions.md
// v0.2.15 step d; RTIN): from the two triangles halving the square, a
// triangle is split at its long edge's midpoint while the grid strays from
// it by more than `tolerance` (units) at any sample it covers, down to two
// triangles a cell. Materials don't split triangles (twice the triangles
// at the far field, releases.md): a vertex keeps its sample's, and the
// colour is interpolated between a triangle's corners. Where one triangle splits, so does the one
// across its long edge, so the node has no cracks within it (its edges
// meet its neighbours' as they fall: owner, 2026-12-05). A negative
// tolerance meshes the whole grid (step c). One WorldMesh, its origin at
// the node's minimum corner in x and y and at the lowest height its
// vertices use in z (floored to a unit), cellLog2 the node's spacing; only
// the vertices its triangles use, each with the grid's normal there.
//
// Skirts (octree tuning, the 2D's gaps; owner, 2026-12-12): a node meshes
// its border on its own, so the polylines of two neighbours' shared border
// disagree (different vertices kept, and the finer side's samples between
// the coarser side's), and where one is higher a slit opens between them,
// through which a ray from the low side passes under the high edge and out
// to the sky. With `skirts`, each border vertex gets a copy lowered by the
// edge's depth (same x, y, material and normal) and the strip between them is
// a flap hanging from the edge, outward-facing, covering the slit. The
// depth is the larger of kSkirtTolerances times the tolerance and
// kSkirtRise times the edge's steepest step between neighbouring samples
// (the undersampling a coarser neighbour's polyline can't know: measured at
// five places, `beacon_tests --assess-cracks`), at least kMinSkirt units.
// Meshes still depend on the node alone.
inline constexpr double kSkirtTolerances = 2.0, kSkirtRise = 2.0, kMinSkirt = 1.0;
WorldMesh meshColumnSurface(const cartographer::NodeBox& box, const cartographer::ColumnTop& top,
                            const WorldgenTranslation& translation, const StateTable& states, double tolerance, bool skirts = false);
