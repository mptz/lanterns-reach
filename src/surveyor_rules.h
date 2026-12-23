#pragma once
// The Surveyor's rules (proposals/surveyor-overhaul.md stage 4c: their own
// header, so the pure half of meshing reads them without the Surveyor).

#include <cstdint>

#include "cartographer/request.h"
#include "far_tolerance.h"

struct SurveyorRules {
    double levelK = 128.0;      // the level rule's d / K (owner, 2026-12-05: 128, a power of two, from world/octave-pyramid's 125 λ)
    // From the handover on, d / levelKFar (octree step 6b; owner,
    // 2026-12-12: the 2D's 8-to-16 step aligned with the 3D's, at the
    // Coarse8 band's fine reach, 1,448 (√2 × 1,024), then the same angular
    // density on out: 16 to 2,896, 32 to 5,793, ...; so 1,448 / 16 = 64√2.
    // Within the handover the cap is kept at handover / levelK; scenarios'
    // terrain.levelKFar).
    double levelKFar = 64.0 * std::numbers::sqrt2;
    far_tolerance::LevelRule levelRule() const { return {levelK, levelKFar, handover}; }
    // The rungs (octree, unified nodes stage 4b; owner, 2026-12-17: one input,
    // exact): the band of cell size c (1, 2, 4, 8, 16 units) reaches
    // rungRadius × c, so 256, 512, 1,024, 2,048, 4,096 at the default, and a
    // node splits within its children's band's fine reach (splitLead). The 3D's
    // own reach is reach3D: cube roots whose centres are within it are wanted.
    // The handover is the 2D's: where its level rule changes, its cap spacing,
    // and the sweep's and frontier probes' reach (1,024, the 4-unit band's edge
    // at the defaults, but set on its own).
    double rungRadius = 256.0;
    double handover = 1024.0;
    double reach3D = 2048.0;
    // The band of cell size 2^cellLog2 (0 to 4): its outer radius.
    double rungBand(int cellLog2) const { return rungRadius * static_cast<double>(std::int64_t{1} << cellLog2); }
    bool threeD = true;         // false: the quadtree alone, uncapped
    // The octree's roots: 1,024 (placeholder). A constant: the plan's radii and
    // leaf details are written for roots of this size (a root of 2^11 or more
    // would get no radius and no detail).
    static constexpr int cubeRootLog2 = 10;
    static_assert(cubeRootLog2 == cartographer::kChunkLog2 + 4, "the rungs and Coarse16 assume roots of 1,024");
    // Hysteresis (v0.2.16 step a): a node that split stays split until the
    // viewpoint is (1 + hysteresis) times the distance it split at: cube
    // nodes at each rung's radius, cube roots at reach3D, column nodes under
    // the level rule (and its early stop). So
    // a viewer moving back and forth across a boundary doesn't swap meshes
    // each time. The plan then depends on what is split, not on the
    // viewpoint alone.
    double hysteresis = 0.125;  // a placeholder, to tune by eye on walk.json
    // Far surfaces' tolerance (far_tolerance.h; v0.2.15 step d), in pixels
    // at the reference screen: where the 2D beyond the 8-unit rung stops
    // splitting, and how far its triangles may stray. Read as nodes are
    // made, so set before the terrain is built (terrain.farPixels).
    double farPixels = 4.0;  // owner, 2026-12-05: as good as 2 to the eye, fullscreen, in half the memory
    // Column nodes with a spacing above this are far surfaces, the rest
    // blocks (far_tolerance.h; terrain.blockSpacingMax): 4, triangles from
    // the handover (owner, 2026-12-05); 8, blocks to the 8-unit rung. Read
    // as nodes are made.
    std::int64_t blockSpacingMax = kBlockSpacingMax;
    // Coarsening (octree step 5b; design/terrain-states.md, "Sub-cubes"). A
    // 3D leaf's band runs from half its rung's radius r to r; beyond
    // fineReach × r/2 from the viewpoint its sub-cubes are coarse, seen or
    // not (owner, 2026-12-12: √2, the band's midpoint in on-screen size;
    // terrain.fineReach). And a fine sub-cube unseen for its timeout goes
    // coarse: coarsenAfter seconds, doubled (to coarsenAfterMax) each time
    // it is seen again within twice its timeout of coarsening.
    double fineReach = std::numbers::sqrt2;
    // Splitting (octree, unified nodes stage 4): a draw-size node (128 to 512)
    // splits when its children's fine meshes are wanted. Its children's coarse
    // meshes equal its own fine ones, so that is within the children's fine reach,
    // fineReach / 2 of its size's radius, plus a lead as a fraction of that
    // (splitLead: the distance the viewer moves while the children are made, so
    // their detail arrives as it is wanted; 12.5% is a placeholder (owner, 2026-12-17), to become the
    // distance moved in a fixed time at the movement mode's top speed). The roots (1,024) aren't
    // drawn, so they keep the whole radius. Never past the node's own radius (a
    // child's detail beyond its band isn't wanted). terrain.splitLead.
    double splitLead = 0.125;
    double coarsenAfter = 4.0, coarsenAfterMax = 60.0;
    // The background sweep (octree step 6d; owner, 2026-12-12): rays a frame
    // from the viewpoint, out to the handover (terrain.sweepRays; 0: none).
    int sweepRays = 4;
    // The share of the main thread's time the sweep's requests may use (a
    // request's time is charged to a credit that accrues at this share of
    // each frame; octree step 6d: a node is 20 to 180 ms of the Cartographer
    // on the frame thread until it works off it; terrain.sweepBuildShare).
    double sweepBuildShare = 0.1;
};
