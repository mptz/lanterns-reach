// beacon_tests: pure-logic tests (no GPU), split by module into tests_*.cpp
// and registered with CTest.
//
//   beacon_tests                 run all checks
//   beacon_tests --long          the same with the longer equivalence run
//   beacon_tests --mesh-case=N   one fixed case of the mesh equivalence test (BEACON_TEST_VERBOSE=1 for sizes)
//   beacon_tests --skip-equivalence / --only-equivalence   ctest's entries (the mesh cases have their own)
//   beacon_tests --only-composition  the Cartographer's composition checks (ctest's entry; skipped by --skip-equivalence)
//   beacon_tests --only-terrain-tree[=1|2]  the terrain tree's checks (likewise; in two parts for ctest -j)
//   beacon_tests --only-concurrency  what runs on two threads: GoalSource, the Dispenser and its
//                                lockstep worker, halts, a terrain built through the worker (v0.2.23 g)
//   beacon_tests --only-lattice-noise  the worldwide noise field's checks (src/noise)
//   beacon_tests --classification-tuning=N  the classification checks under random tuning N (ctest's entries)
//   beacon_tests --time-chunk    time edits, growth, compaction, the digest and memory (Release)
//   beacon_tests --time-states   interning, loading, the state table's size (Release)
//   beacon_tests --time-meshers  greedy, unmerged and per-cell meshing: time, phases, sizes (Release)
//   beacon_tests --time-telemetry  the registry: recording, the per-frame merge, memory (Release)
//   beacon_tests --time-log      the logger: below threshold, into the ring, the sinks (Release)
//   beacon_tests --time-cartographer  time one Cartographer request of each kind (Release)
//   beacon_tests --time-noise  the noise alone: ours and stock FastNoise2, each kind and SIMD level (Release)
//   beacon_tests --time-far-field  the 2D far field out to the view radius, nothing 3D (Release)
//   beacon_tests --time-replan  replanning the far field as the camera moves, a frame at a time (Release)
//   beacon_tests --time-drawn-far-field [4|8]  the drawn view's quads by kind and distance; 4: triangles from the handover (Release)
//   beacon_tests --assess-cracks [SEED X Y Z]  the far field's neighbouring far surfaces: how far their borders' heights disagree, against their tolerances (Release)
//   beacon_tests --time-3d     the 3D around three viewpoints: requests by size, chunks made and filled in, seams (Release)
//   beacon_tests --assess-on-demand  v0.2.15 step e: samples and triangles of sampling the far surfaces on demand (Release)
//   beacon_tests --diag-3d     per chunk made: its cell columns open at the bottom, its 3D and 2D tops (Release)
//   beacon_tests --standing-height SEED X Y [X Y ...]  the standing height (ground or sea) at each point, for scenarios
//   beacon_tests --terrain-bins  print the toy generator's octaves, the coarsest spacing sampling each, and their tiers
//
// BEACON_NOISE_SIMD=sse2|sse41|avx2|avx512 runs the noise at that SIMD level
// wherever the best is asked for (as the app; v0.2.16 step d's measurement).

#include <cstdio>
#include <cstdlib>

#include "far_tolerance.h"
#include "test_support.h"
#include "noise/lattice.h"

