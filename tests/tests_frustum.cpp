// Tests: view-frustum culling (frustum.h; versions.md v0.2.13 step a).
// Registered through beacon_tests.cpp.

#include "test_support.h"

#include <tuple>

#include "camera.h"
#include "frustum.h"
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

// The gap picks' key (gap_picks.h, v0.2.13 step c): never 0, its pixel and
// kind recovered whatever the random bits, and the random bits rank keys.
void testGapKeys() {
    using namespace gap;
    CHECK(key(0, 0, false, 0) != 0);
    for (const auto& [lx, ly, face] : {std::tuple{0u, 0u, false}, {39u, 39u, true}, {17u, 3u, false}}) {
        const Pick p = unpack(key(lx, ly, face, 0x7FFFFu), 5, 2);
        CHECK(p == (Pick{5 * kGapTile + lx, 2 * kGapTile + ly, face}));
    }
    CHECK(key(39, 39, true, 1) > key(0, 0, false, 0) && key(0, 0, false, 2) > key(39, 39, true, 1));
    CHECK(tilesFor(1280) == 32 && tilesFor(720) == 18 && tilesFor(3840) * tilesFor(2160) <= kGapMaxTiles);
}

}  // namespace

void runFrustumTests() {
    testGapKeys();
    testPlanes();
    testInsideAndOutside();
    testStraddling();
}
