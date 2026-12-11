#pragma once
// View-frustum culling (versions.md v0.2.13 step a; owner, 2026-12-04): the
// frustum's planes from a view-projection matrix, and a box test against
// them. Since v0.2.16 c3 the draw list's compute pass tests the items with
// these planes (shaders/draw_list.comp, the same test); on the CPU only the
// wireframe's lines are culled. Vulkan clip space (−w ≤ x, y ≤ w, 0 ≤ z ≤ w);
// with reverse-Z and an infinite far plane (camera.cpp) the z ≥ 0 plane
// has no normal and is dropped, leaving the side planes and the near one.
// Camera-relative, in f32, like everything drawn.

#include <array>

#include <glm/geometric.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

struct Frustum {
    std::array<glm::vec4, 6> planes{};  // xyz·p + w ≥ 0 inside
    int count = 0;
};

// The planes of `clip` (clip = viewProjection), each a row combination
// (Gribb and Hartmann), the degenerate ones dropped.
inline Frustum frustumOf(const glm::mat4& clip) {
    const glm::vec4 rx{clip[0][0], clip[1][0], clip[2][0], clip[3][0]};
    const glm::vec4 ry{clip[0][1], clip[1][1], clip[2][1], clip[3][1]};
    const glm::vec4 rz{clip[0][2], clip[1][2], clip[2][2], clip[3][2]};
    const glm::vec4 rw{clip[0][3], clip[1][3], clip[2][3], clip[3][3]};
    Frustum f;
    for (const glm::vec4& p : {rw + rx, rw - rx, rw + ry, rw - ry, rz, rw - rz}) {
        const float n = glm::length(glm::vec3(p));
        if (n < 1e-6f) continue;  // the infinite far plane
        f.planes[static_cast<std::size_t>(f.count++)] = p / n;
    }
    return f;
}

// True if the box [lo, hi] lies wholly outside some plane, so nothing in it
// can be seen. Conservative: a box near a corner of the frustum may pass
// though it is outside (it is drawn, not lost).
inline bool outsideFrustum(const Frustum& f, const glm::vec3& lo, const glm::vec3& hi) {
    for (int i = 0; i < f.count; ++i) {
        const glm::vec4& p = f.planes[static_cast<std::size_t>(i)];
        // The box corner furthest along the plane's normal.
        const glm::vec3 far{p.x >= 0.0f ? hi.x : lo.x, p.y >= 0.0f ? hi.y : lo.y, p.z >= 0.0f ? hi.z : lo.z};
        if (glm::dot(glm::vec3(p), far) + p.w < 0.0f) return true;
    }
    return false;
}
