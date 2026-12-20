#include "sun.h"

#include <cmath>
#include <numbers>

#include <glm/geometric.hpp>

const glm::vec3 Sun::kFixedToLight = -glm::normalize(glm::vec3(0.187f, 0.463f, -0.867f));

namespace {
constexpr double kDegrees = std::numbers::pi / 180.0;
constexpr double kTau = 2.0 * std::numbers::pi;
}  // namespace

double Sun::angle(double now) const {
    return anchorAngle_ + kTau * (now - anchorTime_) / settings_.cycleSeconds;
}

void Sun::set(const SunSettings& s, double now) {
    anchorAngle_ = std::fmod(angle(now), kTau);
    anchorTime_ = now;
    settings_ = s;
}

glm::vec3 Sun::toLight(double now) const {
    if (settings_.mode == SunSettings::Mode::Fixed) return kFixedToLight;
    const double r = (90.0 - settings_.latitude) * kDegrees;  // the circle's radius
    const double c = settings_.low * kDegrees + r;            // its centre's height, over the north
    const double a = angle(now);
    // The centre, and two directions across the circle from it: toward the
    // peak (south and up) and west.
    const glm::dvec3 centre{0.0, std::cos(c), std::sin(c)};
    const glm::dvec3 up{0.0, -std::sin(c), std::cos(c)};
    const glm::dvec3 west{-1.0, 0.0, 0.0};
    const glm::dvec3 s = std::cos(r) * centre + std::sin(r) * (std::cos(a) * up + std::sin(a) * west);
    return glm::vec3(glm::normalize(s));
}
