#pragma once
// Scenario files (v0.2.0; REVIEW-v0.1.md Q7, Q8): one JSON file fully
// describes a run — the world and its scene, the camera, the window, what is
// shown, render and tool settings, a timed input script, how long to run, and
// the absorbance checks. `--scenario PATH` runs one. The schema is documented
// in scenarios/README.md; unknown fields are errors, as in block definitions.
// CPU only (key codes come from GLFW's header, as in bindings.cpp).

#include <array>
#include <cstdint>
#include <bitset>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "dev_views.h"
#include "blocks.h"
#include "haze_settings.h"
#include "coords.h"
#include "mesher.h"

// render.soak (versions.md v0.2.6 step d): `copies` render items churned at
// `churn` replacements a frame (seeded), `compact` moving ranges while the
// health metric is below `floor`.
struct SoakParams {
    int copies = 100;
    double churn = 2.0;
    std::uint64_t seed = 1;
    bool compact = false;
    double floor = 0.5;
    std::uint64_t poolBufferKiB = 0;  // pool buffer size for the run (0: the default, 64 MiB)
};
#include "intentions.h"
#include "translucency.h"
#include "world_query.h"

// One scene operation, applied in order: fill an inclusive box, or place one
// block (type "air" clears).
struct SceneOp {
    enum class Kind : std::uint8_t { Fill, Place } kind = Kind::Place;
    std::string type;
    CellPos from{}, to{};                    // Fill: inclusive box; Place: from = the cell
    orient::Rot rotation = orient::kIdentity;  // Place: rotation index 0–23 (canonicalized on apply)
};

// One timed raw input event, as the intention layer receives it.
struct ScenarioEvent {
    long frame = 0;
    RawEvent event;
};

// One --check-absorbance case: a view, and the translucent cells the centre
// pixel's ray crosses (with their types), checked against Beer–Lambert.
struct AbsorbanceCase {
    std::string name;
    WorldPos eye{}, look{};
    std::vector<std::pair<CellPos, std::string>> cubes;
};


