#pragma once
// The Surveyor (world/surveyor; versions.md v0.2.12, "Two trees"; owner,
// 2026-12-04): the World's planner, the only part that knows where the
// viewpoint is. It marks out what the trees (terrain_tree.h) should hold,
// as structure only: roots and children added as boxes, nodes merged away,
// from the viewpoint and the tree's metadata alone, with no noise. The tree
// builds what it marks out; the Cartographer knows nothing of viewpoints.
//
// The rules (placeholders where marked):
//   - Column roots: those whose footprint lies within the view radius (2¹⁷)
//     of the viewpoint, horizontally: at most 3×3.
//   - The quadtree, 2D everywhere: a column node splits while its spacing
//     (its size / 64) is more than the spacing allowed at its nearest
//     point, but never finer than the 2D's cap. Within the rungs
//     (render/terrain): 1 unit within realBlocks, 2 within rung2, 4 within
//     the handover; beyond it, the level rule d / K. d is the horizontal
//     distance from the viewpoint to the node's square, so the quadtree
//     depends on the viewpoint alone. (It was the distance to the square at
//     z = 0, owner 2026-11-29; with the cap, that left the 2D under the 3D
//     coarse wherever the ground is high, e.g. 8-unit blocks under a
//     viewpoint on ground at 1,000, which the 3D can't hide piece by piece.
//     Horizontal costs only the capped 2D's detail when flying high.) The
//     cap, with 3D on: the spacing allowed at the 3D region's edge
//     (realBlocks for now, so 2), the finest the 2D is ever seen at, since
//     nearer ground is under the 3D, or seen from at least that far away.
//   - Neighbouring column nodes differ by at most one level (2:1 balance).
//   - The octree, geometric: cube roots of 2^cubeRootLog2 on a fixed grid
//     wherever they meet the sphere of radius realBlocks around the
//     viewpoint; a cube node splits while it meets the sphere, down to
//     chunks. Coarser spheres (the 2- and 4-unit rungs) come later.
//   - A made node that is certain (air, water, solid) gets no children.
//
// Stand-ins (versions.md): one viewpoint until v0.2.14; no hysteresis.

#include <array>
#include <cstdint>
#include <limits>
#include <map>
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
};

// What a plan changed and what it left.
struct PlanStats {
    int tiles = 0;                 // column nodes the 2D plan splits
    int childrenAdded = 0;         // sibling sets added as boxes
    int merges = 0;
    int rootsAdded = 0, rootsRemoved = 0, cubeRootsAdded = 0, cubeRootsRemoved = 0;
    int columnNodes = 0, cubeNodes = 0;
    std::map<int, int> columnLeaves, cubeLeaves;  // by log2 of the size
    double milliseconds = 0;
    std::size_t treeBytes = 0;
};

class Surveyor {
public:
    Surveyor(Terrain& terrain, SurveyorRules rules = {}) : t_(terrain), rules_(rules) {}

    void setViewpoint(const WorldPos& p) { viewpoint_ = p; }
    const WorldPos& viewpoint() const { return viewpoint_; }
    const SurveyorRules& rules() const { return rules_; }

    // Marks out the trees for the viewpoint: roots added and removed,
    // children added as boxes where the rules ask, merged where they no
    // longer do. No requests; the tree builds (Terrain::build).
    PlanStats plan();

    // The rules, for tests and tools.
    double distanceTo2D(std::int64_t x, std::int64_t y, int log2) const;  // to the square, horizontally
    double distanceTo(const cartographer::NodeBox& cube) const;           // to the box
    double allowedSpacing(double distance) const;
    // The 2D's finest spacing (0: none).
    double capSpacing() const;
    // The 2D plan: every column node to split, by (x, y, log2), from the
    // column roots, by distance and the cap, 2:1 balanced.
    struct Tile {
        std::int64_t x, y;
        int log2;
        auto operator<=>(const Tile&) const = default;
    };
    std::vector<Tile> plan2D() const;
    bool wantsSplit2D(std::int64_t x, std::int64_t y, int log2) const;  // by distance and the cap (before balance)
    bool wantsSplit3D(const cartographer::NodeBox& cube) const;         // it meets the sphere, above chunk size
    // The cube roots the sphere meets.
    std::vector<cartographer::NodeBox> cubeRootsWanted() const;

private:
    void markRoots(PlanStats& stats);
    void mark2D(PlanStats& stats);
    void mark3D(PlanStats& stats);

    Terrain& t_;
    SurveyorRules rules_;
    WorldPos viewpoint_;
};
