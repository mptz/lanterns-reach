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
//     within the handover; beyond it, the level rule d / K. For a column
//     node, d is the distance from the viewpoint to its square at z = 0
//     (owner, 2026-11-29): terrain is at most a couple of miles high, far
//     less than distant nodes' extents, and the 2D tree then depends on the
//     viewpoint alone, so it is planned in full before anything is made,
//     then made depth first (owner: the plan is complete, so the order is
//     free, and depth first keeps least data waiting), each level computed
//     once (each node's data is kept until its children start from it). Distance is
//     the same in every direction; which way the viewpoint looks will
//     decide what is made first once generation runs in parallel, never
//     how detailed it is (owner).
//   - Neighbouring nodes differ by at most one level (2:1 balance).
//   - 3D candidates: column nodes at most max3DNode across whose footprint
//     comes within the handover horizontally stay leaves of the 2D plan;
//     the 3D rules decide them once they exist, with their heights (a
//     candidate they turn down, a viewpoint flying high, splits on in 2D).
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

#include <array>
#include <cstdint>
#include <limits>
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
    bool full3D = false;                  // cube nodes split to chunks wherever mixed, whatever the distance (owner, 2026-12-03: full detail first)
    std::int64_t max3DNode = 1024;        // the largest column node that may convert to 3D (placeholder)
    double crustReach = 64.0;             // how far below the surface's low point cube nodes reach
    bool reuseParentData = true;          // keep each node's data for its children (off: every split from the root, to measure)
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
    int targets3D = 0;             // full3D: top chunks planned
    int madeAlone = 0;             // full3D: unmade nodes made by themselves (a target moved into them)
    int unmade = 0;                // cube nodes a request's mask left out
    int unmadeNow = 0;             // made nodes no longer on a target's path, unmade this pass
    int candidates3D = 0;          // 2D plan leaves left for the 3D rules
    int merges = 0;
    std::size_t peakTransientBytes = 0;  // data kept for the next level, at most
    int cubeNodes = 0, columnNodes = 0;
    std::map<int, std::array<int, 4>> cubeLeaves;  // by log2 of the size: counts by Certainty (Mixed, Air, Water, Solid)
    bool complete = true;          // every split the rules ask for is made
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

    // Loads and evicts roots for the viewpoint, merges what the rules no
    // longer ask for, then splits until every node meets them, or until
    // `budgetMs` of splitting is spent (an unfinished pass sets
    // PlanStats::complete false; planning again carries on, from the
    // viewpoint then). Roots load whatever the budget. `budget3DMs` caps
    // the 3D layer's share as well: a first plan can make the 2D in full
    // and leave the 3D to fill in over frames (owner, 2026-12-03: filling-in
    // rather than a planning freeze).
    PlanStats plan(double budgetMs = std::numeric_limits<double>::infinity(),
                   double budget3DMs = std::numeric_limits<double>::infinity());

    // The rules, for tests and tools.
    double distanceTo(const TerrainNode& n) const;  // cube nodes: to the box; column nodes: to the square at z = 0
    double distanceTo2D(std::int64_t x, std::int64_t y, int log2) const;
    double distanceToTerrain(const TerrainNode& n) const;  // to its footprint over its surface band (the 3D rules)
    // The 2D plan: every column node to split, by (x, y, log2), from the
    // loaded roots, by distance alone, 2:1 balanced.
    struct Tile {
        std::int64_t x, y;
        int log2;
        auto operator<=>(const Tile&) const = default;
    };
    std::vector<Tile> plan2D() const;
    bool candidate3D(std::int64_t x, std::int64_t y, int log2) const;
    double allowedSpacing(double distance) const;
    bool wantsSplit(const TerrainNode& n) const;
    // Whether a column node should become 3D, and over which heights.
    bool wantsConvert(const TerrainNode& n) const;
    // full3D (owner, 2026-12-03: one chunk per column first): the chunks a
    // column node's 3D must show, its chunk columns' top chunks
    // (Terrain::chunkTops) within realBlocks of the viewpoint; and whether
    // it goes 3D (wantsConvert, and with full3D some such chunk).
    std::vector<cartographer::NodeBox> targets3D(TerrainNodeId id) const;
    // A cube node on targets' paths lowers them by its own estimate, clamped
    // into it (a top below it is filled in from its lowest chunk later).
    void refine(TerrainNodeId id, std::vector<cartographer::NodeBox>& targets) const;
    bool wants3D(TerrainNodeId id) const;
    std::pair<std::int64_t, std::int64_t> convertRange(const TerrainNode& n) const;

private:
    void loadRoots();
    // full3D's pass: each 3D column's top chunks made depth first, only the
    // children on their paths (the rest unmade), what no longer leads to
    // one merged.
    void pass3D(double budgetMs, PlanStats& stats);
    Terrain::Keep keepAll() const;
    // Converts or splits a leaf as the rules ask; false if it stays a leaf.
    bool advance(TerrainNodeId id, bool forBalance, PlanStats& stats, std::vector<TerrainNodeId>& work);

    Terrain& t_;
    SurveyorRules rules_;
    WorldPos viewpoint_;
};
