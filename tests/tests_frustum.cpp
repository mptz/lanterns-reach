// Tests: view-frustum culling (frustum.h; versions.md v0.2.13 step a).
// Registered through beacon_tests.cpp.

#include "test_support.h"

#include <tuple>

#include "camera.h"
#include "frustum.h"
#include "chunk_walk.h"
#include "gap_picks.h"

namespace {

// The renderer's frustum: the camera at the origin looking along +x (yaw 0,
// pitch 0), 16:9. Horizontally the frustum reaches about 1.22 units across
// per unit ahead, vertically about 0.68.
Frustum testFrustum() {
    Camera c;
    return frustumOf(Camera::projection(Camera::kFovY, 16.0f / 9.0f, Camera::kNear) * c.view());
}

bool outside(const Frustum& f, glm::vec3 lo, glm::vec3 hi) { return outsideFrustum(f, lo, hi); }

void testPlanes() {
    // Four sides and the near plane; the infinite far plane is dropped.
    CHECK(testFrustum().count == 5);
}

void testInsideAndOutside() {
    const Frustum f = testFrustum();
    CHECK(!outside(f, {100, -5, -5}, {110, 5, 5}));        // ahead
    CHECK(outside(f, {-110, -5, -5}, {-100, 5, 5}));       // behind
    CHECK(outside(f, {10, 100, -5}, {20, 110, 5}));        // beside (left, +y)
    CHECK(outside(f, {10, -110, -5}, {20, -100, 5}));      // beside (right)
    CHECK(outside(f, {100, -5, 200}, {110, 5, 210}));      // above
    CHECK(outside(f, {100, -5, -210}, {110, 5, -200}));    // below
    CHECK(!outside(f, {1e5f, -32, -32}, {1e5f + 64, 32, 32}));  // far: no far plane
}

void testStraddling() {
    const Frustum f = testFrustum();
    // Across each side plane: partly in view, so drawn.
    CHECK(!outside(f, {100, 0, -5}, {110, 300, 5}));
    CHECK(!outside(f, {100, -300, -5}, {110, 0, 5}));
    CHECK(!outside(f, {100, -5, 0}, {110, 5, 300}));
    CHECK(!outside(f, {100, -5, -300}, {110, 5, 0}));
    // Across the near plane, the camera inside the box.
    CHECK(!outside(f, {-1, -1, -1}, {1, 1, 1}));
    // Behind the near plane only by less than its distance: still out.
    CHECK(outside(f, {-1, -1, -1}, {0.04f, 1, 1}));
    // A 64-unit chunk just past the left edge at 100 ahead (its near side
    // at y = 1.3 × its far x), and one just inside.
    CHECK(outside(f, {100, 213, -32}, {164, 277, 32}));
    CHECK(!outside(f, {100, 190, -32}, {164, 254, 32}));
}

// The gap picks' key (gap_picks.h, v0.2.13 steps c, d): never 0, its pixel
// and kind recovered whatever the random bits and scramble, and the random
// bits rank keys.
void testGapKeys() {
    using namespace gap;
    const std::uint32_t tw = tileWidth(1280), th = tileHeight(720);
    CHECK(tw == 160 && th == 120 && tileWidth(3840) * tileHeight(2160) <= kIndexMask + 1);
    CHECK(key(0, 0, tw, false, 0, 0) != 0);
    for (const std::uint32_t seed : {1u, 77u, 123456u})
        for (const auto& [lx, ly, face] : {std::tuple{0u, 0u, false}, {159u, 119u, true}, {17u, 3u, false}}) {
            const std::uint32_t sc = scramble(seed);
            const Pick p = unpack(key(lx, ly, tw, face, 0xFFFu, sc), 13, tw, th, sc);  // tile 13: column 5, row 1
            CHECK(p == (Pick{5 * tw + lx, 1 * th + ly, face}));
        }
    CHECK(key(159, 119, tw, true, 1, 0) > key(0, 0, tw, false, 0, 0) && key(0, 0, tw, false, 2, 0) > key(159, 119, tw, true, 1, 0));
}

// The ray walk (chunk_walk.h): through made and air chunks to the first
// unmade one; stopped by solid and by its reach.
void testChunkWalk() {
    // A row of chunks along +x from the origin's: made, air, unmade, ...
    auto row = [](std::initializer_list<ChunkState> states) {
        std::vector<ChunkState> v(states);
        return [v](const ChunkMin& c) {
            if (c.y != 0 || c.z != 0 || c.x < 0 || c.x / 64 >= static_cast<std::int64_t>(v.size())) return ChunkState::Outside;
            return v[static_cast<std::size_t>(c.x / 64)];
        };
    };
    using S = ChunkState;
    const WorldPos from{10, 20, 30};
    const glm::dvec3 east{1, 0, 0};
    CHECK(walkToUnmade(from, east, 256, row({S::Made, S::Air, S::Unmade, S::Unmade})) == (ChunkMin{128, 0, 0}));
    CHECK(walkToUnmade(from, east, 256, row({S::Unmade})) == (ChunkMin{0, 0, 0}));     // the camera's own chunk
    CHECK(!walkToUnmade(from, east, 256, row({S::Made, S::Solid, S::Unmade})));        // solid hides what's behind
    CHECK(!walkToUnmade(from, east, 100, row({S::Made, S::Air, S::Unmade})));          // 128 is past its reach
    CHECK(!walkToUnmade(from, glm::dvec3{-1, 0, 0}, 256, row({S::Made, S::Unmade})));  // the other way: outside
    // Where it ends, and whether the ray was empty up to there (v0.2.15:
    // a solid node seen through made and air cells is revealed).
    const auto solid = walkRay(from, east, 256, row({S::Made, S::Air, S::Solid}));
    CHECK(solid && solid->state == S::Solid && solid->clear && solid->at == (ChunkMin{128, 0, 0}));
    const auto hidden = walkRay(from, east, 256, row({S::Made, S::Outside, S::Solid}));
    CHECK(hidden && hidden->state == S::Solid && !hidden->clear);  // not known empty through the unmarked cell
    const auto inside = walkRay(from, east, 256, row({S::Solid}));
    CHECK(inside && inside->state == S::Solid && !inside->clear);  // the camera's own node: not seen from outside
    // Diagonally down: every chunk the ray crosses, in order.
    std::vector<ChunkMin> seen;
    (void)walkToUnmade(WorldPos{1, 1, 127}, glm::dvec3{1, 1, -1}, 200, [&](const ChunkMin& c) {
        seen.push_back(c);
        return ChunkState::Made;
    });
    CHECK(seen.size() >= 4 && seen[0] == (ChunkMin{0, 0, 64}));
    for (std::size_t i = 1; i < seen.size(); ++i) {
        const std::int64_t steps = std::abs(seen[i].x - seen[i - 1].x) + std::abs(seen[i].y - seen[i - 1].y) + std::abs(seen[i].z - seen[i - 1].z);
        CHECK(steps == 64);  // face neighbours: no chunk skipped
    }
}

}  // namespace

void runFrustumTests() {
    testGapKeys();
    testChunkWalk();
    testPlanes();
    testInsideAndOutside();
    testStraddling();
}
