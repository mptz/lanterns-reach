#pragma once
// How far a far surface may stray from the terrain it stands for
// (versions.md v0.2.15 step d; render/terrain, "Far: a simplified surface"):
// a tolerance in pixels at the reference screen, growing with distance as the
// haze hides detail, turned into units at a distance: how far its triangles
// may stray from its grid (right-triangle bisection). The same sets where a
// column node beyond the 8-unit rung stops splitting (the Surveyor's early
// stop; owner, 2026-12-05: by sample density and distance alone, nothing
// about the terrain: the level rule's spacing, d / levelK, over a contrast
// at d, so each doubling of density counts as a doubling of detail, and as
// less where the haze hides it).
//
// Placeholders (to be tuned by eye with the owner):
//   - SurveyorRules::farPixels (4, owner 2026-12-05: about 2 pixels at
//     1,280 across, the HD 620's) at render/terrain's reference of 1,600
//     pixels a radian (2,560 across 90°);
//   - the haze's thinning of contrast as a rule of the view radius R (owner,
//     2026-12-12, replacing the haze's own curve, 1 − h, which it matched
//     within 0.02 to 32,768 and about 2× finer than at 98,304: so the
//     haze's scale could move without the triangles following):
//     (1 − d / R)², floored at 5%; a pixel at contrast c counts as c
//     pixels. The haze settings don't remesh.
// Everything here depends on distance alone, so a node's mesh depends on
// its size, never on where the viewpoint is.

#include <algorithm>
#include <cstdint>

// Column nodes with a spacing above this are far surfaces; the rest blocks.
// The default of SurveyorRules::blockSpacingMax: 4, triangles from the
// handover (owner, 2026-12-05: the 8-unit rung's 512-unit nodes, 1,024 to
// 2,048, as triangles too; not quite as good against the 3D on uniform
// single-texture terrain, but 0.8 ms less of the HD 620's G-buffer pass).
// 8: blocks out to the 8-unit rung (2,048), as built in step c.
inline constexpr std::int64_t kBlockSpacingMax = 4;

namespace far_tolerance {

// The level rule (SurveyorRules::levelK, levelKFar): the 2D's spacing at
// distance d is d / k, and from `from` on d / kFar (octree step 6b; owner,
// 2026-12-12: the 2D halved in density from the handover, as the 3D's
// cells grow there). kFar = k: one rule throughout, as before.
struct LevelRule {
    double k = 128.0, kFar = 128.0, from = 0.0;
    double kAt(double d) const { return d < from ? k : kFar; }
    // Where a spacing first stands by the rule: s · k within `from`, else
    // s · kFar, but no nearer than `from`.
    double distanceFor(double spacing) const {
        return spacing * k < from ? spacing * k : std::max(from, spacing * kFar);
    }
};

inline constexpr double kPixelsPerRadian = 1600.0;
inline constexpr double kMinContrast = 0.05;

// The contrast the haze leaves at distance d: (1 − d / R)² (R the view
// radius, 2¹⁷), floored at kMinContrast.
double contrast(double d);
// The tolerance at distance d, in units, for `pixels` at the reference.
double at(double d, double pixels);
// Whether a far surface column node of size 2^log2, nearest `distance`
// away, is fine enough there: its spacing within the level rule's (d /
// levelK) over the contrast. Only where its children would be far
// surfaces too (a spacing above `blockSpacingMax`), so the blocks keep
// their reach.
bool stops(int log2, double distance, const LevelRule& level, std::int64_t blockSpacingMax = kBlockSpacingMax);
// The nearest a far surface node of size 2^log2 is drawn: where the level
// rule (spacing × levelK) or the early stop first lets it stand. Its
// triangles may stray by the tolerance there.
double nearestDrawn(int log2, const LevelRule& level, std::int64_t blockSpacingMax = kBlockSpacingMax);
// The tolerance a far surface node of size 2^log2 is meshed to (units).
inline double forNode(int log2, const LevelRule& level, double pixels, std::int64_t blockSpacingMax = kBlockSpacingMax) {
    return at(nearestDrawn(log2, level, blockSpacingMax), pixels);
}

}  // namespace far_tolerance