int main(int argc, char** argv) {
    const std::string arg = argc > 1 ? argv[1] : "";
    if (const char* p = std::getenv("BEACON_NOISE_SIMD")) {
        const auto level = noise::simdLevelNamed(p);
        if (!level || !noise::simdLevelAvailable(*level)) {
            std::fprintf(stderr, "BEACON_NOISE_SIMD=%s: not a SIMD level this CPU has (best, sse2, sse41, avx2, avx512)\n", p);
            return 1;
        }
        noise::forceSimdLevel(*level);
        std::printf("noise SIMD level: %s (BEACON_NOISE_SIMD)\n", noise::simdLevelName(*level));
    }
    if (arg == "--time-noise") {
        timeNoise();
        return 0;
    }
    if (arg == "--time-telemetry") {
        timeTelemetry();
        return 0;
    }
    if (arg == "--time-log") {
        timeLog();
        return 0;
    }
    if (arg == "--time-states") {
        timeStates();
        return 0;
    }
    if (arg == "--time-meshers") {
        timeMeshers();
        return 0;
    }
    if (arg == "--time-far-field") {
        timeFarField();
        return 0;
    }
    if (arg == "--time-drawn-far-field") {  // optional: the blocks' largest spacing (4 or 8)
        timeDrawnFarField(argc > 2 ? std::atoll(argv[2]) : kBlockSpacingMax);
        return 0;
    }
    if (arg == "--assess-cracks") {  // optional: SEED X Y Z (far-field.json's by default)
        if (argc >= 6) assessCracks(argv[2], WorldPos{std::atof(argv[3]), std::atof(argv[4]), std::atof(argv[5])});
        else assessCracks("", WorldPos{});  // far-field.json's
        return 0;
    }
    if (arg == "--assess-on-demand") {
        assessOnDemand();
        return 0;
    }
    if (arg == "--standing-height" && argc >= 5) {
        std::vector<std::pair<double, double>> points;
        for (int i = 3; i + 1 < argc; i += 2) points.emplace_back(std::atof(argv[i]), std::atof(argv[i + 1]));
        printStandingHeights(argv[2], points);
        return 0;
    }
    if (arg == "--diag-3d") {
        diag3D();
        return 0;
    }
    if (arg == "--time-3d") {
        time3D();
        return 0;
    }
    if (arg == "--time-held") {
        timeHeld();
        return 0;
    }
    if (arg == "--time-draw-pass") {
        timeDrawPass();
        return 0;
    }
    if (arg == "--time-swaps") {  // optional: the hysteresis (SurveyorRules::hysteresis)
        timeSwaps(argc > 2 ? std::atof(argv[2]) : -1.0);
        return 0;
    }
    if (arg == "--time-replan") {
        timeReplan();
        return 0;
    }
    if (arg == "--time-cartographer") {
        timeCartographer();
        return 0;
    }
    if (arg == "--terrain-bins") {
        printTerrainBins();
        return 0;
    }
    if (arg == "--time-chunk") {
        timeChunkRepresentations();
        return 0;
    }
    if (arg.rfind("--mesh-case=", 0) == 0) {  // one fixed mesh-equivalence case, to find a slow or failing one
        runMeshEquivalenceTests(false, std::stoi(arg.substr(12)));
        return check::failures() == 0 ? 0 : 1;
    }
    if (arg == "--only-concurrency") {  // v0.2.23 g: what runs on two threads (the TSan build's entry)
        runGoalSourceTests();  // GoalSource, the Dispenser, its lockstep worker and halts
        runQsbrTests();        // reclamation (v0.2.24)
        runLockstepTests();    // a terrain built through the worker
        return check::failures() == 0 ? 0 : 1;
    }
    // v0.2.16 step b: its own ctest entries, =1 and =2 (v0.2.26: run side by side)
    if (arg == "--only-terrain-states" || arg.rfind("--only-terrain-states=", 0) == 0) {
        runTerrainStatesTests(arg.size() > 22 ? std::atoi(arg.c_str() + 22) : 0);
        return check::failures() == 0 ? 0 : 1;
    }
    if (arg == "--only-lattice-noise") {  // v0.2.16 step d: the worldwide noise field alone (while it is built)
        runLatticeNoiseTests();
        return check::failures() == 0 ? 0 : 1;
    }
    // the terrain tree (v0.2.12 step a): its own ctest entries, =1 and =2 (v0.2.26)
    if (arg == "--only-terrain-tree" || arg.rfind("--only-terrain-tree=", 0) == 0) {
        runTerrainTreeTests(arg.size() > 20 ? std::atoi(arg.c_str() + 20) : 0);
        return check::failures() == 0 ? 0 : 1;
    }
    if (arg.rfind("--classification-tuning=", 0) == 0) {  // v0.2.15 step i: one random tuning, its own ctest entry
        runClassificationTuned(std::stoull(arg.substr(24)));
        return check::failures() == 0 ? 0 : 1;
    }
    if (arg == "--only-composition") {  // the Cartographer's composition (v0.2.11 step d): its own ctest entry
        runCartographerCompositionTests();
        return check::failures() == 0 ? 0 : 1;
    }
    const bool onlyEquivalence = arg == "--only-equivalence", skipEquivalence = arg == "--skip-equivalence";
    if (!onlyEquivalence) {
        runCoordsTests();
        runFrustumTests();
        runLatticeNoiseTests();
        runIdentityTests();
        runStateTests();
        runChunkTests();
        runDigestTests();
        runRepresentationTests();
        runOrientationTests();
        runBlocksTests();
        runShadingTests();
        runSunTests();
        runWorldTests();
        runMeshingTests();
        runPlacementTests();
        runInputTests();
        runTranslucencyTests();
        runCutoutTests();
        runReleaseQueueTests();
        runGoalSourceTests();
        runQsbrTests();
        runLogTests();
        runTelemetryTests();
        runStagingTests();
        runMeshPoolTests();
        runToolsTests();
        runScenarioTests();
        runCartographerTests();
        if (!skipEquivalence) runCartographerCompositionTests();  // under ctest, its own entry
        if (!skipEquivalence) runTerrainTreeTests();              // likewise
        if (!skipEquivalence) runTerrainStatesTests();            // likewise
    }
    if (!skipEquivalence) {
        runEquivalenceTests(arg == "--long");
        if (!onlyEquivalence) runMeshEquivalenceTests(arg == "--long");  // under ctest, one entry per case
    }
    const int n = check::failures();
    if (n == 0) std::printf("beacon_tests: all checks passed\n");
    else std::fprintf(stderr, "beacon_tests: %d check(s) failed\n", n);
    return n > 125 ? 125 : n;
}
