#pragma once
// The sun (v0.2.17): its direction, fixed or moving with world time.
//
// Moving, it runs once round a circle on the sky each cycle, in closed form:
// its place on the circle is an angle growing at 2π a cycle from an anchor,
// so a frame's direction depends on world time alone, not on how many frames
// came before. The circle is the path the sun takes at a latitude (its radius
// 90° − latitude around its centre), tipped so its lowest point stands `low`
// above the northern horizon: the sun never sets, peaks over the south (60°
// at the defaults, latitude 32.5° and low 5°: 90° − (r − (90° − c)) for a
// radius r and a centre c = low + r high), and goes all the way round the
// sky, east, south, west, north. World axes: x east, y north, z up.
//
// Fixed, it stands where the engine's sun always stood (kFixedToLight), for
// tests and captures that must not change with time.

#include <glm/vec3.hpp>

struct SunSettings {
    enum class Mode { Fixed, Moving };
    Mode mode = Mode::Moving;
    double cycleSeconds = 600.0;  // one round of the sky (10 minutes)
    double latitude = 32.5;       // degrees: the circle is the sun's path there
    double low = 5.0;             // degrees: the circle's lowest point above the horizon
};

class Sun {
public:
    // Toward the sun from the ground (unit), where it always stood: about 60°
    // high, south by a little west.
    static const glm::vec3 kFixedToLight;

    explicit Sun(const SunSettings& s = {}) : settings_(s) {}
    const SunSettings& settings() const { return settings_; }
    // New settings from `now` on: a moving sun keeps its place on the circle
    // (only its speed, or the circle, changes), so it doesn't jump.
    void set(const SunSettings& s, double now);
    // Toward the sun at world time `now` (unit, world space).
    glm::vec3 toLight(double now) const;
    // Its angle along the circle at `now` (radians; 0 at the peak, π at the
    // lowest point).
    double angle(double now) const;

private:
    SunSettings settings_;
    double anchorTime_ = 0.0, anchorAngle_ = 0.0;  // the angle at the anchor: the peak at world time 0
};
