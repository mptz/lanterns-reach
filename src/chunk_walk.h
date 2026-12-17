#pragma once
// A view ray's walk through the 64-unit cell grid (versions.md v0.2.13 step
// d; Amanatides and Woo): from the camera, cell by cell, within `reach`,
// each cell judged by the caller (v0.2.16 b7: the tree's, Terrain::
// firstAlong, from what its plan wants at the cell; callers pass the ray,
// not cells):
//   - Clear: passed, the ray known to be empty there;
//   - Unclear: passed, but nothing known there (the ray isn't clear after);
//   - Want: the walk ends there, a cell to make;
//   - Solid: the walk ends there, a certain solid cell (clear, if the
//     ray was clear up to it and it isn't the camera's own: from inside a
//     node its faces don't show);
//   - Blocked: the walk ends there, the ray stopped by a made node's
//     geometry (Terrain::firstVisibleAlong, the sweep's).

#include <cmath>
#include <cstdint>
#include <optional>

#include <glm/vec3.hpp>

#include "coords.h"

struct ChunkMin {
    std::int64_t x = 0, y = 0, z = 0;  // a cell's minimum corner (multiples of 64)
    constexpr bool operator==(const ChunkMin&) const = default;
};

enum class CellPass : std::uint8_t { Clear, Unclear, Want, Solid, Blocked };

// Where a walk ended: the first cell wanted, or a certain solid one.
struct WalkEnd {
    ChunkMin at;
    CellPass state = CellPass::Want;  // Want, Solid or Blocked
    bool clear = true;
};

// `pass` maps a cell's minimum corner to its CellPass. `dir` need not be a
// unit vector.
template <class State>
std::optional<WalkEnd> walkRay(const WorldPos& from, const glm::dvec3& dir, double reach, State&& pass) {
    constexpr double kSize = 64.0;
    const double len = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    if (len <= 0.0) return std::nullopt;
    const glm::dvec3 d = dir / len;
    glm::dvec3 cell{std::floor(from.x / kSize), std::floor(from.y / kSize), std::floor(from.z / kSize)};
    glm::dvec3 step, tMax, tDelta;
    for (int a = 0; a < 3; ++a) {
        const double o = a == 0 ? from.x : a == 1 ? from.y : from.z;
        if (d[a] > 0.0) {
            step[a] = 1;
            tMax[a] = ((cell[a] + 1) * kSize - o) / d[a];
            tDelta[a] = kSize / d[a];
        } else if (d[a] < 0.0) {
            step[a] = -1;
            tMax[a] = (cell[a] * kSize - o) / d[a];
            tDelta[a] = -kSize / d[a];
        } else {
            step[a] = 0;
            tMax[a] = tDelta[a] = INFINITY;
        }
    }
    double t = 0.0;
    bool clear = true;
    while (t <= reach) {
        const ChunkMin c{static_cast<std::int64_t>(cell.x) * 64, static_cast<std::int64_t>(cell.y) * 64,
                         static_cast<std::int64_t>(cell.z) * 64};
        switch (pass(c)) {
            case CellPass::Want: return WalkEnd{c, CellPass::Want, clear};
            case CellPass::Solid: return WalkEnd{c, CellPass::Solid, clear && t > 0.0};  // not the camera's own
            case CellPass::Blocked: return WalkEnd{c, CellPass::Blocked, clear};
            case CellPass::Unclear: clear = false; break;
            case CellPass::Clear: break;
        }
        const int a = tMax.x < tMax.y ? (tMax.x < tMax.z ? 0 : 2) : (tMax.y < tMax.z ? 1 : 2);
        t = tMax[a];
        cell[a] += step[a];
        tMax[a] += tDelta[a];
    }
    return std::nullopt;
}

// The first cell wanted on the ray, if nothing solid comes first.
template <class State>
std::optional<ChunkMin> walkToWanted(const WorldPos& from, const glm::dvec3& dir, double reach, State&& pass) {
    const std::optional<WalkEnd> e = walkRay(from, dir, reach, pass);
    if (!e || e->state != CellPass::Want) return std::nullopt;
    return e->at;
}