struct Scenario {
    // world
    std::string generator = "empty";  // fills the chunk with air; the scene is applied on top
    // "toy": Terra's toy terrain around the camera (v0.2.12; 2D everywhere,
    // drawn as blocks at each tile's spacing), from this seed (ASCII)
    std::string seed = "lantern";
    // terrain.rungs (v0.2.14): the rung radii, [realBlocks, rung2, handover,
    // rung8] (surveyor.h), each at least the one before; unset: the defaults
    std::optional<std::array<double, 4>> rungs;
    // terrain.farPixels (v0.2.15 step d): SurveyorRules::farPixels.
    std::optional<double> farPixels;
    // terrain.blockSpacingMax (v0.2.15): SurveyorRules::blockSpacingMax.
    std::optional<std::int64_t> blockSpacingMax;
    // terrain.gains (v0.2.15, to judge by eye): `landmass`'s gain per tier,
    // {"near", "mid", "far", "continental"}, each in (0, 1]; unset: the
    // defaults (terra::Tuning, in Tier's order).
    std::array<std::optional<double>, 4> gains;
    // terrain.caveFloor (v0.2.15): the bias's deep floor, caves cutting
    // where the caves field is under −floor; in [−1, 1].
    std::optional<double> caveFloor;
    // terrain.erosion (v0.2.15 step h, terra::ErosionTuning): knee in
    // [0, 1), the share of area at each band's max; far, mid and near, each
    // {floor, max} (mid and near also rounds), floor ≤ max (checked at
    // tuning); each unset keeps its default.
    std::optional<double> erosionKnee;
    std::optional<double> erosionFarFloor, erosionFarMax, erosionMidFloor, erosionMidMax, erosionMidRounds;
    std::optional<double> erosionNearFloor, erosionNearMax, erosionNearRounds;
    // terrain.mountains (v0.2.15 step h, terra::MountainTuning; being tuned):
    // height [0, 20000] (0: none), width and edge (0, 1], talus [0, 5000],
    // cliffCap [0, 20000], step (0, 5000], riser (0, 1], terrace [0, 1],
    // strength [0, 1], depth [0, 20000], fade (0, 20000], coast (0, 1],
    // exponent [1, 16], shelf (0, 20000], trench [0, 2], drop [0, 20000],
    // at [−1, 1], spread (0, 4]; belts true or false.
    std::optional<double> mountainHeight, mountainWidth, mountainEdge, mountainTalus, mountainCliffCap, mountainStep, mountainRiser,
        mountainTerrace, mountainStrength, mountainDepth, mountainFade, mountainCoast,
        mountainExponent, mountainShelf, mountainTrench, mountainDrop, mountainAt, mountainSpread;
    std::optional<bool> mountainBelts;
    // terrain.terraces (v0.2.15 step h, terra::TerraceTuning; being tuned):
    // farStep [0, 5000] (0: none), midStep (0, 500], riser (0, 1], mixLo
    // and mixHi [0, 1], drop [0, 20000], at [−1, 1], spread (0, 4].
    std::optional<double> terraceFarStep, terraceMidStep, terraceRiser, terraceMixLo, terraceMixHi, terraceDrop, terraceAt,
        terraceSpread;
    // scene: applied in order as one edit set
    std::vector<SceneOp> scene;
    // camera (the v0.1 start view: within reach of the surface, about 9 blocks)
    WorldPos camera{10.0, 10.0, 19.0};
    WorldPos look{16.0, 16.0, 15.0};
    // window
    int width = 1280, height = 720;
    std::optional<long> resizeFrame;
    int resizeWidth = 0, resizeHeight = 0;
    // view: the F2 buffer view (1 lit … 7 texture variant), the developer
    // views open at the start (dev_views.h), preview
    int bufferView = 1;
    std::bitset<kScreenCount> screens;
    std::bitset<kFeatureCount> features;
    bool preview = false;
    // render
    std::optional<float> anisotropy;  // cap on the block sampler's (1 = off)
    bool variants = true;
    bool cull = true;  // render.cull: false turns view-frustum culling off (A/B)
    bool glassFrames = true;
    float momentBias = 5e-4f;  // as OitSettings
    FaceOrder faceOrder;
    int oitView = 0;
    // render.slopeNormals: [start, end] (v0.2.15 step d2): LightingSettings'
    // slopeStart and slopeEnd.
    std::optional<std::array<float, 2>> slopeNormals;
    std::optional<HazeSettings> haze;  // render.haze: {full, scale, tint, blur}, each optional (v0.2.15)
    Mesher mesher = Mesher::Greedy;
    std::optional<SoakParams> soak;  // render.soak (v0.2.6)
    bool poolInHost = false;         // render.poolMemory "host": pool buffers in host-visible memory (the A/B)
    int moveEvery = 0;  // render.moveEvery: move the world's mesh to a new pool range every n frames (0: never; tests)
    // tools
    int patch = 1;
    bool consume = false;
    // events and length
    std::vector<ScenarioEvent> events;  // sorted by frame (stable)
    std::optional<long> frames;
    // checks
    std::vector<AbsorbanceCase> absorbance;


    // How many frames to run: `frames` if given; otherwise, when capturing,
    // 20 past the last event (60 past a resize, so the new size settles), at
    // least 60; otherwise unlimited (interactive).
    std::optional<long> runFrames(bool capturing) const;
};

// Parses a scenario. `include` (a path relative to the including file) loads
// another scenario first; this file's fields then override it — a whole
// top-level field at a time, except `scene`, which appends, and `view`,
// `render`, `tools`, `window` and `camera`, which override field by field.
// Returns nullopt with a message naming the offending field on error.
std::optional<Scenario> loadScenario(const std::string& path, std::string& error);
std::optional<Scenario> parseScenario(std::string_view text, const std::string& directory, std::string& error);

// The scene as one edit set (missing block types are skipped with a warning
// in `warnings`).
EditSet sceneEdits(const Scenario& s, const BlockRegistry& registry, std::vector<std::string>& warnings);

// Named key → GLFW key code: a–z, 0–9, F1–F12 (nullopt otherwise).
std::optional<int> keyFromName(std::string_view name);
