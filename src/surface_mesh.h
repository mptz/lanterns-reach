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
// A triangle's material is its provoking (first) vertex's.

#include <cstdint>

#include <glm/vec3.hpp>

#include "cartographer/grid.h"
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

// Column nodes with a spacing above this are far surfaces; the rest blocks
// (owner, 2026-12-05: blocks out to the 8-unit rung, 2,048; beyond it the
// column nodes are 1,024 units and up, spacing 16 and up).
inline constexpr std::int64_t kBlockSpacingMax = 8;

// The node's whole grid as a far surface, two triangles a cell (step c: the
// pipeline's check, not the far field's shape): one WorldMesh, its origin at
// the node's minimum corner in x and y and at the lowest height in z
// (floored to a unit), cellLog2 the node's spacing.
WorldMesh meshColumnSurface(const cartographer::NodeBox& box, const cartographer::ColumnTop& top,
                            const WorldgenTranslation& translation, const StateTable& states);
