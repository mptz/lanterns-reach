#pragma once
// The interactive loop: one window, one world, one scenario. Input goes
// through the intention layer (bindings.cpp: the one binding table,
// input/bindings); everything the game does goes through WorldQuery.

#include <string>

#include "blocks.h"
#include "scenario.h"

// What the command line adds to a scenario (main.cpp).
struct RunOptions {
    std::string capture;          // --capture: write the final image and exit
    bool gpuReport = false;       // --gpu-report: per-pass mean GPU times at exit
    bool countFragments = false;  // --count-fragments: the G-buffer's fragments per pixel, by draw group
    bool checkAbsorbance = false; // --check-absorbance: run the scenario's checks
    // --fixed-clock: the terrain's time is the frame count at 60 a second and each
    // request costs a fixed 40 ms of the build's budget, so the terrain a run
    // makes, and its captures, repeat whatever the machine's load.
    bool fixedClock = false;
    bool noAo = false;  // --no-ao: voxel AO off (render/voxel-ao; the frame-time A/B)
    // --no-mouse: the real mouse ignored (app_input.h App::mouseOff), for runs
    // whose movement is scripted, standing still included.
    bool noMouse = false;
    // --lockstep: the Dispenser's one worker taking turns with the frame
    // thread (refactor checks; v0.2.31: free-running workers otherwise);
    // --workers N: how many free-running workers (0: dispenser::defaultWorkers).
    // --fullscreen: fullscreen whatever window.fullscreen says (v0.2.33);
    // --fullscreen-mode WxH: fullscreen at the video mode nearest; --window-size
    // WxH: window.size overridden (measurements at one size both ways).
    bool fullscreen = false;
    std::optional<std::pair<int, int>> fullscreenMode, windowSize;
    bool lockstep = false;
    int workers = 0;
    // --worker-nice N: the free-running pool's workers this much below normal
    // priority (v0.2.32 e; 0 leaves them at normal).
    int workerNice = 5;
    bool checkSeen = false;       // --check-seen: the signals go quiet (versions.md v0.2.13 acceptance 7)
    bool checkQuads = false;      // --check-quads: the shaders' quad unpacking against the C++ (no frames)
    std::string fault;            // --inject-fault NAME: drive a built-in check's mistake (tests only)
    std::string dumpTelemetry;    // --dump-telemetry FILE: every metric as JSON at exit
    bool digestTerrain = false;   // --digest-terrain: the terrain's digests (its trees' state and its meshes) logged at exit (v0.2.21 g)
    bool countUncovered = false;  // --count-uncovered: the terrain's holes each frame (attic/surveyor-overhaul.md stage 1)
    bool captureNow = false;      // --capture-now: capture at the last frame without waiting for the terrain
    // --goal-order ranked|random:SEED: the terrain's goal actors pulled as
    // ranked (the default) or in a seeded random order; either way the run
    // goes on until the terrain is whole before its digest (v0.2.22
    // acceptance 3).
    std::optional<std::optional<std::uint64_t>> goalOrder;
    // --validate-every N: Surveyor::validate after the draw pass every N
    // frames, its time recorded (terrain.validate_us) and what it finds
    // logged; the run exits non-zero if anything broke.
    int validateEvery = 0;
    // --check-world: at the run's end, once the terrain is whole and valid,
    // the checks of one tree in depth (Surveyor::checkWorld); --write-world
    // FILE: the world's record, for tools/compare_worlds.py (v0.2.23 a).
    bool checkWorld = false;
    std::string writeWorld;
};

// Runs the scenario; returns the exit code (non-zero on validation errors,
// a failed check, or a capture that couldn't be written).
int run(const RunOptions& options, const Scenario& scenario, bool validation, const BlockRegistry& registry);
