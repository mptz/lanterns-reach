// Far surfaces' tolerance (far_tolerance.h).

#include "far_tolerance.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "cartographer/grid.h"
#include "cartographer/terrain.h"
#include "haze_settings.h"

namespace far_tolerance {

double haze(double d) {
    const HazeSettings h;
    const double L = h.scale, F = h.full;
    if (d >= F) return 1.0;
    return (1.0 - std::exp(-d / L)) / (1.0 - std::exp(-F / L));
}

double at(double d, double pixels) {
    const double contrast = std::max(1.0 - HazeSettings{}.tint * haze(d), kMinContrast);
    return pixels / contrast * d / kPixelsPerRadian;
}

namespace {
// Whether a node may stop early: its children would be far surfaces too
// (never blocks: the blocks keep their reach, owner 2026-12-05).
bool mayStop(int log2, std::int64_t blockSpacingMax) {
    return (std::int64_t{1} << log2) / cartographer::kGridSamples / 2 > blockSpacingMax;
}
}  // namespace

bool stops(int log2, double distance, double pixels, std::int64_t blockSpacingMax) {
    return mayStop(log2, blockSpacingMax) && cartographer::surfaceStillToCome(log2) <= at(distance, pixels);
}

double nearestDrawn(int log2, double levelK, double pixels, std::int64_t blockSpacingMax) {
    const double level = levelK * static_cast<double>(std::int64_t{1} << log2) / cartographer::kGridSamples;
    // The early stop's distance, the nearest where the tolerance covers
    // the surface still to come (`at` grows with distance, so bisected):
    // nearer than the level rule's, or the level rule decides.
    const double need = cartographer::surfaceStillToCome(log2);
    if (!mayStop(log2, blockSpacingMax) || at(level, pixels) < need) return level;
    double lo = 0.0, hi = level;  // at(lo) < need ≤ at(hi)
    for (int i = 0; i < 60; ++i) {
        const double mid = 0.5 * (lo + hi);
        (at(mid, pixels) >= need ? hi : lo) = mid;
    }
    return hi;
}

}  // namespace far_tolerance
