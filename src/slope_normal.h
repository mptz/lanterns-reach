#pragma once
// Slope normals for coarse blocks (versions.md v0.2.15 step d2; owner,
// 2026-12-05): in a mesh coarser than 1 unit, an opaque or cutout quad's
// bits 33–40 (packed_quad.h; side and corner bits at full detail) hold a
// low-resolution normal of the terrain's slope, so the G-buffer pass can
// blend a distant face's lighting normal from its axis toward the slope
// (shaders/gbuffer_body.glsl mirrors the decoding).
//
// The code, 8 bits: 0 none; else x in bits 4–7 and y in bits 0–3, each
// 1–15, the octahedral coordinates (shaders/common.glsl octEncode) as
// (v − 8) / 7, so 8 is exactly 0 and straight up is exact.

#include <cstdint>
#include <vector>

#include <glm/vec3.hpp>

#include "brick.h"
#include "state_table.h"

namespace slope {

inline constexpr std::uint32_t kNone = 0;

// The code of a direction (any length but zero; zero gives kNone).
std::uint32_t encode(const glm::dvec3& n);
// The unit direction of a code (not kNone).
glm::dvec3 decode(std::uint32_t code);

// The average of codes, for a merged face: faces merge whatever their
// normals, and the quad carries its cells' mean (owner, 2026-12-05). kNone
// codes are skipped; all kNone (or a zero sum) gives kNone.
class Average {
public:
    void add(std::uint32_t code);
    std::uint32_t code() const { return encode(sum_); }

private:
    glm::dvec3 sum_{0.0};
};

// The cells' smoothed slope: per cell of the Brick (by brickCellIndex), the
// code of the normal of its filled cells' occupancy (every state but air),
// averaged over a box kRadius cells each way (clamped to the Brick: its
// neighbours aren't known); kNone for empty cells and cells with no empty
// neighbour (no face to light).
inline constexpr int kRadius = 3;
std::vector<std::uint8_t> ofBrick(const PaletteBrick<StateId>& brick, const StateTable& states);

}  // namespace slope
