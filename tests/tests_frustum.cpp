// Tests: view-frustum culling (frustum.h; versions.md v0.2.13 step a).
// Registered through beacon_tests.cpp.

#include <cstdio>
#include <cmath>
#include <algorithm>
#include "test_support.h"

#include <tuple>

#include "camera.h"
#include "frustum.h"
#include "chunk_walk.h"
#include "gap_picks.h"

#include <glm/common.hpp>

// The depth pyramid's footprints, as the shaders compute them.
namespace hiz_footprint {
using namespace glm;
#include "hiz_footprint.glsl"
}  // namespace hiz_footprint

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
    // The seen samples' keys (octree step 6a): the pixel, the item and the
    // view distance recovered (the distance to about 0.1%, from the near
    // plane to past the view radius); the random bits on top rank keys
    // whatever the distance. Built as shaders/lighting.frag builds them.
    auto sampleKey = [&](std::uint32_t r, double z, std::uint32_t idx, std::uint32_t item) {
        const double u = (std::log2(z) - kSampleDepthLog2Lo) / (kSampleDepthLog2Hi - kSampleDepthLog2Lo) * kSampleDepthMax;
        const auto q = static_cast<std::uint64_t>(std::clamp(std::round(u), 0.0, static_cast<double>(kSampleDepthMax)));
        return (std::uint64_t{r} << kSampleRandomShift) | (q << kSampleDepthShift) | (std::uint64_t{idx} << 16) | item;
    };
    bool distances = true, ranked = true;
    double worst = 0.0;
    for (const double z : {0.05, 1.0, 37.5, 1448.0, 2048.0, 131072.0}) {
        const std::uint32_t sc = scramble(77u), local = (3u * tw + 5u) ^ sc;
        const Sample s = unpackSample(sampleKey(0xABCDu, z, local, 42u), 13, tw, th, sc);
        distances = distances && s.x == 5 * tw + 5 && s.y == th + 3 && s.item == 42u;
        worst = std::max(worst, std::abs(s.distance / z - 1.0));
        ranked = ranked && sampleKey(2u, 0.05, 0u, 1u) > sampleKey(1u, z, kIndexMask, 0xFFFFu);
    }
    CHECK(distances && ranked && worst < 0.0006);
    std::printf("  gap keys: the seen samples' distance within %.3f%% from 0.05 to 131,072 units\n", 100.0 * worst);
}

// The ray walk (chunk_walk.h): through clear cells to the first wanted one;
// stopped by solid and by its reach.
void testChunkWalk() {
    // A row of cells along +x from the origin's: clear, clear, wanted, ...
    auto row = [](std::initializer_list<CellPass> passes) {
        std::vector<CellPass> v(passes);
        return [v](const ChunkMin& c) {
            if (c.y != 0 || c.z != 0 || c.x < 0 || c.x / 64 >= static_cast<std::int64_t>(v.size())) return CellPass::Unclear;
            return v[static_cast<std::size_t>(c.x / 64)];
        };
    };
    using S = CellPass;
    const WorldPos from{10, 20, 30};
    const glm::dvec3 east{1, 0, 0};
    CHECK(walkToWanted(from, east, 256, row({S::Clear, S::Clear, S::Want, S::Want})) == (ChunkMin{128, 0, 0}));
    CHECK(walkToWanted(from, east, 256, row({S::Want})) == (ChunkMin{0, 0, 0}));      // the camera's own cell
    CHECK(!walkToWanted(from, east, 256, row({S::Clear, S::Solid, S::Want})));        // solid hides what's behind
    CHECK(!walkToWanted(from, east, 100, row({S::Clear, S::Clear, S::Want})));        // 128 is past its reach
    CHECK(!walkToWanted(from, glm::dvec3{-1, 0, 0}, 256, row({S::Clear, S::Want})));  // the other way: nothing known
    // Where it ends, and whether the ray was empty up to there (v0.2.15:
    // a solid node seen through clear cells is revealed).
    const auto solid = walkRay(from, east, 256, row({S::Clear, S::Clear, S::Solid}));
    CHECK(solid && solid->state == S::Solid && solid->clear && solid->at == (ChunkMin{128, 0, 0}));
    const auto hidden = walkRay(from, east, 256, row({S::Clear, S::Unclear, S::Solid}));
    CHECK(hidden && hidden->state == S::Solid && !hidden->clear);  // not known empty through the unclear cell
    const auto inside = walkRay(from, east, 256, row({S::Solid}));
    CHECK(inside && inside->state == S::Solid && !inside->clear);  // the camera's own node: not seen from outside
    // Diagonally down: every cell the ray crosses, in order.
    std::vector<ChunkMin> seen;
    (void)walkToWanted(WorldPos{1, 1, 127}, glm::dvec3{1, 1, -1}, 200, [&](const ChunkMin& c) {
        seen.push_back(c);
        return CellPass::Clear;
    });
    CHECK(seen.size() >= 4 && seen[0] == (ChunkMin{0, 0, 64}));
    for (std::size_t i = 1; i < seen.size(); ++i) {
        const std::int64_t steps = std::abs(seen[i].x - seen[i - 1].x) + std::abs(seen[i].y - seen[i - 1].y) + std::abs(seen[i].z - seen[i - 1].z);
        CHECK(steps == 64);  // face neighbours: no chunk skipped
    }
}

}  // namespace

// The depth pyramid's footprints (hiz_footprint.glsl; v0.2.16 c4, owner,
// 2026-12-11: unpadded, any ratio at level 0), over every pair of sizes the
// pyramid makes and other ratios: each footprint within the level below and
// not empty, every texel below covered, and a texel below always under a
// texel above whose footprint holds it, monotonically (the occlusion test's
// rectangles).
void testHiZFootprints() {
    using namespace hiz_footprint;
    int bad = 0;
    for (int S = 1; S <= 700; ++S) {
        for (const int D : {S, std::max(1, S / 2), std::max(1, (2 * S) / 3), std::max(1, S / 3), std::max(1, S / 5), 1}) {
            std::vector<int> covered(static_cast<std::size_t>(S), 0);
            for (int i = 0; i < D; ++i) {
                const int first = hizFirst(i, S, D), last = hizLast(i, S, D);
                if (first < 0 || last >= S || first > last) ++bad;
                for (int p = std::max(first, 0); p <= std::min(last, S - 1); ++p) covered[static_cast<std::size_t>(p)] = 1;
            }
            int previous = 0;
            for (int p = 0; p < S; ++p) {
                if (!covered[static_cast<std::size_t>(p)]) ++bad;
                const int above = hizAbove(p, S, D);
                if (above < previous || above >= D || hizFirst(above, S, D) > p || hizLast(above, S, D) < p) ++bad;
                previous = above;
            }
        }
    }
    CHECK(bad == 0);
    // The sizes at 1280×720 (gbuffer.cpp): level 0 640×360 reads 2×2 pixels;
    // 5 → 2 (an odd size) reads 3.
    CHECK(hizFirst(0, 1280, 640) == 0 && hizLast(0, 1280, 640) == 1 && hizLast(639, 1280, 640) == 1279);
    CHECK(hizFirst(1, 5, 2) == 2 && hizLast(1, 5, 2) == 4 && hizLast(0, 5, 2) == 2);
}

void runFrustumTests() {
    testHiZFootprints();
    testGapKeys();
    testChunkWalk();
    testPlanes();
    testInsideAndOutside();
    testStraddling();
}
