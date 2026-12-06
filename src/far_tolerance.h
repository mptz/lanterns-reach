#pragma once
// How far a far surface may stray from the terrain it stands for
// (versions.md v0.2.15 step d; render/terrain, "Far: a simplified surface"):
// a tolerance in pixels at the reference screen, growing as the haze hides
// detail, turned into units at a distance. It decides both where a column
// node beyond the 8-unit rung stops splitting (the Surveyor's early stop:
// the surface still to come below it is within the tolerance) and how far
// its triangles may stray from its grid (right-triangle bisection).
//
// Placeholders (to be tuned by eye with the owner):
//   - SurveyorRules::farPixels (4, owner 2026-12-05: about 2 pixels at
//     1,280 across, the HD 620's) at render/terrain's reference of 1,600
//     pixels a radian (2,560 across 90°);
//   - the haze's thinning of contrast, 1 − tint · h, from the default haze
//     (haze_settings.h): a pixel at contrast c counts as c pixels, the
//     contrast floored at 5%. Tuning the haze at run time doesn't remesh.
// Everything here depends on distance alone, so a node's mesh depends on
// its size, never on where the viewpoint is.

#include <cstdint>

// Column nodes with a spacing above this are far surfaces; the rest blocks
// (owner, 2026-12-05: blocks out to the 8-unit rung, 2,048; beyond it the
// column nodes are 1,024 units and up, spacing 16 and up). The default of
// SurveyorRules::blockSpacingMax (4: the 8-unit rung's 512-unit nodes are
// surfaces too, the evaluation of triangles for all the 2D).
inline constexpr std::int64_t kBlockSpacingMax = 8;

namespace far_tolerance {

inline constexpr double kPixelsPerRadian = 1600.0;
inline constexpr double kMinContrast = 0.05;

// The default haze's amount at distance d (haze_settings.h's h).
double haze(double d);
// The tolerance at distance d, in units, for `pixels` at the reference.
double at(double d, double pixels);
// Whether a far surface column node of size 2^log2, nearest `distance`
// away, has nothing left to show: the surface still to come below it
// within the tolerance there. Only where its children would be far
// surfaces too (a spacing above `blockSpacingMax`), so the blocks keep
// their reach.
bool stops(int log2, double distance, double pixels, std::int64_t blockSpacingMax = kBlockSpacingMax);
// The nearest a far surface node of size 2^log2 is drawn: where the level
// rule (spacing × levelK) or the early stop first lets it stand. Its
// triangles may stray by the tolerance there.
double nearestDrawn(int log2, double levelK, double pixels, std::int64_t blockSpacingMax = kBlockSpacingMax);
// The tolerance a far surface node of size 2^log2 is meshed to (units).
inline double forNode(int log2, double levelK, double pixels, std::int64_t blockSpacingMax = kBlockSpacingMax) {
    return at(nearestDrawn(log2, levelK, pixels, blockSpacingMax), pixels);
}

}  // namespace far_tolerance
