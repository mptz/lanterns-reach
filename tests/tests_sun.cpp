// Tests: the sun (sun.h, v0.2.17). Registered through beacon_tests.cpp.

#include "test_support.h"

#include <cmath>
#include <numbers>

#include "sun.h"

namespace {

double altitude(const glm::vec3& l) { return std::asin(static_cast<double>(l.z)) * 180.0 / std::numbers::pi; }

// The sun's path at the defaults (latitude 32.5°, lowest 5°): its lowest
// point 5° above the northern horizon, its peak 60° over the south, never
// below the horizon; a whole cycle round the sky, in the order east, south,
// west, north; the same at the same world time however it is reached.
void testSunPath() {
    Sun sun;
    const double T = sun.settings().cycleSeconds;
    double lo = 90.0, hi = -90.0;
    bool unit = true;
    for (int i = 0; i < 3600; ++i) {
        const glm::vec3 l = sun.toLight(T * i / 3600.0);
        lo = std::min(lo, altitude(l)), hi = std::max(hi, altitude(l));
        unit = unit && std::abs(glm::length(l) - 1.0f) < 1e-5f;
    }
    CHECK(unit && std::abs(lo - 5.0) < 0.01 && std::abs(hi - 60.0) < 0.01);
    const glm::vec3 peak = sun.toLight(0.0), low = sun.toLight(T / 2), west = sun.toLight(T / 4), east = sun.toLight(3 * T / 4);
    CHECK(peak.y < 0.0f && std::abs(peak.x) < 1e-6f);  // over the south
    CHECK(low.y > 0.0f && std::abs(altitude(low) - 5.0) < 1e-3);  // over the north
    CHECK(west.x < 0.0f && east.x > 0.0f);  // from the peak toward the west: east, south, west, north
    // Closed form: a time's direction is the same whatever came before, and a cycle later.
    const glm::vec3 a = sun.toLight(123.4), b = sun.toLight(123.4 + T);
    CHECK(glm::length(a - b) < 1e-5f);
    std::printf("  sun: %.2f° to %.2f° high over a cycle; peak over the south, lowest over the north\n", lo, hi);
}

// A new speed or circle keeps the sun where it is at that moment (no jump),
// then moves it at the new rate; fixed, it stands where it always stood.
void testSunSettings() {
    Sun sun;
    const double t = 200.0;
    const glm::vec3 before = sun.toLight(t);
    SunSettings faster = sun.settings();
    faster.cycleSeconds = 60.0;
    sun.set(faster, t);
    CHECK(glm::length(sun.toLight(t) - before) < 1e-5f);
    CHECK(std::abs(sun.angle(t + 15.0) - sun.angle(t) - std::numbers::pi / 2) < 1e-9);  // a quarter of the new cycle
    SunSettings fixed = sun.settings();
    fixed.mode = SunSettings::Mode::Fixed;
    sun.set(fixed, t);
    CHECK(sun.toLight(t) == Sun::kFixedToLight && sun.toLight(t + 1000.0) == Sun::kFixedToLight);
    CHECK(std::abs(altitude(Sun::kFixedToLight) - 60.1) < 0.2);
}

}  // namespace

void runSunTests() {
    testSunPath();
    testSunSettings();
}
