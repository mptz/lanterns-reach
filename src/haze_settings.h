#pragma once
// Atmospheric haze (v0.2.15 step a; owner, 2026-12-05), tunable in the F3
// tuning screen's haze tab: h = (1 − e^(−r/L)) / (1 − e^(−F/L)) at distance
// r along the view ray, 1 from F on; the tint toward the sky colour and the
// mix toward the blurred image each take their strength × h.
struct HazeSettings {
    static constexpr float kViewRadius = 131072.0f;  // 2¹⁷ (cartographer kRootLog2)
    float full = 1.25f * kViewRadius;                // F: a bit beyond the view radius, to start
    float scale = kViewRadius / 3.0f / 0.693147f;    // L: about half at a third of the view radius
    float tint = 1.0f;
    float blur = 1.0f;
};
