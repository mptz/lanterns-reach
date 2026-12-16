// Far surfaces' tolerance (far_tolerance.h).

#include "far_tolerance.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "cartographer/grid.h"

namespace far_tolerance {

double contrast(double d) {
    const double left = 1.0 - d / static_cast<double>(std::int64_t{1} << cartographer::kRootLog2);
    return left <= 0.0 ? kMinContrast : std::max(left * left, kMinContrast);
}

double at(double d, double pixels) { return pixels / contrast(d) * d / kPixelsPerRadian; }

namespace {
// Whether a node may stop early: its children would be far surfaces too
// (never blocks: the blocks keep their reach, owner 2026-12-05).
bool mayStop(int log2, std::int64_t blockSpacingMax) {
    return (std::int64_t{1} << log2) / cartographer::kGridSamples / 2 > blockSpacingMax;
}
}  // namespace

bool stops(int log2, double distance, const LevelRule& level, std::int64_t blockSpacingMax) {
    const double spacing = static_cast<double>((std::int64_t{1} << log2) / cartographer::kGridSamples);
    return mayStop(log2, blockSpacingMax) && spacing <= distance / (level.kAt(distance) * contrast(distance));
}

double nearestDrawn(int log2, const LevelRule& level, std::int64_t blockSpacingMax) {
    const double spacing = static_cast<double>((std::int64_t{1} << log2) / cartographer::kGridSamples);
    const double byRule = level.distanceFor(spacing);
    if (!mayStop(log2, blockSpacingMax)) return byRule;
    // The nearest the haze lets it stand: d / (k(d) × contrast(d)) rises
    // with d (k(d) only falls, at `from`) and reaches the spacing by the
    // level rule's distance, so bisected.
    double lo = 0.0, hi = byRule;  // stops at hi, not at lo
    for (int i = 0; i < 60; ++i) {
        const double mid = 0.5 * (lo + hi);
        (spacing <= mid / (level.kAt(mid) * contrast(mid)) ? hi : lo) = mid;
    }
    return hi;
}

}  // namespace far_tolerance
