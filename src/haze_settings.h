#pragma once
// Atmospheric haze (v0.2.15 step a; owner, 2026-12-05), tunable in the F3
// tuning screen's haze tab: h = (1 − e^(−r/L)) / (1 − e^(−F/L)) at distance
// r along the view ray, 1 from F on; the tint toward the sky colour and the
// mix toward the blurred image each take their strength × h. It no longer
// sets the far terrain's density (far_tolerance.h: by the view radius).
struct HazeSettings {
    static constexpr float kViewRadius = 131072.0f;  // 2¹⁷ (cartographer kRootLog2)
    float full = 1.25f * kViewRadius;                // F: a bit beyond the view radius, to start
    // L: 100,000 (owner, 2026-12-12, by eye, on the ocean horizon; h is half
    // at 51,600, and 0.91 at the view radius). It began at a third of the
    // radius over ln 2, 63,030: half at 39,200.
    float scale = 100000.0f;
    float tint = 1.0f;
    float blur = 1.0f;
};
