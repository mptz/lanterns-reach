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
#include "sun.h"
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
    // "terra": Terra's terrain around the camera (v0.2.12, "toy" before v0.2.44; 2D everywhere,
    // drawn as blocks at each tile's spacing), from this seed (ASCII)
    std::string seed = "lantern";
    // world.randomSeed: a new seed each run, in place of `seed` (a ULID,
    // logged at the start so the run can be repeated with it; the default
    // start).
    bool randomSeed = false;
    // The rungs (surveyor.h; octree stage 4b, replacing v0.2.14's terrain.rungs):
    // terrain.rungRadius (every band from it), handover (the 2D's), reach3D.
    std::optional<double> rungRadius, handover, reach3D;  // terrain.rungRadius, handover, reach3D (octree stage 4b)
    // terrain.farPixels (v0.2.15 step d): SurveyorRules::farPixels.
    std::optional<double> farPixels;
    // terrain.fineReach (octree step 5b): SurveyorRules::fineReach.
    std::optional<double> fineReach;
    // terrain.splitLead (octree, unified nodes stage 4): SurveyorRules::splitLead.
    std::optional<double> splitLead;
    // terrain.levelKFar (octree step 6b): SurveyorRules::levelKFar.
    std::optional<double> levelKFar;
    // terrain.sweepRays (octree step 6d): SurveyorRules::sweepRays.
    std::optional<int> sweepRays;
    // terrain.blockSpacingMax (v0.2.15): SurveyorRules::blockSpacingMax.
    std::optional<std::int64_t> blockSpacingMax;
    // terrain.gains (v0.2.15, to judge by eye): `landmass`'s gain per tier,
    // {"near", "far"}, each in (0, 1]; unset: the defaults (terra::Tuning,
    // in Tier's order).
    std::array<std::optional<double>, 2> gains;
    // terrain.caveAbundance (v0.2.15 as caveFloor; v0.2.42 g3): the crust's
    // deep floor, caves cutting where the caves field is under −it; in [−1, 1].
    std::optional<double> caveAbundance;
    // terrain.layers, terrain.stoneLine (v0.2.42 c, g1; terra::SoilTuning,
    // to judge by eye): per layer (soil, subsoil, gravel, top down),
    // [thickness, start, end]: its thickness on flat ground (units, [0, 16])
    // and the slopes it thins over (degrees, 0 ≤ start < end ≤ 90); the
    // stone line ([height, noise, blend] units, noise ≥ 0, blend > 0).
    std::array<std::optional<std::array<double, 3>>, 3> layers;
    // terrain.taper, terrain.scree (v0.2.42 g2): the weight of horizontal
    // distance in the distance to the nearest surface point (above 1, to 16)
    // and the gravel at the foot of steep ground (units, [0, 16]).
    std::optional<double> taper, scree;
    std::optional<std::array<double, 3>> stoneLine;
    // terrain.erosion (v0.2.15 step h, terra::ErosionTuning): decay [0,
    // 0.999], at [−8, 8], spread (0, 8]; far, mid and near, each {floor,
    // max}, floor ≤ max (checked at tuning; far's max at most 1); each unset
    // keeps its default.
    std::optional<double> erosionDecay, erosionAt, erosionSpread;
    // contrast: an object keyed by landmass wavelength ("262144" down to
    // "4"), each d in [0, 1), coarsest first (index log₂(262144 / λ)).
    std::array<std::optional<double>, 17> erosionContrast;
    // terrain.mountains (v0.2.15 steps h and j, terra::MountainTuning):
    // height [0, 20000] (0: none), talus [0, 5000], strength [0, 1],
    // triggerHeight [0, 20000], triggerLevel [−1, 1], continentGain [0,
    // 20], continentLevel [−20000, 20000]; lift an integer in [0, 9].
    std::optional<double> mountainHeight, mountainTalus, mountainStrength, mountainTriggerHeight, mountainTriggerLevel,
        mountainContinentGain, mountainContinentLevel;
    std::optional<int> mountainLift;  // landmass's first octaves in M too, [0, 9]
    // terrain.terraces (v0.2.15 step h, terra::TerraceTuning; being tuned):
    // k [0, 4] (0: none), riser (0, 1], atF [−8, 8], spreadF (0, 8], atR
    // [−1, 2], spreadR (0, 2], decay [0, 0.999] (C's), top [4, 262144] (the
    // coarsest wavelength terraced), windingF three integers in [0, 3]
    // (landmass's thirds), windingR two (the ridged quarters), blend (0, 1]
    // (the styles' borders, in σ).
    std::optional<double> terraceK, terraceRiser, terraceAtF, terraceSpreadF, terraceAtR, terraceSpreadR, terraceDecay, terraceTop, terraceBlend;
    std::optional<std::array<int, 3>> terraceWindingF;
    std::optional<std::array<int, 2>> terraceWindingR;
    // scene: applied in order as one edit set
    std::vector<SceneOp> scene;
    // camera: no default view. The chunk world needs
    // `camera.pos` (loadScenario fails without it; test-scene.json gives
    // its overview); on Terra's terrain without it the start is
    // random, teleported as ? does (a random x and y within
    // Camera::kTeleportReach, standing on the surface at eye height).
    // Without `look`, it faces east, level.
    WorldPos camera{0.0, 0.0, 0.0};
    std::optional<WorldPos> look;
    bool cameraPosSet = false;  // camera.pos given (here or in an include)
    // window
    int width = 1280, height = 720;
    // window.fullscreen (v0.2.33): on the primary monitor, at its current
    // mode (no size), or at the video mode nearest this size (a mode change).
    bool fullscreen = false;
    int fullscreenWidth = 0, fullscreenHeight = 0;
    std::optional<long> resizeFrame;
    int resizeWidth = 0, resizeHeight = 0;
    // view: the F2 buffer view (1 lit … 7 texture variant), the developer
    // views open at the start (dev_views.h), preview
    int bufferView = 1;
    std::bitset<kScreenCount> screens;
    std::bitset<kFeatureCount> features;
    std::array<std::optional<std::size_t>, kScreenCount> tabs{};  // view.tabs: a screen's tab to select (dev_views.h tabsOf)
    bool preview = false;
    // render
    std::optional<float> anisotropy;  // cap on the block sampler's (1 = off)
    bool variants = true;
    bool ao = true;  // render.ao: voxel AO (render/voxel-ao; v0.2.45)
    bool cull = true;  // render.cull: false turns view-frustum culling off (A/B)
    bool glassFrames = true;
    float momentBias = 5e-4f;  // as OitSettings
    FaceOrder faceOrder;
    int oitView = 0;
    // render.slopeNormals: [start, end] (v0.2.15 step d2): LightingSettings'
    // slopeStart and slopeEnd.
    std::optional<std::array<float, 2>> slopeNormals;
    std::optional<HazeSettings> haze;  // render.haze: {full, scale, tint, blur}, each optional (v0.2.15)
    // render.sun (v0.2.17): {mode "fixed" or "moving", cycleMinutes, latitude, low}, each
    // optional (sun.h); unset, the sun moves.
    std::optional<SunSettings> sun;
    Mesher mesher = Mesher::Greedy;
    std::optional<SoakParams> soak;  // render.soak (v0.2.6)
    bool poolInHost = false;         // render.poolMemory "host": pool buffers in host-visible memory (the A/B)
    int moveEvery = 0;  // render.moveEvery: move the world's mesh to a new pool range every n frames (0: never; tests)
    // tools
    int patch = 1;
    bool consume = false;
    // events and length
    std::vector<ScenarioEvent> events;  // sorted by frame (stable)
    // Turns (octree step 6a: a turn's holes measured): from `frame` until
    // `until`, the camera's yaw turned by `degrees` a frame (+ to the left).
    struct Turn {
        long frame = 0, until = 0;
        double degrees = 0.0;
    };
    std::vector<Turn> turns;
    // Camera moves (v0.2.18 a): at `frame`, the camera stands at `pos`
    // looking at `look`, so one run can act at several places.
    struct CameraMove {
        long frame = 0;
        WorldPos pos{}, look{};
    };
    std::vector<CameraMove> cameraMoves;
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
