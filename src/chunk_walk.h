#pragma once
// The CPU's walk of a picked view ray through the chunk grid (versions.md
// v0.2.13 step d): from the camera, chunk by chunk (64 units; Amanatides
// and Woo), to the first chunk the tree could make, within `reach`. A
// picked pixel saw nothing there (a gap) or a chunk's boundary face, whose
// unmade neighbour the ray crosses before the face; either way the first
// unmade chunk on the ray is the one to make.
//   - Made chunks and chunks under a certain air or water node are passed
//     (the ray saw nothing in them); a certain solid node stops the walk
//     (nothing behind it to see); so does leaving `reach`. A gap's ray that
//     reaches a solid node through made and air cells alone saw it, though
//     nothing draws it: the view reveals it (Terrain::reveal).
//   - Outside the octree (not marked out) is passed too.
//   - Leaves of any rung (v0.2.14 step c): every 64-unit cell lies wholly in
//     one drawable leaf or certain node, so `state` may answer for the
//     leaf at the cell's centre; the walk still steps cell by cell.

#include <cmath>
#include <cstdint>
#include <optional>

#include <glm/vec3.hpp>

#include "coords.h"
#include "terrain_tree.h"

struct ChunkMin {
    std::int64_t x = 0, y = 0, z = 0;  // a chunk's minimum corner (multiples of 64)
    constexpr bool operator==(const ChunkMin&) const = default;
};

// Where a walk ended: the first unmade chunk, or a certain solid node's.
// `clear`: every cell before it was made or certain air (none outside the
// octree), so the ray is known to be empty up to it; never for the
// camera's own cell (from inside a node its faces don't show).
struct WalkEnd {
    ChunkMin at;
    ChunkState state = ChunkState::Unmade;  // Unmade or Solid
    bool clear = true;
};

// `state` maps a chunk's minimum corner to its ChunkState. `dir` need not be
// a unit vector.
template <class State>
std::optional<WalkEnd> walkRay(const WorldPos& from, const glm::dvec3& dir, double reach, State&& state) {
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
        switch (state(c)) {
            case ChunkState::Unmade: return WalkEnd{c, ChunkState::Unmade, clear};
            case ChunkState::Solid: return WalkEnd{c, ChunkState::Solid, clear && t > 0.0};  // not the camera's own
            case ChunkState::Outside: clear = false; break;
            default: break;
        }
        const int a = tMax.x < tMax.y ? (tMax.x < tMax.z ? 0 : 2) : (tMax.y < tMax.z ? 1 : 2);
        t = tMax[a];
        cell[a] += step[a];
        tMax[a] += tDelta[a];
    }
    return std::nullopt;
}

// The first unmade chunk on the ray, if nothing solid comes first.
template <class State>
std::optional<ChunkMin> walkToUnmade(const WorldPos& from, const glm::dvec3& dir, double reach, State&& state) {
    const std::optional<WalkEnd> e = walkRay(from, dir, reach, state);
    if (!e || e->state != ChunkState::Unmade) return std::nullopt;
    return e->at;
}
