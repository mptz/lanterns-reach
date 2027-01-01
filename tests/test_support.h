#pragma once
// Shared by the test files (one per module; beacon_tests.cpp runs them).

#include <algorithm>
#include <array>
#include <bitset>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <vector>

#include <glm/glm.hpp>

#include <GLFW/glfw3.h>

#include "block_mesh.h"
#include "blocks.h"
#include "brick.h"
#include "camera.h"
#include "check.h"
#include "chunk.h"
#include "bitmask_mesh.h"
#include "chunk_mesh.h"
#include "chunk_world.h"
#include "digest.h"
#include "fatal.h"
#include "coords.h"
#include "hands.h"
#include "dev_views.h"
#include "intentions.h"
#include "orientation.h"
#include "packed_quad.h"
#include "placement.h"
#include "scenario.h"
#include "tools.h"
#include "translucency.h"

// The shipped block definitions, loaded once.
const BlockRegistry& registry();
StateTable& testStates();          // the registry's state table
StateId stateOf(const char* name, orient::Rot orientation = orient::kIdentity);  // a shipped block's state
StateId solidState();               // stone, identity orientation
BlockTypeId typeOf(const char* name);  // a shipped block type by name
bool near(double a, double b);         // |a − b| < 1e-9

inline const glm::ivec3 kNormals[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};

// A tool target: the first hit of the ray from `eye` toward `at`.
std::optional<ToolTarget> aim(const WorldQuery& w, WorldPos eye, WorldPos at);

// Test states: 0 is air, 1…validStateCount()−1 the registry's distinct
// canonical states (every type times its canonical orientations), and beyond
// that synthetic states (types past the registry), which are fine for
// storage, probes, raycasts and digests but can't be meshed.
StateId testState(std::uint32_t k);
std::uint32_t validStateCount();

using Cells = std::vector<StateId>;  // one per cell, in brickCellIndex order
glm::ivec3 localOfIndex(std::uint32_t cell);
std::uint64_t oracleDigest(const Cells& cells);
// Content with exactly n distinct states (n ≤ 2¹⁸), spatially structured (z
// bands of a few states plus scattered others, air above a ground line when
// air is among them). `pool` receives the test-state numbers used.
Cells makeContent(std::uint32_t n, std::mt19937_64& rng, std::vector<std::uint32_t>& pool);
// n distinct states, each at least twice: cell c holds testState(base + c % n).
Cells distinctContent(std::uint32_t n, std::uint32_t base);
// Sets every cell of `data` that differs from air by edits (promotion and
// growth on the way); finish=true then ends it like a bulk fill (compaction).
void fillChunk(Chunk& data, const Cells& cells, bool finish);

// What meshing needs besides cells: the registry and its appearance table.
MeshContext testContext();

// A mesh as its multiset of unit faces (cell, direction, payload, which mesh,
// framed edges), sorted: a merged quad contributes one per cell it covers, so
// an overlapping or missing quad shows as a difference. A quad reaching past
// the chunk contributes faces with direction −1 there.
struct UnitFace {
    int x = 0, y = 0, z = 0;
    int dir = 0;  // 0..5 as orient::Face, −1: outside the chunk
    bool translucent = false;
    FacePayload payload;
    std::uint32_t frame = 0;    // framed edges (packed_quad.h side bits) of this unit face
    std::uint32_t corners = 0;  // its inner-corner bits (packed_quad.h)
    bool cutout = false;        // from the cutout array
    constexpr auto operator<=>(const UnitFace&) const = default;
};
std::vector<UnitFace> unitFaces(const WorldMesh& mesh);
std::vector<UnitFace> unitFaces(const WorldMesh& mesh, const StateTable& table);  // another registry's mesh
// The mesh's quads (opaque and translucent) as {width, height} along each
// face's axes (unit faces are 1×1), for tests of what merges.
struct QuadSize {
    int dir = 0, w = 0, h = 0;
    bool operator==(const QuadSize&) const = default;
};
std::vector<QuadSize> quadSizes(const WorldMesh& mesh);
// A mesh of the world's chunk with the mesher, from scratch.
WorldMesh meshWith(ChunkWorld& world, Mesher mesher);
// The same bytes: origin, opaque, translucent and cutout quads, in order.
bool sameMesh(const WorldMesh& a, const WorldMesh& b);

// A world with the given cells set to stone.
ChunkWorld worldWith(std::initializer_list<CellPos> solid);

void runCoordsTests();
void runFrustumTests();
void runLatticeNoiseTests();
void runIdentityTests();
void runStateTests();
void runChunkTests();
void runOrientationTests();
void runBlocksTests();
void runShadingTests();
void runSunTests();
void runWorldTests();
void runMeshingTests();
void runMeshEquivalenceTests(bool longRun, int onlyCase = -1);  // onlyCase: a fixed case's seed
void runDigestTests();
void runRepresentationTests();
void runEquivalenceTests(bool longRun);
void timeChunkRepresentations();  // beacon_tests --time-chunk
void timeMeshers();               // beacon_tests --time-meshers
void timeStates();                // beacon_tests --time-states
void timeLog();                   // beacon_tests --time-log
void timeTelemetry();             // beacon_tests --time-telemetry
void runPlacementTests();
void runInputTests();
void runTranslucencyTests();
void runCutoutTests();
void runReleaseQueueTests();
void runGoalSourceTests();
void runQsbrTests();  // v0.2.24: reclamation's ordering, and a stress test with real threads
void runLogTests();
void runTelemetryTests();
void runStagingTests();
void runMeshPoolTests();
void runToolsTests();
void runScenarioTests();
void runCartographerTests();
void runCartographerCompositionTests();  // the long one: its own ctest entry
void runClassificationTuned(std::uint64_t seed);  // the classification under a random tuning (one a process)
void runTerrainTreeTests(int part = 0);  // its own ctest entries (part 1 or 2; 0, both)
void runTerrainStatesTests(int part = 0);  // v0.2.16 step b: the trees' states, case by case (its own ctest entries, part 1 or 2)
void runLockstepTests();       // v0.2.23 g: the terrain built through the lockstep worker (the TSan build's entry)
void timeFarField();         // beacon_tests --time-far-field
void timeDrawnFarField(std::int64_t blockSpacingMax);
// The far field's shared borders at a camera (an empty seed: far-field.json's):
// each direction of each, and those a skirt leaves open (tests_terrain_tree.cpp).
struct CrackReport {
    std::size_t farSurfaces = 0;
    int borders = 0, uncovered = 0;
    double worstUncovered = 0.0;
};
CrackReport assessCracks(const std::string& seed, const WorldPos& at, bool print = true);
void assessOnDemand();          // beacon_tests --assess-on-demand    // beacon_tests --time-drawn-far-field
void timeReplan();           // beacon_tests --time-replan
void timeSwaps(double hysteresis);  // beacon_tests --time-swaps [h]
void timeDrawPass();          // beacon_tests --time-draw-pass
void timeHeld();              // beacon_tests --time-held
void time3D();               // beacon_tests --time-3d
void diag3D();               // beacon_tests --diag-3d
void printStandingHeights(const std::string& seed, const std::vector<std::pair<double, double>>& points);  // beacon_tests --standing-height
void timeCartographer();  // beacon_tests --time-cartographer
void timeNoise();         // beacon_tests --time-noise
void printTerrainBins();  // beacon_tests --terrain-bins: Terra's generator's octaves
