#pragma once
// Harness checks that need the renderer: --check-absorbance (the OIT
// absorbance read back at the centre pixel, compared with Beer–Lambert: σ ×
// the analytic chord of that pixel's ray through each translucent cube).
// The cases come from the scenario's `checks`.

#include <cstddef>
#include <optional>
#include <vector>

#include <glm/vec3.hpp>

#include "blocks.h"
#include "camera.h"
#include "renderer.h"
#include "scenario.h"

class TerrainView;

// --check-gaps (versions.md v0.2.13 acceptance 7): from the first frame, the
// signals must go quiet within kWithin seconds: a second with batches walked
// and nothing found, nothing wanted, the tree idle. (The signals start while
// the eager chunks are still being made, so the tree's first idle comes
// after them: the clock starts at the first frame.) Every chunk made must
// have a reason, and none may be made twice.
class GapsCheck {
public:
    static constexpr double kWithin = 30.0;  // seconds from the first frame (a placeholder, lavapipe at 640×360; v0.2.14 step c: quiet at 18.7 s alone, set in step g; owner, 2026-12-05: 30 s for now)
    static constexpr double kQuiet = 1.0;
    // Once per frame, after the signals.
    void frame(const TerrainView& view, double now);
    bool done() const { return quietAt_.has_value() || timedOut_; }
    // The run's exit code, given the loop's.
    int result(int rc, const TerrainView* view) const;

private:
    std::optional<double> startAt_, quietAt_;
    double lastFound_ = 0;
    int quietBatches_ = 0, batches_ = 0, cubeRequests_ = 0;
    bool timedOut_ = false;
};

class AbsorbanceCheck {
public:
    explicit AbsorbanceCheck(std::vector<AbsorbanceCase> cases) : cases_(std::move(cases)) {}

    bool done() const { return index_ == cases_.size(); }
    // Puts the camera at the current case's view.
    void aim(Camera& camera) const;
    // Once per frame after the overlays: let the view settle, request the
    // centre texel, and check it when it arrives.
    void frame(Renderer& renderer, const Camera& camera, const BlockRegistry& registry);
    // The run's exit code, given the loop's: non-zero if any case failed or
    // the run ended before every case was checked.
    int result(int rc) const;

private:
    std::vector<AbsorbanceCase> cases_;
    std::size_t index_ = 0;
    int waited_ = 0;
    bool requested_ = false;
    int failures_ = 0;
    std::vector<glm::dvec3> measured_;  // per case, rgb
};
