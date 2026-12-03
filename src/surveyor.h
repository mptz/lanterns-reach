#pragma once
// The Surveyor (world/surveyor; versions.md v0.2.12): the World's planner,
// the only part that knows where the viewpoint is. It decides which terrain
// nodes should exist and at what detail, and when a node is 3D, and asks the
// tree (terrain_tree.h) to split them; the tree decides nothing and the
// Cartographer knows nothing of viewpoints.
//
// The rules (placeholders where marked):
//   - Roots: those whose footprint lies within the view radius (2¹⁷) of the
//     viewpoint, horizontally: at most 3×3.
//   - Detail by distance: a node splits while its spacing (its size / 64)
//     is more than the spacing allowed at its nearest point. Within the
//     rungs (render/terrain): 1 unit within realBlocks, 2 within rung2, 4
//     within the handover; beyond it, the level rule d / K. Distance is
//     the same in every direction; which way the viewpoint looks will
//     decide what is made first once generation runs in parallel, never
//     how detailed it is (owner, 2026-11-29).
//   - Neighbouring nodes differ by at most one level (2:1 balance).
//   - 3D only where it is needed: a column node is converted to cube nodes
//     of its own size (over its surface band, terrain_tree.h's convert) only
//     if it is at most max3DNode across and its own terrain (its footprint
//     over its surface band) comes within the handover of the viewpoint, or
//     it holds the edited leaf (world/surveyor rules 1 and 3). Larger nodes
//     near the viewpoint keep splitting in 2D, and each node decides for
//     itself, so 3D covers only the nodes that need it.
//
// Stand-ins (versions.md): one viewpoint, planned synchronously, until
// v0.2.14; 2:1 balance across column nodes only (cube nodes' balance comes
// with the 3D layer).

#include <cstdint>
#include <map>
#include <vector>

#include "coords.h"
#include "terrain_tree.h"

struct SurveyorRules {
    double levelK = 125.0;      // the level rule's d / K (placeholder, world/octave-pyramid's 125 λ)
    double realBlocks = 256.0;  // render/terrain's rungs (placeholders)
    double rung2 = 512.0;
    double handover = 1024.0;
    bool threeD = true;                   // false: 2D everywhere
    bool stopWhere3D = false;             // with threeD false: leave as 2D leaves the nodes that would convert (the far field alone)
    std::int64_t max3DNode = 1024;        // the largest column node that may convert to 3D (placeholder)
    double crustReach = 64.0;             // how far below the surface's low point cube nodes reach
};

// What a plan did and what it left.
struct PlanStats {
    struct BySize {
        int splits = 0;         // splits of nodes of this size
        double milliseconds = 0;
        int leaves = 0;         // nodes of this size in the result that have no children
    };
    std::map<int, BySize> bySize;  // by log2 of the node size
    int splits = 0, balanceSplits = 0;
    int conversions = 0;
    int would3D = 0;               // nodes left 2D that would convert (stopWhere3D)
    int cubeNodes = 0, columnNodes = 0;
    double milliseconds = 0;       // the whole plan
    double splitMilliseconds = 0;  // inside the tree's split calls
    std::size_t treeBytes = 0;
};

class Surveyor {
public:
    Surveyor(Terrain& terrain, SurveyorRules rules = {}) : t_(terrain), rules_(rules) {}

    void setViewpoint(const WorldPos& p) { viewpoint_ = p; }
    const WorldPos& viewpoint() const { return viewpoint_; }
    const SurveyorRules& rules() const { return rules_; }

    // Loads and evicts roots for the viewpoint, then splits until every node
    // meets the rules.
    PlanStats plan();

    // The rules, for tests and tools.
    double distanceTo(const TerrainNode& n) const;
    double allowedSpacing(double distance) const;
    bool wantsSplit(const TerrainNode& n) const;
    // Whether a column node should become 3D, and over which heights.
    bool wantsConvert(const TerrainNode& n) const;
    std::pair<std::int64_t, std::int64_t> convertRange(const TerrainNode& n) const;
    // The column leaf over (x, y) (a column node whose children are cubes
    // counts as the leaf: it is where 2D ends).
    TerrainNodeId columnLeafAt(double x, double y) const;
    // Whether a column leaf must split for 2:1 balance.
    bool unbalanced(const TerrainNode& leaf) const;

private:
    void loadRoots();
    // Converts or splits a leaf as the rules ask; false if it stays a leaf.
    bool advance(TerrainNodeId id, bool forBalance, PlanStats& stats, std::vector<TerrainNodeId>& work);

    Terrain& t_;
    SurveyorRules rules_;
    WorldPos viewpoint_;
};
