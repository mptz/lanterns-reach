#pragma once
// The Surveyor (world/surveyor; versions.md v0.2.12, "Two trees"; owner,
// 2026-12-04): the World's planner, the only part that knows where the
// viewpoint is. It marks out what the trees (terrain_tree.h) should hold,
// as structure only: roots and children added as boxes, nodes merged away,
// from the viewpoint and the tree's metadata alone, with no noise. The tree
// builds what it marks out; the Cartographer knows nothing of viewpoints.
//
// The rules (placeholders where marked):
//   - Distance, for column nodes: from the viewpoint to the node's square
//     at z = 0 (owner, 2026-11-29 and 2026-12-04), so the quadtree depends
//     on the viewpoint alone, never on generated heights. Ground far above
//     z = 0 gets coarser 2D than its true distance asks (accepted).
//   - Column roots: those nearer than the view radius (2¹⁷): at most 3×3,
//     none at all from more than 2¹⁷ up. Column nodes beyond the radius
//     are not drawn (TerrainView), so the far edge is round.
//   - The quadtree, 2D everywhere: a column node splits while its spacing
//     (its size / 64) is more than the spacing allowed at its nearest
//     point, but never finer than the 2D's cap. Within the rungs
//     (render/terrain): 1 unit within realBlocks, 2 within rung2, 4 within
//     the handover; beyond it, the level rule d / K. The cap, with 3D on:
//     the spacing allowed at the handover (about 8: 512-unit nodes), the
//     edge of the 3D region once coarse 3D reaches it. Until then, the 2D
//     between realBlocks and the handover is coarser than its rungs
//     (owner, 2026-12-04).
//   - Neighbouring column nodes differ by at most one level (2:1 balance).
//   - The octree, geometric: cube roots of 2^cubeRootLog2 on a fixed grid
//     wherever they meet the sphere of radius realBlocks around the
//     viewpoint; a cube node splits while it meets the sphere, down to
//     chunks. Coarser spheres (the 2- and 4-unit rungs) come later.
//   - A made node that is certain (air, water, solid) gets no children.
//   - Intent, not teardown (owner, 2026-12-04): each cube node's intended
//     detail (TerrainNode::detail) is Full while it meets the sphere (kept
//     to realBlocks + retireMargin), else None; a node no longer wanted is
//     merged at once only if no chunk under it is made, else marked None
//     (retiring) for the tree to release once nothing under it is drawn.
//     Coming back into range restores Full with nothing remade.
//   - Eager (owner, 2026-12-04: what must be loaded as soon as possible is
//     the Surveyor's to say): the 3×3×3 chunks around the viewpoint's,
//     recomputed each plan; the tree makes them first and never releases
//     them.
//
// Stand-ins (versions.md): one viewpoint until v0.2.14; no hysteresis.

#include <cstdint>
#include <vector>

#include "coords.h"
#include "terrain_tree.h"

struct SurveyorRules {
    double levelK = 125.0;      // the level rule's d / K (placeholder, world/octave-pyramid's 125 λ)
    double realBlocks = 256.0;  // render/terrain's rungs (placeholders); also the 3D sphere's radius for now
    double rung2 = 512.0;
    double handover = 1024.0;
    bool threeD = true;         // false: the quadtree alone, uncapped
    int cubeRootLog2 = 10;      // the octree's roots: 1,024 (placeholder)
    // Hysteresis: a cube node with Full detail keeps it until this much past
    // realBlocks (owner, 2026-12-04: 0 for now, tuned in v0.2.16).
    double retireMargin = 0.0;
};

// What a plan changed.
struct PlanStats {
    int childrenAdded = 0;  // sibling sets added as boxes
    int merges = 0;
    int rootsAdded = 0, rootsRemoved = 0;  // column roots
    double milliseconds = 0;
};

class Surveyor {
public:
    Surveyor(Terrain& terrain, SurveyorRules rules = {}) : t_(terrain), rules_(rules) {}
    const SurveyorRules& rules() const { return rules_; }

    void setViewpoint(const WorldPos& p) { viewpoint_ = p; }

    // Marks out the trees for the viewpoint: roots added and removed,
    // children added as boxes where the rules ask, merged where they no
    // longer do. No requests; the tree builds (Terrain::build).
    PlanStats plan();

    // The 2D's finest spacing (0: none).
    double capSpacing() const;
    // Whether a column node is within the view radius (its square at z = 0
    // nearer than 2¹⁷): beyond it, nothing is drawn.
    bool inView2D(const cartographer::NodeBox& column) const;
    // For tests: the distance to a cube's box; whether a column node wants
    // to split by distance and the cap (before balance).
    double distanceTo(const cartographer::NodeBox& cube) const;
    bool wantsSplit2D(std::int64_t x, std::int64_t y, int log2) const;

private:
    // A column node by (x, y, log2).
    struct Tile {
        std::int64_t x, y;
        int log2;
        auto operator<=>(const Tile&) const = default;
    };
    double distanceTo2D(std::int64_t x, std::int64_t y, int log2) const;  // to the square at z = 0
    double allowedSpacing(double distance) const;
    // The 2D plan: every column node to split, from the column roots, by
    // distance and the cap, 2:1 balanced.
    std::vector<Tile> plan2D() const;
    std::vector<cartographer::NodeBox> cubeRootsWanted() const;  // the cube roots the sphere meets
    // The cube roots wanted (cubeRootsWanted, over wanted column roots).
    std::vector<cartographer::NodeBox> markRoots(PlanStats& stats);
    // The octree's intent: detail and eager on every node, children added
    // where wanted, merged or marked retiring where not.
    void markCubes(const std::vector<cartographer::NodeBox>& wantedRoots, PlanStats& stats);
    // Splits from `roots` down where `wanted`, merges where not (a certain
    // node is never wanted).
    template <class Wanted>
    void mark(const std::vector<TerrainNodeId>& roots, Wanted wanted, PlanStats& stats);

    Terrain& t_;
    SurveyorRules rules_;
    WorldPos viewpoint_;
};
