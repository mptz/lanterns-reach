#include "cube.h"

#include <glm/geometric.hpp>

namespace {

struct Face {
    glm::vec3 n;  // outward normal
    glm::vec3 t;  // texture "up" direction on the face; s = t × n so s × t = n
};

// Side faces keep texture-up = world +z; top/bottom use +y (north).
constexpr Face kFaces[6] = {
    {{+1, 0, 0}, {0, 0, 1}},  // east
    {{-1, 0, 0}, {0, 0, 1}},  // west
    {{0, +1, 0}, {0, 0, 1}},  // north
    {{0, -1, 0}, {0, 0, 1}},  // south
    {{0, 0, +1}, {0, 1, 0}},  // top
    {{0, 0, -1}, {0, 1, 0}},  // bottom
};

std::array<Vertex, cube::kVertexCount> buildVertices(glm::vec3 size) {
    std::array<Vertex, cube::kVertexCount> v{};
    constexpr float h = 0.5f;
    // Corners in (s, t) order: (-,-) (+,-) (+,+) (-,+) — CCW about n.
    constexpr float cs[4] = {-1, +1, +1, -1};
    constexpr float ct[4] = {-1, -1, +1, +1};
    for (int f = 0; f < 6; ++f) {
        const glm::vec3 n = kFaces[f].n;
        const glm::vec3 t = kFaces[f].t;
        const glm::vec3 s = glm::cross(t, n);
        const float es = glm::dot(glm::abs(s), size), et = glm::dot(glm::abs(t), size);  // face extents
        for (int c = 0; c < 4; ++c) {
            Vertex& vx = v[static_cast<std::size_t>(f * 4 + c)];
            vx.pos = (n + s * cs[c] + t * ct[c]) * h * size;
            vx.normal = n;
            // Image rows go downward, so texture v runs opposite to t.
            vx.uv = {(cs[c] + 1.0f) * 0.5f * es, (1.0f - (ct[c] + 1.0f) * 0.5f) * et};
        }
    }
    return v;
}

}  // namespace

const std::array<Vertex, cube::kVertexCount>& cube::vertices() {
    static const auto v = buildVertices(glm::vec3(1.0f));
    return v;
}
