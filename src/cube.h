#pragma once
// A unit cube's 24 vertices (4 per face, per-face normals,
// hard edges), unit size, centered on its model origin. Triangles wind
// counter-clockwise seen from outside (right-hand rule gives the outward
// normal) in the z-up right-handed world frame.

#include <array>
#include <cstdint>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

struct Vertex {
    glm::vec3 pos;
    glm::vec3 normal;
    glm::vec2 uv;
};

namespace cube {
inline constexpr std::size_t kVertexCount = 24;

const std::array<Vertex, kVertexCount>& vertices();
}  // namespace cube
