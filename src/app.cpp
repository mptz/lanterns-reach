#include "app.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <numbers>
#include <optional>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <GLFW/glfw3.h>

#include "alloc_count.h"
#include "dispenser_frame.h"
#include "dispenser_lifecycle.h"
#include "dispenser_system.h"
#include "app_input.h"
#include "block_mesh.h"
#include "chunk_world.h"
#include "dev_overlays.h"
#include "dev_views.h"
#include "game.h"
#include "harness_checks.h"
#include "log.h"
#include "quad_check.h"
#include "soak.h"
#include "sun.h"
#include "png_write.h"
#include "profiling.h"
#include "renderer.h"
#include "scene.h"
#include "surveyor_actor.h"
#include "surveyor_draw.h"
#include "telemetry.h"
#include "texture.h"
#include "tools.h"
#include "vk_context.h"

namespace {

// A ULID (ulid/spec): 48 bits of Unix milliseconds then 80 random bits, as
// 26 Crockford base-32 characters, most significant first. world.randomSeed's
// seed text (the seed is derived from the string, as from any other).
std::string ulid() {
    const auto ms = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
    std::random_device rd;
    const auto r32 = [&] { return static_cast<std::uint64_t>(rd()); };
    // 128 bits as hi:lo, timestamp in hi's top 48.
    std::uint64_t hi = (ms & 0xffffffffffffull) << 16 | (r32() & 0xffffu);
    std::uint64_t lo = r32() << 32 | r32();
    static constexpr char kAlphabet[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
    std::string out(26, '0');
    for (int i = 25; i >= 0; --i) {  // 5 bits a character from the bottom; the first takes the top 3
        out[static_cast<std::size_t>(i)] = kAlphabet[lo & 31u];
        lo = lo >> 5 | (hi & 31u) << 59;
        hi >>= 5;
    }
    return out;
}

constexpr double kMouseSensitivity = 0.0025;  // radians per pixel; chosen by eye (rebindable sensitivity later)

// The frame's phases on the frame thread (frame.phase.*, frame.slow.*): the
// loop's own, then drawFrame's (Renderer::DrawPhases).
constexpr std::array<const char*, 15> kFramePhases{"top",  "input",    "simulation", "meshing", "terrain", "ui",     "draw",   "end",
                                                   "draw_wait", "draw_readback", "draw_acquire", "draw_install", "draw_record",
                                                   "draw_submit", "draw_present"};
constexpr double kSlowFrameUs = 20'000.0;  // a missed vsync at 60 Hz

// The engine loop's metrics (the renderer and the soak register their own).
struct EngineMetrics {
    telemetry::StatId frameUs, rebuildUs, mergeUs, sampleUs, sweepUs, terrainUpdateUs;
    telemetry::StatId terrainTurnUs;  // the terrain's whole turn (v0.2.32 a: the update, the draw pass, validation)
    telemetry::StatId terrainTurnWaitUs;  // v0.2.32 b: the frame's wait for a turn, less the turn
    telemetry::StatId terrainLagFrames;   // v0.2.32 c: frames from a turn's mail posted to its output taken
    // v0.2.32 g: the frame thread's time handing the terrain off (post and
    // take; in lockstep the turn too), and a turn's mail's wait to start.
    telemetry::StatId terrainHandOffUs, terrainStartWaitUs;
    telemetry::StatId terrainStageUs;  // the frame thread staging the terrain's uploads (Renderer::submitMesh)
    // The frame's phases (attributing slow frames): each frame's, and those of
    // the frame before each slow one (an interval over kSlowFrameUs), by
    // FramePhase; and the slow frames counted by the phase that took longest.
    std::array<telemetry::StatId, 15> phaseUs, slowPhaseUs;
    std::array<telemetry::CounterId, 15> slowLongest;
    telemetry::StatId planUs, requestToMadeUs, frontierScanUs;  // the terrain's plans, requests and frontier scans
    telemetry::StatId installUs, installFrameUs, installsFrame;  // each result's install, and a frame's (v0.2.22 d)
    // v0.2.31 g: results completed awaiting install (a frame's end); the
    // hand-back's frees and their time, a build call.
    telemetry::StatId awaitingInstall, handBackUs, handedBack;
    telemetry::StatId runnableFrame;  // v0.2.31 g: the runnable set a pull scans, each frame
    telemetry::StatId validateUs;  // --validate-every
    telemetry::CounterId plans;
    // The build's goal actors (v0.2.22 b): requests run, withdrawn before
    // running (by the plan), abandoned with them, results dropped at install.
    telemetry::CounterId requests, withdrawn, abandoned, dropped;
    telemetry::CounterId requestUs, droppedUs;  // their turns' time, and the dropped ones' (wasted work; v0.2.25 b)
    // The goals tab (v0.2.25 d): the goal source's goal actors by state
    // (registered, not yet freed) and its totals; the Dispenser's batches
    // and empty pulls; reclamation's G, pending cleanups, the oldest one's
    // age, retired and freed.
    telemetry::GaugeId goalsPending, goalsRunnable, goalsRunning, goalsCompleted, goalsAbandoned;
    telemetry::CounterId goalsRegistered, goalsRun, goalsCompletedTotal, goalsAbandonedUnrun, goalsAbandonedRun, goalsFreed;
    telemetry::CounterId batches, emptyPulls;
    telemetry::GaugeId grace, reclaimPending, mostPending, oldestGraces, oldestUs;
    telemetry::CounterId retired, freed;
    telemetry::CounterId rebuilds, allocs, growths;
    telemetry::GaugeId faces, poolRanges, poolBuffers, poolOccupancy, poolContiguity, memoryUsage, memoryBudget;
    telemetry::GaugeId wanted;                           // the terrain's wanted set
    telemetry::GaugeId uncovered, uncoveredMax, uncoveredLeafUpdates, uncoveredUpdates;  // --count-uncovered
    std::array<telemetry::GaugeId, 3> uncoveredMaxByStratum;                         // underground, surface, sky
    std::array<telemetry::GaugeId, kWhyCount> madeBy;    // chunks made, by what wanted them
    // The sub-cubes and probes (octree step 5): drawn coarse, drawn fine,
    // probes standing, nodes' meshes held; switches to fine and probes seen
    // since the start.
    telemetry::GaugeId subCoarse, subFine, subLocked, subBytes, probes, subProbes, held, switches, coarsened, backoffs, probesSeen;
    static EngineMetrics registerAll() {
        telemetry::Registry& r = telemetry::registry();
        // Frame time over 60, 30, 15 and 10 fps (attic/stats.md; the last
        // two for generation's stalls, v0.2.20 f).
        return {.frameUs = r.stat("engine.frame_us", "us", {16'667, 33'333, 66'667, 100'000}),
                .rebuildUs = r.stat("mesh.rebuild_us", "us"),
                .mergeUs = r.stat("telemetry.merge_us", "us"),
                .sampleUs = r.stat("terrain.sample_requests_us", "us"),
                .sweepUs = r.stat("terrain.sweep_us", "us"),
                // The update's time within each Surveyor turn (planning and
                // the build's registration and installs; on the urgent worker
                // from v0.2.32, the frame thread's before), the whole turn's,
                // the frame's wait for a turn less the turn (lockstep and
                // startup only), the turns' lag, and the frame thread's time
                // handing the terrain off (the post and the take).
                .terrainUpdateUs = r.stat("terrain.update_us", "us"),
                .terrainTurnUs = r.stat("terrain.turn_us", "us"),
                .terrainTurnWaitUs = r.stat("terrain.turn_wait_us", "us"),
                .terrainLagFrames = r.stat("terrain.turn_lag_frames", "frames"),
                .terrainHandOffUs = r.stat("terrain.hand_off_us", "us"),
                .terrainStartWaitUs = r.stat("terrain.turn_start_wait_us", "us"),
                .terrainStageUs = r.stat("terrain.stage_us", "us"),
                .planUs = r.stat("terrain.plan_us", "us"),
                .requestToMadeUs = r.stat("terrain.request_to_made_us", "us"),
                .frontierScanUs = r.stat("terrain.frontier_scan_us", "us"),
                .installUs = r.stat("terrain.install_us", "us"),
                .installFrameUs = r.stat("terrain.install_frame_us", "us"),
                .installsFrame = r.stat("terrain.installs_frame", "count"),
                .awaitingInstall = r.stat("terrain.awaiting_install", "count"),
                .handBackUs = r.stat("goals.hand_back_us", "us"),
                .handedBack = r.stat("goals.handed_back", "count"),
                .runnableFrame = r.stat("goals.runnable_frame", "goal actors"),
                .validateUs = r.stat("terrain.validate_us", "us"),
                .plans = r.counter("terrain.plans", "count"),
                .requests = r.counter("terrain.build.run", "count"),
                .withdrawn = r.counter("terrain.build.withdrawn", "count"),
                .abandoned = r.counter("terrain.build.abandoned", "count"),
                .dropped = r.counter("terrain.build.dropped", "count"),
                .requestUs = r.counter("terrain.build.run_us", "us"),
                .droppedUs = r.counter("terrain.build.dropped_us", "us"),
                .goalsPending = r.gauge("goals.pending", "goal actors"),
                .goalsRunnable = r.gauge("goals.runnable", "goal actors"),
                .goalsRunning = r.gauge("goals.running", "goal actors"),
                .goalsCompleted = r.gauge("goals.completed", "goal actors"),
                .goalsAbandoned = r.gauge("goals.abandoned", "goal actors"),
                .goalsRegistered = r.counter("goals.total.registered", "count"),
                .goalsRun = r.counter("goals.total.run", "count"),
                .goalsCompletedTotal = r.counter("goals.total.completed", "count"),
                .goalsAbandonedUnrun = r.counter("goals.total.abandoned_unrun", "count"),
                .goalsAbandonedRun = r.counter("goals.total.abandoned_run", "count"),
                .goalsFreed = r.counter("goals.total.freed", "count"),
                .batches = r.counter("dispenser.batches", "count"),
                .emptyPulls = r.counter("dispenser.empty_pulls", "count"),
                .grace = r.gauge("reclaim.grace", "G"),
                .reclaimPending = r.gauge("reclaim.pending", "cleanups"),
                .mostPending = r.gauge("reclaim.most_pending", "cleanups"),
                .oldestGraces = r.gauge("reclaim.oldest_graces", "grace periods"),
                .oldestUs = r.gauge("reclaim.oldest_us", "us"),
                .retired = r.counter("reclaim.retired", "count"),
                .freed = r.counter("reclaim.freed", "count"),
                .rebuilds = r.counter("mesh.rebuilds", "count"),
                .allocs = r.counter("mesh.alloc.count", "count"),
                .growths = r.counter("mesh.alloc.growth", "count"),
                .faces = r.gauge("mesh.faces", "count"),
                .poolRanges = r.gauge("pool.ranges", "count"),
                .poolBuffers = r.gauge("pool.buffers", "count"),
                .poolOccupancy = r.gauge("pool.occupancy", "ratio"),
                .poolContiguity = r.gauge("pool.contiguity_worst", "ratio"),
                .memoryUsage = r.gauge("render.memory.device_usage", "bytes"),
                .memoryBudget = r.gauge("render.memory.device_budget", "bytes"),
                .wanted = r.gauge("terrain.wanted", "chunks"),
                .uncovered = r.gauge("terrain.uncovered.now", "leaves"),
                .uncoveredMax = r.gauge("terrain.uncovered.max", "leaves"),

                .uncoveredLeafUpdates = r.gauge("terrain.uncovered.leaf_updates", "leaves"),
                .uncoveredUpdates = r.gauge("terrain.uncovered.updates", "updates"),
                .uncoveredMaxByStratum = {r.gauge("terrain.uncovered.max_underground", "leaves"),
                                          r.gauge("terrain.uncovered.max_surface", "leaves"),
                                          r.gauge("terrain.uncovered.max_sky", "leaves")},
                .madeBy = {r.gauge("terrain.made_by.eager", "chunks"),
                           r.gauge("terrain.made_by.swap", "chunks"),
                           r.gauge("terrain.made_by.probe", "chunks"), r.gauge("terrain.made_by.sample2d", "chunks"),
                           r.gauge("terrain.made_by.sample3d", "chunks"), r.gauge("terrain.made_by.sweep", "chunks"),
                           r.gauge("terrain.made_by.untagged", "chunks")},
                .subCoarse = r.gauge("terrain.subcubes.coarse", "sub-cubes"),
                .subFine = r.gauge("terrain.subcubes.fine", "sub-cubes"),
                .subLocked = r.gauge("terrain.subcubes.locked", "sub-cubes"),
                .subBytes = r.gauge("terrain.subcubes.bytes", "bytes"),
                .probes = r.gauge("terrain.probes", "probes"),
                .subProbes = r.gauge("terrain.subcubes.probe", "sub-cubes"),
                .held = r.gauge("terrain.held", "nodes"),
                .switches = r.gauge("terrain.switches", "sub-cubes"),
                .coarsened = r.gauge("terrain.coarsened", "sub-cubes"),
                .backoffs = r.gauge("terrain.backoffs", "sub-cubes"),
                .probesSeen = r.gauge("terrain.probes_seen", "probes")};
    }
};

static_assert(SurveyorDraw::kTerrain2D == Renderer::kTerrain2D && SurveyorDraw::kTerrainInReach == Renderer::kTerrainInReach &&
                  SurveyorDraw::kTerrain2DProbe == Renderer::kTerrain2DProbe,
              "the terrain kinds' bits (octree step 6a)");

// --gpu-report: each timed pass's mean over the run window (after the warm-up).
void gpuReport() {
    const telemetry::Registry& reg = telemetry::registry();
    if (reg.frames() <= static_cast<std::uint64_t>(telemetry::kRunWarmupFrames)) {
        LOG_INFO(Render, "gpu report: no timed frames after the %ld-frame warm-up", telemetry::kRunWarmupFrames);
        return;
    }
    double total = 0.0;
    bool first = true;
    for (std::uint32_t i = 0; i < reg.size(); ++i) {
        const std::string& name = reg.name(i);
        // Each pass (the blur's as one), summed; not the sum the renderer
        // also records (render.gpu.all_passes_us), which would count twice.
        if (name.rfind("render.gpu.", 0) != 0 || name == "render.gpu.all_passes_us") continue;
        const telemetry::Summary& h = reg.window(telemetry::StatId{i}, telemetry::Window::Run);
        if (h.count() == 0) continue;  // a pass this run didn't have (lines without wireframe)
        if (first) LOG_INFO(Render, "gpu report: mean over %llu frames (after %ld warm-up)", static_cast<unsigned long long>(h.count()),
                            telemetry::kRunWarmupFrames);
        first = false;
        const double ms = h.mean() * 1e-3;
        total += ms;
        const std::string pass = name.substr(11, name.size() - 11 - 3);  // render.gpu.<pass>_us
        LOG_INFO(Render, "  %-12s %7.3f ms", pass.c_str(), ms);
    }
    if (first) LOG_INFO(Render, "gpu report: no timed passes (no timestamp support)");
    else LOG_INFO(Render, "  %-12s %7.3f ms", "total", total);
    // --count-fragments: each draw group's fragments shaded per screen pixel.
    double fragments = 0.0;
    for (std::uint32_t i = 0; i < reg.size(); ++i) {
        const std::string& name = reg.name(i);
        if (name.rfind("render.fragments.", 0) != 0) continue;
        const telemetry::Summary& h = reg.window(telemetry::StatId{i}, telemetry::Window::Run);
        if (h.count() == 0) continue;
        if (fragments == 0.0) LOG_INFO(Render, "fragments shaded per pixel, mean:");
        const double perPixel = std::max(h.mean() * 1e-3, 1e-9);
        fragments += perPixel;
        LOG_INFO(Render, "  %-22s %6.3f", name.substr(17).c_str(), perPixel);
    }
    if (fragments > 0.0) LOG_INFO(Render, "  %-22s %6.3f", "total", fragments);
}

DebugView stepView(DebugView v, int step) {
    const int i = (static_cast<int>(v) - 1 + step + kDebugViewCount) % kDebugViewCount;
    return static_cast<DebugView>(i + 1);
}

}  // namespace

// Fullscreen on the primary monitor (v0.2.33): at its current mode, or
// (`width` × `height`) the video mode nearest; the window itself made
// GLFW's monitor window, which asks the compositor to let it bypass
// (_NET_WM_BYPASS_COMPOSITOR on X11).
struct FullscreenMode {
    GLFWmonitor* monitor = nullptr;
    int width = 0, height = 0, refresh = 0;
};
FullscreenMode fullscreenMode(int width, int height) {
    FullscreenMode m;
    m.monitor = glfwGetPrimaryMonitor();
    if (!m.monitor) return m;
    const GLFWvidmode* cur = glfwGetVideoMode(m.monitor);
    if (!cur) return {};
    m.width = width > 0 ? width : cur->width;
    m.height = height > 0 ? height : cur->height;
    m.refresh = cur->refreshRate;
    return m;
}

void logWindow(GLFWwindow* window) {
    int w = 0, h = 0;
    glfwGetFramebufferSize(window, &w, &h);
    if (GLFWmonitor* mon = glfwGetWindowMonitor(window)) {
        const GLFWvidmode* mode = glfwGetVideoMode(mon);
        LOG_INFO(Engine, "window: fullscreen on %s, %dx%d at %d Hz", glfwGetMonitorName(mon), w, h, mode ? mode->refreshRate : 0);
    } else {
        LOG_INFO(Engine, "window: %dx%d, windowed", w, h);
    }
}

int run(const RunOptions& opt, const Scenario& sc, bool validation, const BlockRegistry& registry) {
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
    const bool startFullscreen = opt.fullscreen || sc.fullscreen;
    const int windowW = opt.windowSize ? opt.windowSize->first : sc.width, windowH = opt.windowSize ? opt.windowSize->second : sc.height;
    const int fullW = opt.fullscreenMode ? opt.fullscreenMode->first : sc.fullscreenWidth;
    const int fullH = opt.fullscreenMode ? opt.fullscreenMode->second : sc.fullscreenHeight;
    FullscreenMode full;
    if (startFullscreen) {
        full = fullscreenMode(fullW, fullH);
        if (!full.monitor) LOG_WARN(Engine, "window: no monitor for fullscreen; windowed");
        else glfwWindowHint(GLFW_REFRESH_RATE, full.refresh);
    }
    GLFWwindow* window = full.monitor ? glfwCreateWindow(full.width, full.height, "Beacon " BEACON_VERSION, full.monitor, nullptr)
                                      : glfwCreateWindow(windowW, windowH, "Beacon " BEACON_VERSION, nullptr, nullptr);
    if (!window) throw std::runtime_error("glfwCreateWindow failed");
    logWindow(window);
    // The window to come back to from fullscreen (F11): the scenario's size,
    // or where it was when it went fullscreen.
    int windowedX = 100, windowedY = 100, windowedW = windowW, windowedH = windowH;

    App state;
    IntentionLayer intentions(Hand::Right);
    state.intentions = &intentions;
    state.mouseOff = opt.noMouse;
    installInputCallbacks(window, &state);
    setCapture(window, true);

    FrameOptions frameOpts;
    frameOpts.view = static_cast<DebugView>(sc.bufferView);
    // The developer views (dev_views.h): the scenario's screens and features
    // at the start; the keys and the launcher toggle them after.
    DevViews views{.screens = sc.screens, .features = sc.features};
    views.pendingTab = sc.tabs;
    frameOpts.variants = sc.variants;
    frameOpts.light.ao = sc.ao && !opt.noAo;
    frameOpts.cull = sc.cull;
    frameOpts.oit.glassFrames = sc.glassFrames;
    frameOpts.oit.momentBias = sc.momentBias;
    frameOpts.oit.view = sc.oitView;
    if (sc.haze) frameOpts.haze = *sc.haze;
    if (sc.slopeNormals) {
        frameOpts.light.slopeStart = (*sc.slopeNormals)[0];
        frameOpts.light.slopeEnd = (*sc.slopeNormals)[1];
    }
    FaceOrder order = sc.faceOrder;
    const std::optional<long> runFrames = sc.runFrames(!opt.capture.empty());
    bool reorder = false;
    bool captureRequested = false;
    int rc = 0;
    AbsorbanceCheck check(opt.checkAbsorbance ? sc.absorbance : std::vector<AbsorbanceCase>{});
    SeenCheck seenCheck;
    int seenRc = 0;
    if (opt.checkAbsorbance) {
        frameOpts.oit.glassFrames = false;  // this checks the VOLUME integral; frames add surface absorbance
        if (sc.absorbance.empty()) {
            LOG_ERROR(Engine, "--check-absorbance: the scenario has no checks.absorbance cases");
            glfwDestroyWindow(window);
            return 1;
        }
    }
    if (opt.checkQuads) {  // a device and a dispatch, no frames
        bool ok = false;
        {
            VkContext ctx(window, validation);
            ok = checkQuadUnpacking(ctx);
            ctx.device.waitIdle();
        }
        glfwDestroyWindow(window);
        if (const std::uint32_t errors = validationStats().errors.load(); errors > 0) {
            LOG_ERROR(Engine, "%u validation error(s) reported", errors);
            return 1;
        }
        return ok ? 0 : 1;
    }
    {
        VkContext ctx(window, validation);
        // render.anisotropy: cap the block sampler's anisotropy (1 = off), for A/B timing.
        if (sc.anisotropy) ctx.maxSamplerAnisotropy = *sc.anisotropy <= 1.0f ? 0.0f : std::min(ctx.maxSamplerAnisotropy, *sc.anisotropy);
        LOG_INFO(Render, "block sampler anisotropy: %s",
                 ctx.maxSamplerAnisotropy >= 1.0f ? std::to_string(std::min(kMaxAnisotropy, ctx.maxSamplerAnisotropy)).c_str() : "off");
        // The app's GLFW callbacks are set above, so ImGui chains after them.
        Renderer renderer(ctx, registry);
        if (opt.countFragments) renderer.countFragments();
        renderer.setPoolShape(sc.poolInHost, sc.soak ? sc.soak->poolBufferKiB * 1024ull : 0);  // render.poolMemory, render.soak
        if (!opt.fault.empty() && opt.fault != "timeline-wait" && opt.fault != "upload-over-budget" && opt.fault != "dead-record" &&
            opt.fault != "older-descriptor" && opt.fault != "device-lost")
            throw std::runtime_error("--inject-fault: unknown fault " + opt.fault);
        std::optional<Soak> soak;
        if (sc.soak) soak.emplace(*sc.soak);
        std::optional<WorldMesh> lastWorld;  // the world's last mesh (the soak's template)
        telemetry::Registry& reg = telemetry::registry();
        const EngineMetrics metrics = [] {
            EngineMetrics m = EngineMetrics::registerAll();
            telemetry::Registry& r = telemetry::registry();
            for (std::size_t i = 0; i < kFramePhases.size(); ++i) {
                m.phaseUs[i] = r.stat((std::string("frame.phase.") + kFramePhases[i] + "_us").c_str(), "us");
                m.slowPhaseUs[i] = r.stat((std::string("frame.slow.") + kFramePhases[i] + "_us").c_str(), "us");
                m.slowLongest[i] = r.counter((std::string("frame.slow.longest.") + kFramePhases[i]).c_str(), "frames");
            }
            return m;
        }();
        // The frame's phases as they pass (seconds, by kFramePhases), and the
        // last whole frame's.
        std::array<double, 15> phaseNow{}, phaseLast{};
        double phaseMark = glfwGetTime();
        auto endPhase = [&](std::size_t i) {
            const double t = glfwGetTime();
            phaseNow[i] = t - phaseMark;
            phaseMark = t;
        };
        std::uint64_t allocsSeen = alloc_count::count(), growthsSeen = alloc_count::growths();
        [[maybe_unused]] const telemetry::StatId uploadBytes{*reg.find("mesh.upload.bytes")};  // the renderer's (a Tracy plot)
        state.renderer = &renderer;
        DevUi::setMouseEnabled(!state.captured);

        ChunkWorld chunkWorld(registry);  // generator "empty": all air; the scene goes on top
        chunkWorld.setMesher(sc.mesher);
        {
            std::vector<std::string> warnings;
            chunkWorld.applyBulk(sceneEdits(sc, registry, warnings));
            for (const std::string& w : warnings) LOG_WARN(Scenario, "%s", w.c_str());
        }
        WorldQuery& world = chunkWorld;  // everything below goes through the WorldQuery API
        Game game = makeGame(world, registry, sc);
        std::set<ChunkId> meshedChunks;  // the renderer keeps one mesh per chunk (one, until v0.2.52)
        std::optional<std::uint64_t> lightsGeneration;  // the world generation the lights were built from
        std::optional<WorldMesh> pendingMesh;  // built, not yet staged
        std::uint64_t meshVersion = 0, pendingVersion = 0;
        double poolSampledAt = -1.0;
        std::vector<PointLight> lights;
        bool lampOn = false;  // L: the camera's lamp
        // ?: random each run; a scripted run's the same every time.
        std::mt19937_64 teleportRng(sc.events.empty() ? std::random_device{}() : 2026120501u);
        FiredLog firedLog;

        Camera camera;
        camera.position = sc.camera;
        camera.lookAt(sc.look ? *sc.look : sc.camera + glm::dvec3{100.0, 0.0, 0.0});  // without a look: east, level

        // Terra's terrain (world.generator "terra", "toy" before v0.2.44; v0.2.12): marked out
        // around the camera, its 2D built in full before the first frame and
        // its 3D from then on (by free-running workers, or in lockstep within
        // kTerrainBudgetMs a frame); marked out again as the camera moves;
        // every node meshed, uploaded within the staging budget a
        // frame at a time; what is drawn follows what is installed
        // (render_items.h).
        constexpr double kTerrainBudgetMs = 4.0;
        // The terrain: the Surveyor and, beside it, its render items (stage 3a).
        // The Dispenser (v0.2.23 b; System its root): before the Surveyor, so
        // it outlives it (the terrain's source deregisters as it goes).
        // (v0.2.23 c: its one worker in lockstep, with --lockstep; v0.2.31:
        // free-running workers otherwise; started here, destroyed as this
        // goes: dispenser_lifecycle.h.)
        const int workers = opt.lockstep ? 1 : opt.workers > 0 ? opt.workers : dispenser::defaultWorkers(std::thread::hardware_concurrency());
        const dispenser::Run dispenserRun(opt.lockstep ? dispenser::Mode::Lockstep : dispenser::Mode::Free, workers,
                                          opt.lockstep ? 0 : opt.workerNice);
        LOG_INFO(Engine, "dispenser: %s, %d worker%s%s", opt.lockstep ? "lockstep" : "free-running", workers, workers == 1 ? "" : "s",
                 !opt.lockstep && dispenser::workerNice() > 0 ? (" at nice " + std::to_string(dispenser::workerNice())).c_str() : "");
        // The workers' duty cycles (v0.2.35): the share of each frame's time
        // each spent in turns, per pool worker, the pool's mean, and the
        // urgent worker's (the F1 goals tab's Dispenser table).
        struct {
            std::vector<telemetry::StatId> worker;
            telemetry::StatId pool, urgent;
            dispenser::Busy last;
        } busy;
        {
            telemetry::Registry& r = telemetry::registry();
            busy.last = dispenser::busy();
            for (std::size_t i = 0; i < busy.last.poolSeconds.size(); ++i)
                busy.worker.push_back(r.stat(("dispenser.worker" + std::to_string(i) + ".busy_pct").c_str(), "%"));
            busy.pool = r.stat("dispenser.pool.busy_pct", "%");
            busy.urgent = r.stat("dispenser.urgent.busy_pct", "%");
        }
        auto recordBusy = [&](telemetry::Registry& r) {
            const dispenser::Busy now = dispenser::busy();
            const double span = now.at - busy.last.at;
            if (span <= 0.0) return;
            auto pct = [&](double from, double to) { return static_cast<std::uint64_t>(std::clamp(100.0 * (to - from) / span, 0.0, 100.0) + 0.5); };
            double sum = 0;
            for (std::size_t i = 0; i < now.poolSeconds.size() && i < busy.worker.size(); ++i) {
                r.record(busy.worker[i], pct(busy.last.poolSeconds[i], now.poolSeconds[i]));
                sum += now.poolSeconds[i] - busy.last.poolSeconds[i];
            }
            if (!now.poolSeconds.empty())
                r.record(busy.pool, pct(0.0, sum / static_cast<double>(now.poolSeconds.size())));
            if (dispenser::urgentWorker()) r.record(busy.urgent, pct(busy.last.urgentSeconds, now.urgentSeconds));
            busy.last = now;
        };
        std::optional<Surveyor> terrainSurveyor;
        SurveyorDraw* terrainView = nullptr;  // the Surveyor's draw (attic/surveyor-overhaul.md stage 5a)
        // The totals as of the last frame, for the goals tab's counters (v0.2.25 d).
        GoalSource::Totals goalsLast;
        struct {
            std::uint64_t batches = 0, emptyPulls = 0, retired = 0, freed = 0;
        } dispenserLast;
        std::string worldSeed;  // the terrain's (world.seed, or the run's random one)
        SurveyorRules terrainRules;  // terrain.rungRadius, handover and reach3D, then the F3 Terrain tab
        std::deque<SurveyorDraw::Upload> terrainQueue;
        bool terrainStaged = false;  // logged once, when the first whole plan's meshes are all staged
        long uncoveredFirst = -1, uncoveredLast = -1;  // --count-uncovered: the first and last frames with holes
        long validateBroken = 0;                       // --validate-every: invariant lines broken, over the run
        long pausedRequests = 0;                       // requests run while the terrain's making is paused (none, v0.2.23 e)
        SurveyorDraw::Stats terrainTotals;  // 3D chunks meshed, over every pass
        std::vector<TerrainNodeId> terrainDrawn;  // the drawn nodes, for Right Alt+N
        // World time (one world per engine for now): seconds since the run
        // began, or (--fixed-clock) the frame count at 60 a second. The terrain
        // and the sun run on it.
        long worldFrame = 0;
        const double worldStart = glfwGetTime();
        auto worldNow = [&] { return opt.fixedClock ? static_cast<double>(worldFrame) / 60.0 : glfwGetTime() - worldStart; };
        Sun sun(sc.sun.value_or(SunSettings{}));  // render.sun; moving unless a scenario fixes it
        // The terrain's turn as a batch (v0.2.32 a): the frame gathers the
        // next mail (the frame's signals and settings), posts it once a frame
        // with the viewpoint, the time and the renderer's installs, and
        // applies and records the output whole.
        SurveyorDraw::Mail terrainNext;
        bool terrainSettled = false;  // as of the last turn
        SurveyorDraw::Report terrainReport;  // the last turn's
        // (v0.2.32 b, c) Posted to the Surveyor's actor, its turn on the
        // urgent worker. Free-running the frame never waits: it takes what
        // has finished, then posts (the turn runs beside the rest of the
        // frame). In lockstep it posts and waits (the turn handed over), and
        // at startup it waits either way. While System has the actor halted
        // (paused) nothing comes back and the mail waits, merged with the
        // next.
        std::optional<SurveyorActor> terrainActor;
        auto postTerrain = [&](double budgetMs, double budget3DMs, bool draw) {
            SurveyorDraw::Mail mail = std::exchange(terrainNext, {});
            mail.viewpoint = camera.position;
            mail.budgetMs = budgetMs;
            mail.budget3DMs = budget3DMs;
            mail.now = worldNow();
            mail.installs = renderer.takeInstalls();
            mail.draw = draw;
            mail.frame = worldFrame;
            terrainActor->post(std::move(mail));
        };
        // A turn's output recorded, its uploads queued; `waitedS`, the frame's
        // wait for it (none: taken as it stood).
        auto recordTerrain = [&](SurveyorDraw::Output& out, std::optional<double> waitedS) {
            reg.record(metrics.terrainTurnUs, telemetry::microseconds(out.report.turnMs / 1000.0));
            if (waitedS) reg.record(metrics.terrainTurnWaitUs, telemetry::microseconds(std::max(0.0, *waitedS - out.report.turnMs / 1000.0)));
            reg.record(metrics.terrainLagFrames, static_cast<std::uint64_t>(std::max(0L, worldFrame - out.report.mailFrame)));
            terrainReport = out.report;
            const SurveyorDraw::Report& r = terrainReport;
            for (SurveyorDraw::Upload& u : out.uploads) terrainQueue.push_back(std::move(u));
            terrainSettled = r.settled;
            reg.record(metrics.terrainUpdateUs, telemetry::microseconds(r.updateMs / 1000.0));
            const SurveyorDraw::Stats& st = r.stats;
            if (dispenser::state() == dispenser::SystemState::Paused) pausedRequests += st.build.requests;
            terrainTotals.chunks += st.chunks;
            terrainTotals.chunkQuads += st.chunkQuads;
            terrainTotals.chunkMeshMs += st.chunkMeshMs + st.subCubeMs;
            terrainTotals.subCubeMs += st.subCubeMs;
            if (st.planned) {
                reg.add(metrics.plans);
                reg.record(metrics.planUs, telemetry::microseconds(st.plan.milliseconds / 1000.0));
            }
            if (st.frontierScanned) reg.record(metrics.frontierScanUs, telemetry::microseconds(st.frontierMs / 1000.0));
            for (const auto& [c, n] : {std::pair{metrics.requests, st.build.requests}, std::pair{metrics.withdrawn, st.build.withdrawn},
                                       std::pair{metrics.abandoned, st.build.abandoned},
                                       std::pair{metrics.dropped, st.build.dropped}})
                if (n > 0) reg.add(c, static_cast<std::uint64_t>(n));
            for (const auto& [c, ms] : {std::pair{metrics.requestUs, st.build.milliseconds}, std::pair{metrics.droppedUs, st.build.droppedMs}})
                if (ms > 0) reg.add(c, telemetry::microseconds(ms / 1000.0));
            if (!st.build.installUs.empty()) {
                std::uint64_t frameUs = 0;
                for (std::uint32_t us : st.build.installUs) reg.record(metrics.installUs, us), frameUs += us;
                reg.record(metrics.installFrameUs, frameUs);
                reg.record(metrics.installsFrame, st.build.installUs.size());
            }
            reg.record(metrics.awaitingInstall, r.awaitingInstall);
            if (st.build.handedBack > 0) {
                reg.record(metrics.handBackUs, st.build.handBackUs);
                reg.record(metrics.handedBack, static_cast<std::uint64_t>(st.build.handedBack));
            }
            // The signals it handled first (stage 5b: the last frame's).
            if (r.samplesHandled) reg.record(metrics.sampleUs, telemetry::microseconds(r.samples.milliseconds / 1000.0));
            if (r.swept && r.sweep.rays > 0) reg.record(metrics.sweepUs, telemetry::microseconds(r.sweep.milliseconds / 1000.0));
            for (std::uint64_t us : r.madeWaits) reg.record(metrics.requestToMadeUs, us);
        };
        // The frame's turns: in lockstep the one on this frame's mail, waited
        // for; free-running, those finished since the last frame, then this
        // frame's mail posted.
        auto terrainTurns = [&](double budgetMs, double budget3DMs, bool draw, bool waitFor) {
            const double t0 = glfwGetTime();
            std::vector<SurveyorActor::Done> done;
            if (waitFor) {
                postTerrain(budgetMs, budget3DMs, draw);
                done = terrainActor->wait();
            } else {
                done = terrainActor->take();
                postTerrain(budgetMs, budget3DMs, draw);
            }
            const double waited = glfwGetTime() - t0;
            // The frame thread's time in the terrain's hand-off (v0.2.32 g:
            // its waits on the actor's lock, the post, the take; in lockstep
            // the turn too).
            reg.record(metrics.terrainHandOffUs, telemetry::microseconds(waited));
            std::vector<SurveyorDraw::Output> outs;
            for (SurveyorActor::Done& d : done) {
                reg.record(metrics.terrainStartWaitUs, telemetry::microseconds(d.startWaitMs / 1000.0));
                recordTerrain(d.output, waitFor ? std::optional<double>(waited) : std::nullopt);
                outs.push_back(std::move(d.output));
            }
            return outs;
        };
        if (sc.generator == "terra") {
            if (sc.rungRadius) terrainRules.rungRadius = *sc.rungRadius;
            if (sc.handover) terrainRules.handover = *sc.handover;
            if (sc.reach3D) terrainRules.reach3D = *sc.reach3D;
            if (sc.farPixels) terrainRules.farPixels = *sc.farPixels;
            if (sc.fineReach) terrainRules.fineReach = *sc.fineReach;
            if (sc.splitLead) terrainRules.splitLead = *sc.splitLead;
            if (sc.levelKFar) terrainRules.levelKFar = *sc.levelKFar;
            if (sc.sweepRays) terrainRules.sweepRays = *sc.sweepRays;
            if (sc.blockSpacingMax) terrainRules.blockSpacingMax = *sc.blockSpacingMax;
            // The scenario's tuning, before anything is generated (terra::tune).
            cartographer::terra::Tuning tuning = cartographer::terra::defaultTuning();
            for (std::size_t t = 0; t < sc.gains.size(); ++t)
                if (sc.gains[t]) tuning.landmassGain[t] = static_cast<float>(*sc.gains[t]);
            if (sc.caveAbundance) tuning.caveAbundance = *sc.caveAbundance;
            for (std::size_t l = 0; l < sc.layers.size(); ++l)
                if (sc.layers[l]) tuning.soil.layers[l] = {(*sc.layers[l])[0], (*sc.layers[l])[1], (*sc.layers[l])[2]};
            if (sc.taper) tuning.soil.taper = *sc.taper;
            if (sc.scree) tuning.soil.scree = *sc.scree;
            if (sc.stoneLine)
                tuning.soil.stoneLine = (*sc.stoneLine)[0], tuning.soil.stoneLineNoise = (*sc.stoneLine)[1],
                tuning.soil.stoneLineBlend = (*sc.stoneLine)[2];
            {
                auto& e = tuning.erosion;
                auto set = [](double& to, const std::optional<double>& from) {
                    if (from) to = *from;
                };
                set(e.decay, sc.erosionDecay);
                set(e.at, sc.erosionAt);
                set(e.spread, sc.erosionSpread);
                static_assert(std::tuple_size_v<decltype(sc.erosionContrast)> == cartographer::terra::kLandmassOctaves);
                for (std::size_t i = 0; i < e.contrast.size(); ++i) set(e.contrast[i], sc.erosionContrast[i]);
                auto& m = tuning.mountains;
                set(m.height, sc.mountainHeight);
                set(m.talus, sc.mountainTalus);
                set(m.strength, sc.mountainStrength);
                set(m.triggerHeight, sc.mountainTriggerHeight);
                set(m.triggerLevel, sc.mountainTriggerLevel);
                set(m.continentGain, sc.mountainContinentGain);
                set(m.continentLevel, sc.mountainContinentLevel);
                if (sc.mountainLift) m.lift = *sc.mountainLift;
                auto& tr = tuning.terraces;
                set(tr.k, sc.terraceK);
                set(tr.riser, sc.terraceRiser);
                set(tr.atF, sc.terraceAtF);
                set(tr.spreadF, sc.terraceSpreadF);
                set(tr.atR, sc.terraceAtR);
                set(tr.spreadR, sc.terraceSpreadR);
                set(tr.decay, sc.terraceDecay);
                set(tr.top, sc.terraceTop);
                set(tr.blend, sc.terraceBlend);
                if (sc.terraceWindingF) tr.windingF = *sc.terraceWindingF;
                if (sc.terraceWindingR) tr.windingR = *sc.terraceWindingR;
            }
            cartographer::terra::tune(tuning);
            // world.randomSeed: a new one each run (a ULID), logged to repeat it with.
            const std::string& seed = worldSeed = sc.randomSeed ? ulid() : sc.seed;
            LOG_INFO(World, "terrain seed \"%s\"", seed.c_str());
            terrainSurveyor.emplace(seed, terrainRules);
            terrainView = &terrainSurveyor->enableDrawing(registry, 1);  // render item 0 is the chunk world's
            terrainSurveyor->useDispenser();
            if (opt.fixedClock) terrainView->setFixedRequestMs(40.0);
            if (opt.goalOrder && *opt.goalOrder) terrainSurveyor->setRandomGoalOrder(**opt.goalOrder);
            if (!opt.writeWorld.empty() || opt.checkWorld) terrainSurveyor->setRecordingWorld(true);
            if (opt.digestTerrain) terrainView->setDigesting(true);
            if (opt.countUncovered) terrainView->setCountingUncovered(true);  // about a cube request's mean (31 to 48 ms on the HD 620)
            // Without camera.pos, a random start, standing on it, as ? does.
            // Logged either way.
            if (!sc.cameraPosSet) {
                std::uniform_real_distribution<double> anywhere(-Camera::kTeleportReach, Camera::kTeleportReach);
                camera.position.x = anywhere(teleportRng);
                camera.position.y = anywhere(teleportRng);
                camera.position.z = terrainView->standingHeight(camera.position.x, camera.position.y) + Camera::kEyeHeight;
                camera.lookAt(camera.position + glm::dvec3{100.0, 0.0, 0.0});  // east, level
            }
            LOG_INFO(Engine, "started at %.1f %.1f %.1f", camera.position.x, camera.position.y, camera.position.z);
            renderer.reportInstalls(true);  // for the terrain's mail
            terrainActor.emplace(*terrainView);
            (void)terrainTurns(std::numeric_limits<double>::infinity(), kTerrainBudgetMs, /*draw=*/false, /*waitFor=*/true);
        }

        double last = glfwGetTime();
        try {
            for (long frame = 0; !glfwWindowShouldClose(window); ++frame) {
                // The last frame's phases recorded (its end phase ends here).
                endPhase(7);
                if (frame > 0) {
                    phaseLast = phaseNow;
                    for (std::size_t i = 0; i < phaseLast.size(); ++i) reg.record(metrics.phaseUs[i], telemetry::microseconds(phaseLast[i]));
                }
                phaseNow = {};
                logging::logger().setFrame(frame);
                worldFrame = frame;
                logging::logger().pump();  // between frames: the file sink, and sites whose drops are over
                // A capture of the terrain waits for it to be whole: built and
                // staged (its 3D fills in over frames), up to
                // kTerrainWaitFrames past the scenario's frames.
                constexpr long kTerrainWaitFrames = 3000;
                const bool terrainWhole = !terrainView || (terrainSettled && terrainQueue.empty());
                const bool waitWhole = (!opt.capture.empty() && !opt.captureNow) || opt.goalOrder.has_value() || opt.checkWorld ||
                                       !opt.writeWorld.empty();
                if (runFrames && frame >= *runFrames && waitWhole && !terrainWhole && frame < *runFrames + kTerrainWaitFrames) {
                    // drawing on
                } else if (runFrames && frame >= *runFrames) {
                    if (opt.capture.empty()) break;
                    if (!terrainWhole && !captureRequested)
                        LOG_WARN(World, "terrain: not whole after %ld frames; capturing it as it is", frame);
                    // --capture: grab the next recorded frame, then keep drawing
                    // until it has completed and been read back.
                    if (!captureRequested) {
                        renderer.requestCapture();
                        captureRequested = true;
                    } else if (auto image = renderer.takeCapture()) {
                        if (writePngRgb(opt.capture, image->width, image->height, image->rgb)) {
                            LOG_INFO(Engine, "captured %ux%u to %s (translucent order: %s)", image->width, image->height,
                                     opt.capture.c_str(), order.describe().c_str());
                        } else {
                            LOG_ERROR(Engine, "cannot write %s", opt.capture.c_str());
                            rc = 1;
                        }
                        break;
                    }
                }
                if (opt.checkSeen && seenCheck.done()) break;
                if (opt.checkAbsorbance) {
                    if (check.done()) break;
                    check.aim(camera);
                }
                if (sc.resizeFrame && frame == *sc.resizeFrame) glfwSetWindowSize(window, sc.resizeWidth, sc.resizeHeight);

                // Tracy's CPU zones over the loop's phases (profiling.h; empty
                // without BEACON_PROFILING). The renderer has its own.
                endPhase(0);
                TracyCZoneN(zoneInput, "input", 1);
                glfwPollEvents();
                for (const ScenarioEvent& e : sc.events)
                    if (e.frame == frame) intentions.push(e.event);
                int fbw = 0, fbh = 0;
                glfwGetFramebufferSize(window, &fbw, &fbh);
                if ((fbw == 0 || fbh == 0) && !glfwWindowShouldClose(window)) {  // minimized
                    dispenser::frameOffline();  // the wait may be long: holding nothing (v0.2.31 b)
                    while ((fbw == 0 || fbh == 0) && !glfwWindowShouldClose(window)) {
                        glfwWaitEvents();
                        glfwGetFramebufferSize(window, &fbw, &fbh);
                    }
                    dispenser::frameOnline();
                }

                const double now = glfwGetTime();
                const double dt = now - last;
                reg.record(metrics.frameUs, telemetry::microseconds(dt));
                last = now;
                // A slow interval: the frame before it, by phase (its draw
                // phases within draw), and which phase took longest.
                if (frame > 1 && dt * 1e6 > kSlowFrameUs) {
                    std::size_t longest = 0;
                    for (std::size_t i = 0; i < phaseLast.size(); ++i) {
                        reg.record(metrics.slowPhaseUs[i], telemetry::microseconds(phaseLast[i]));
                        if (i != 6 && phaseLast[i] > phaseLast[longest]) longest = i;  // draw itself stands for its parts
                    }
                    reg.add(metrics.slowLongest[longest]);
                }

                // Raw input → intentions (ImGui's claims are from the last frame).
                const IntentionFrame in = intentions.process({DevUi::wantsMouse(), DevUi::wantsKeyboard()});
                std::array<bool, kHandCount> pressed{}, pressedSecondary{};
                bool pick = false;
                for (const Intention& i : in.fired) {
                    firedLog.add(now, describe(i));
                    Hotbar& bar = game.hands.bar(i.hand);
                    switch (i.kind) {
                        case IntentionKind::Use:
                            (i.secondary ? pressedSecondary : pressed)[static_cast<std::size_t>(i.hand)] = true;
                            break;
                        case IntentionKind::TogglePreview: game.preview = !game.preview; break;
                        case IntentionKind::CycleMode:
                            if (const Item* held = game.mainItem(); held && held->kind == Item::Kind::Container) {
                                auto& m = game.settings.container.mode;
                                m = static_cast<PlacementMode>((static_cast<int>(m) + 1) % kPlacementModeCount);
                            }
                            break;
                        case IntentionKind::RotateGhost:
                            // X held: the wheel turns the main hand's placement ghost about
                            // the clicked (support) face's normal (up CW, down CCW);
                            // Shift+wheel tips it about screen-right made perpendicular to
                            // that normal (up = top away). Either locks the result until X is
                            // released.
                            if (const Item* held = game.mainItem(); held && held->kind == Item::Kind::Block)
                                if (const auto t = game.aim(camera)) {
                                    if (i.secondary) tipGhost(held->block, *t, camera.right(), i.arg > 0, registry, game.latch);
                                    else rotateGhost(held->block, *t, i.arg < 0, registry, game.latch);
                                }
                            break;
                        case IntentionKind::SelectSlot: bar.select(i.arg); break;
                        case IntentionKind::Scroll: bar.scroll(i.arg); break;
                        case IntentionKind::Bare: bar.setBare(); break;
                        case IntentionKind::SwapHotbars: game.hands.swapHotbars(); break;
                        case IntentionKind::PickBlock: pick = true; break;
                        case IntentionKind::ToggleFullscreen:  // the swapchain follows the new size (the resize callback)
                            if (glfwGetWindowMonitor(window)) {
                                glfwSetWindowMonitor(window, nullptr, windowedX, windowedY, windowedW, windowedH, 0);
                                LOG_INFO(Engine, "window: back to %dx%d, windowed", windowedW, windowedH);
                            } else if (const FullscreenMode m = fullscreenMode(fullW, fullH); m.monitor) {
                                glfwGetWindowPos(window, &windowedX, &windowedY);
                                glfwGetWindowSize(window, &windowedW, &windowedH);
                                glfwSetWindowMonitor(window, m.monitor, 0, 0, m.width, m.height, m.refresh);
                                LOG_INFO(Engine, "window: fullscreen on %s, %dx%d at %d Hz", glfwGetMonitorName(m.monitor), m.width, m.height,
                                         m.refresh);
                            }
                            break;
                        case IntentionKind::PauseTerrain:  // an intention to System, handled in its next turn
                            if (dispenser::state() == dispenser::SystemState::Running) dispenser::intend(dispenser::Intention::Pause);
                            else if (dispenser::state() == dispenser::SystemState::Paused) dispenser::intend(dispenser::Intention::Resume);
                            break;
                        case IntentionKind::JumpToAim:  // eye height over the ground hit; nothing hit, nothing done
                            if (terrainView)
                                if (const auto p = terrainView->groundAlong(camera.position, camera.forward())) {
                                    camera.position = {p->x, p->y, p->z + Camera::kEyeHeight};
                                    LOG_INFO(Engine, "jumped to %.1f %.1f %.1f", p->x, p->y, camera.position.z);
                                }
                            break;
                        case IntentionKind::Teleport:  // as high over the new ground as over the old
                            if (terrainView) {
                                const double over =
                                    std::max(camera.position.z - terrainView->standingHeight(camera.position.x, camera.position.y),
                                             Camera::kEyeHeight);
                                std::uniform_real_distribution<double> anywhere(-Camera::kTeleportReach, Camera::kTeleportReach);
                                camera.position.x = anywhere(teleportRng);
                                camera.position.y = anywhere(teleportRng);
                                camera.position.z = terrainView->standingHeight(camera.position.x, camera.position.y) + over;
                                LOG_INFO(Engine, "teleported to %.1f %.1f %.1f", camera.position.x, camera.position.y, camera.position.z);
                            }
                            break;
                        case IntentionKind::ToggleLamp: lampOn = !lampOn; break;
                        case IntentionKind::Here: {  // as a scenario's fields, to paste (the look 100 ahead, as F1's)
                            const WorldPos& p = camera.position;
                            const WorldPos look = p + camera.forward() * 100.0;
                            if (terrainView)
                                LOG_INFO(Engine, "here: \"world\": {\"generator\": \"terra\", \"seed\": \"%s\"}, \"camera\": {\"pos\": [%.1f, %.1f, %.1f], \"look\": [%.1f, %.1f, %.1f]}",
                                         worldSeed.c_str(), p.x, p.y, p.z, look.x, look.y, look.z);
                            else
                                LOG_INFO(Engine, "here: \"camera\": {\"pos\": [%.4f, %.4f, %.4f], \"look\": [%.4f, %.4f, %.4f]}", p.x, p.y, p.z, look.x, look.y, look.z);
                            break;
                        }
                        case IntentionKind::Land:  // the terrain's surface; nothing to land on in a chunk world
                            if (terrainView)
                                camera.position.z = terrainView->standingHeight(camera.position.x, camera.position.y) + Camera::kEyeHeight;
                            break;
                        case IntentionKind::ToggleScreen: views.pressFunctionKey(i.arg); break;
                        case IntentionKind::CycleBufferView: frameOpts.view = stepView(frameOpts.view, i.secondary ? -1 : 1); break;
                        case IntentionKind::ToggleFeature: views.toggle(static_cast<Feature>(i.arg)); break;
                        default: break;
                    }
                }

                TracyCZoneEnd(zoneInput);
                endPhase(1);
                TracyCZoneN(zoneSimulation, "simulation", 1);
                // The orientation choice lives only while X is held (a quasimode):
                // releasing X returns placement to plain inference.
                if (!in.orientHeld) game.latch.clear();

                CameraInput move{.forward = in.forward, .right = in.right, .up = in.up};
                move.fast = in.fast;
                // Screen x right = turn right (yaw decreases); screen y down = look down.
                move.yawDelta = -state.mouseDX * kMouseSensitivity;
                move.pitchDelta = -state.mouseDY * kMouseSensitivity;
                state.mouseDX = state.mouseDY = 0.0;
                camera.update(move, dt);
                for (const Scenario::Turn& t : sc.turns)  // a scenario's turns, by frame (not time)
                    if (frame >= t.frame && frame < t.until) camera.yaw += t.degrees * std::numbers::pi / 180.0;
                for (const Scenario::CameraMove& m : sc.cameraMoves)  // a scenario's camera moves, by frame
                    if (frame == m.frame) {
                        camera.position = m.pos;
                        camera.lookAt(m.look);
                    }

                // Uses: fire on press, repeat while held.
                if (pick) game.pick(camera);
                for (Hand h : {Hand::Left, Hand::Right}) {
                    const auto hi = static_cast<std::size_t>(h);
                    for (int n = game.repeaters[hi].update(in.useHeld[hi], pressed[hi], now); n > 0; --n)
                        game.use(h, false, camera);
                    if (pressedSecondary[hi]) game.use(h, true, camera);  // Shift+click (wrench: CCW); fires once
                }

                TracyCZoneEnd(zoneSimulation);
                endPhase(2);
                TracyCZoneN(zoneMeshing, "meshing", 1);
                // Derived views follow the world: rebuild the mesh and lights after
                // edits (or a translucent face reorder from the F3 translucency tab). The
                // translucent faces are ordered from the camera at build time.
                std::vector<ChunkId> stale = world.dirtyChunks();
                if (reorder) {
                    for (const ChunkId& id : meshedChunks)
                        if (std::find(stale.begin(), stale.end(), id) == stale.end()) stale.push_back(id);
                    reorder = false;
                }
                if (!stale.empty() || lightsGeneration != world.generation()) {
                    const double t0 = glfwGetTime();
                    for (const ChunkId& id : stale) {
                        WorldMesh mesh = world.buildMesh(id);
                        orderTranslucentFaces(mesh, order, camera.position);
                        if (soak || !opt.fault.empty()) lastWorld = mesh;
                        pendingMesh = std::move(mesh);  // one chunk: the renderer holds one mesh
                        pendingVersion = ++meshVersion;
                        meshedChunks.insert(id);
                        reg.record(metrics.rebuildUs, telemetry::microseconds(glfwGetTime() - t0));
                        reg.add(metrics.rebuilds);
                        reg.set(metrics.faces, static_cast<double>(pendingMesh->quads.size()));
                    }
                    lights = lightsFromEmitters(world.emitters(), Renderer::kMaxPointLights);
                    lightsGeneration = world.generation();
                }

                TracyCZoneEnd(zoneMeshing);
                endPhase(3);
                // The producer's side: staging never waits; a short pool leaves the
                // mesh here for next frame (v0.2.6).
                if (pendingMesh) {
                    ZoneScopedN("staging");
                    if (renderer.submitMesh(*pendingMesh, pendingVersion)) pendingMesh.reset();
                }
                // The terrain: replanned if the camera moved; its meshes, as
                // many as staging takes this frame; then what is drawn.
                if (terrainView) {
                    // System's turn (v0.2.23 e): its intentions and continuations;
                    // its published state polled, a change logged.
                    {
                        const dispenser::SystemState before = dispenser::state();
                        dispenser::service();
                        if (dispenser::state() != before) {
                            if (dispenser::state() == dispenser::SystemState::Paused) {
                                LOG_INFO(World, "terrain: making paused at frame %ld", frame);
                                pausedRequests = 0;
                            } else {
                                LOG_INFO(World, "terrain: making resumed at frame %ld (%ld requests ran while paused)", frame, pausedRequests);
                            }
                        }
                    }
                    terrainNext.shown2D = !views.on(Feature::No2D);
                    terrainNext.shown3D = !views.on(Feature::No3D);
                    terrainNext.drawnNodes = views.on(Feature::TerrainNodes);
                    terrainNext.validate = opt.validateEvery > 0 && frame % opt.validateEvery == 0;
                    std::vector<SurveyorDraw::Output> terrainOuts = terrainTurns(
                        kTerrainBudgetMs, std::numeric_limits<double>::infinity(), /*draw=*/true, /*waitFor=*/dispenser::lockstep());
                    {
                        ZoneScopedN("staging terrain");
                        const double s0 = glfwGetTime();
                        while (!terrainQueue.empty() &&
                               renderer.submitMesh(terrainQueue.front().mesh, terrainQueue.front().version, terrainQueue.front().item))
                            terrainQueue.pop_front();
                        reg.record(metrics.terrainStageUs, telemetry::microseconds(glfwGetTime() - s0));
                    }
                    if (!terrainOuts.empty() && !terrainStaged && terrainQueue.empty() && terrainReport.settledAfterUpdate) {
                        LOG_INFO(World, "terrain: whole plan staged by frame %ld (%zu 3D chunks meshed, %zu quads, %.0f ms meshing, %.0f of it sub-cubes)",
                                 frame, terrainTotals.chunks, terrainTotals.chunkQuads, terrainTotals.chunkMeshMs, terrainTotals.subCubeMs);
                        terrainStaged = true;
                    }
                    // The draw passes' batches (stage 5c): applied as given, in order.
                    for (SurveyorDraw::Output& terrainOut : terrainOuts) {
                        const SurveyorDraw::DrawDelta& delta = terrainOut.delta;
                        for (const auto& [item, drawn] : delta.drawn) renderer.setDrawn(item, drawn);
                        for (const auto& [item, flags] : delta.chunkFlags) renderer.setChunkFlag(item, flags);
                        for (const auto& [item, kind] : delta.kinds) renderer.setTerrainKind(item, kind);
                        if (views.on(Feature::TerrainNodes)) terrainDrawn = std::move(terrainOut.drawnNodes);
                        if (const auto& broken = terrainOut.report.broken) {
                            reg.record(metrics.validateUs, telemetry::microseconds(terrainOut.report.validateMs / 1000.0));
                            if (!broken->empty()) {
                                if (validateBroken == 0)
                                    for (std::size_t i = 0; i < broken->size() && i < 3; ++i)
                                        LOG_ERROR(World, "terrain: invariant broken at frame %ld: %s", frame, (*broken)[i].c_str());
                                validateBroken += static_cast<long>(broken->size());
                            }
                        }
                    }
                    // The seen samples (seen_samples.h): the latest readback's.
                    // Each 3D node's seen octants (octree plan step 3), a probe's node
                    // asked for, their requests (octree step 6a); then the background
                    // sweep (octree step 6d): messages, handled at the start of the
                    // Surveyor's next turn (attic/surveyor-overhaul.md stage 5b).
                    if (std::optional<Renderer::SampleBatch> gp = renderer.takeSamples())
                        terrainNext.seen = SurveyorDraw::SeenBatch{gp->camera, gp->invViewProj, gp->width, gp->height, std::move(gp->samples), worldNow()};
                    terrainNext.sweep = std::pair{camera.position, worldNow()};
                    if (opt.checkSeen) {
                        const SurveyorActor::Hold hold(*terrainActor);  // reads the draw between turns
                        seenCheck.frame(*terrainView, worldNow());
                    }
                    reg.set(metrics.wanted, static_cast<double>(terrainReport.requestCount));
                    if (terrainReport.coverage) {
                        const SurveyorDraw::Coverage& cov = *terrainReport.coverage;
                        reg.set(metrics.uncovered, cov.uncovered);
                        reg.set(metrics.uncoveredMax, cov.max);
                        for (std::size_t k = 0; k < SurveyorDraw::Coverage::kStrata; ++k)
                            reg.set(metrics.uncoveredMaxByStratum[k], cov.maxByStratum[k]);
                        reg.set(metrics.uncoveredLeafUpdates, static_cast<double>(cov.leafUpdates));
                        reg.set(metrics.uncoveredUpdates, static_cast<double>(cov.updatesWith));
                        if (cov.uncovered > 0 && uncoveredFirst < 0) uncoveredFirst = frame;
                        if (cov.uncovered > 0) uncoveredLast = frame;
                    }
                    for (std::size_t w = 0; w < kWhyCount; ++w) reg.set(metrics.madeBy[w], terrainReport.madeBy[w]);
                    {
                        const SurveyorDraw::SubCubeStats& st = terrainReport.subCubes;
                        reg.set(metrics.subCoarse, st.coarse);
                        reg.set(metrics.subFine, st.fine);
                        reg.set(metrics.subLocked, st.locked);
                        reg.set(metrics.subProbes, st.subProbes);
                        reg.set(metrics.subBytes, static_cast<double>(st.bytes));
                        reg.set(metrics.probes, st.probes);
                        reg.set(metrics.held, st.held);
                        reg.set(metrics.switches, static_cast<double>(st.switches));
                        reg.set(metrics.coarsened, static_cast<double>(st.coarsened));
                        reg.set(metrics.backoffs, static_cast<double>(st.backoffs));
                        reg.set(metrics.probesSeen, static_cast<double>(st.probesSeen));
                    }
                    // The goals tab's (v0.2.25 d): gauges as they stand, counters
                    // by what each total gained since the last frame.
                    {
                        const auto count = [&](GoalState st) { return static_cast<double>(terrainReport.goalsByState[static_cast<std::size_t>(st)]); };
                        reg.set(metrics.goalsPending, count(GoalState::Pending));
                        reg.set(metrics.goalsRunnable, static_cast<double>(terrainReport.goalsRunnable));
                        reg.record(metrics.runnableFrame, terrainReport.goalsRunnable);
                        reg.set(metrics.goalsRunning, count(GoalState::Running));
                        reg.set(metrics.goalsCompleted, count(GoalState::Completed));
                        reg.set(metrics.goalsAbandoned, count(GoalState::Abandoned));
                        const GoalSource::Totals& t = terrainReport.goalTotals;
                        const dispenser::Reclaimed rec = dispenser::reclaimed();
                        reg.set(metrics.grace, static_cast<double>(rec.grace));
                        reg.set(metrics.reclaimPending, static_cast<double>(rec.pending));
                        reg.set(metrics.mostPending, static_cast<double>(rec.mostPending));
                        reg.set(metrics.oldestGraces, static_cast<double>(rec.oldestGraces));
                        reg.set(metrics.oldestUs, static_cast<double>(rec.oldestUs));
                        auto gained = [&](telemetry::CounterId c, std::uint64_t total, std::uint64_t& last) {
                            if (total > last) reg.add(c, total - last);
                            last = total;
                        };
                        gained(metrics.goalsRegistered, t.registered, goalsLast.registered);
                        gained(metrics.goalsRun, t.run, goalsLast.run);
                        gained(metrics.goalsCompletedTotal, t.completed, goalsLast.completed);
                        gained(metrics.goalsAbandonedUnrun, t.abandonedUnrun, goalsLast.abandonedUnrun);
                        gained(metrics.goalsAbandonedRun, t.abandonedRun, goalsLast.abandonedRun);
                        gained(metrics.goalsFreed, t.freed, goalsLast.freed);
                        gained(metrics.batches, dispenser::batchesRun(), dispenserLast.batches);
                        gained(metrics.emptyPulls, dispenser::emptyPulls(), dispenserLast.emptyPulls);
                        gained(metrics.retired, rec.retired, dispenserLast.retired);
                        gained(metrics.freed, rec.freed, dispenserLast.freed);
                    }
                }
                if (sc.moveEvery > 0 && frame % sc.moveEvery == 0) renderer.requestMove(0);  // render.moveEvery (tests)

                endPhase(4);  // the terrain (with the chunk world's staging)
                TracyCZoneN(zoneUi, "plans and dev UI", 1);
                const std::optional<RayHit> target = world.raycast(camera.position, camera.forward(), kReach);
                std::vector<DebugLine> lines;

                // Preview (input/preview-mode): the main hand's planned edit — the
                // same edit set a click would apply. Fills/changes are ghosts,
                // removals red outlines. Holding X shows the placement ghost of a
                // held block even with preview off.
                const std::array<PlannedEdit, kHandCount> plans{game.plan(Hand::Left, false, camera),
                                                                game.plan(Hand::Right, false, camera)};
                const PlannedEdit& mainPlan = plans[static_cast<std::size_t>(game.hands.main())];
                std::vector<GhostCell> ghosts;
                const Item* held = game.mainItem();
                const bool xGhost = in.orientHeld && held && held->kind == Item::Kind::Block;
                if (game.preview || xGhost) {
                    for (const Edit& e : mainPlan.edits.edits) {
                        if (e.state != kAirState) ghosts.push_back({e.cell, e.state});
                        else if (world.probe(e.cell) != kAirState) outlineCell(e.cell, kRemovalColor, lines);
                    }
                    // Cells a consuming container can't afford: outlined, not placed.
                    for (const CellPos& c : mainPlan.unaffordable) outlineCell(c, kUnaffordableColor, lines);
                }

                renderer.devUi().beginFrame();
                hud(game, target, plans, [&](std::uint32_t layer) { return renderer.blockIcon(layer); });
                crosshair();
                if (glfwGetTime() - poolSampledAt >= 1.0) {  // the pool's health walks its statistics: once a second
                    const MeshPool::Health h = renderer.poolHealth();
                    reg.set(metrics.poolContiguity, h.bufferContiguityMin);
                    reg.set(metrics.poolOccupancy, h.occupancy());
                    reg.set(metrics.poolBuffers, h.buffers);
                    reg.set(metrics.poolRanges, h.ranges);
                    const auto [usage, budget] = renderer.deviceMemoryBudget();
                    reg.set(metrics.memoryUsage, static_cast<double>(usage));
                    reg.set(metrics.memoryBudget, static_cast<double>(budget));
                    poolSampledAt = glfwGetTime();
                }
                // The developer views (dev_views.h): features, then screens,
                // then the legend while Right Alt is held. Each one drawn is
                // marked in `views` (acceptance 8).
                frameOpts.wireframe = views.on(Feature::Wireframe);
                frameOpts.lightGizmos = views.on(Feature::LightGizmos);
                frameOpts.heatmap = views.on(Feature::Heatmap);
                frameOpts.seenSamples = views.on(Feature::SeenSamples);
                for (Feature f : {Feature::Wireframe, Feature::LightGizmos, Feature::Heatmap, Feature::SeenSamples, Feature::No2D, Feature::No3D})
                    if (views.on(f)) views.drawn(f);  // the renderer draws them (the last two: the terrain's draw flags)
                if (views.on(Feature::Orientation) && target) {
                    orientationOverlay(*target, registry, renderer, camera, lines);
                    views.drawn(Feature::Orientation);
                }
                if (views.on(Feature::Targeting)) {
                    targetingOverlay(camera, target, lines);
                    views.drawn(Feature::Targeting);
                }
                if (views.on(Feature::Bounds)) {
                    for (const ChunkId& id : meshedChunks) boundsOverlay(id, lines);
                    views.drawn(Feature::Bounds);
                }
                if (views.on(Feature::TerrainNodes)) {
                    if (terrainView) {
                        const SurveyorActor::Hold hold(*terrainActor);  // reads the trees between turns
                        terrainNodesOverlay(*terrainView, terrainDrawn, lines);
                    }
                    views.drawn(Feature::TerrainNodes);  // drawn (empty) without terrain too
                }
                if (views.on(Feature::Input)) inputOverlay(views, in, firedLog, now);
                if (views.on(Feature::EditSet)) {
                    editSetOverlay(game, mainPlan);
                    views.drawn(Feature::EditSet);
                }
                if (views.shown(Screen::Stats)) {
                    std::function<SurveyorDraw::Memory()> terrainMemory;
                    if (terrainView)
                        terrainMemory = [&] {
                            const SurveyorActor::Hold hold(*terrainActor);  // walks the draw and the trees between turns
                            return terrainView->memory([&](std::uint32_t item) { return renderer.itemBytes(item); });
                        };
                    statsScreen(views, ctx, camera, frameOpts, in, terrainMemory);
                }
                if (views.shown(Screen::Tuning)) {
                    bool terrainChanged = false;
                    tuningScreen(views, frameOpts.light, sun, worldNow(), lights.size(), frameOpts.oit, frameOpts.haze, order, reorder,
                                 terrainView ? &terrainRules : nullptr, terrainChanged, camera);
                    if (terrainChanged && terrainView) terrainNext.rules = terrainRules;  // the next turn's, first
                }
                if (views.shown(Screen::Inspector)) inspectorScreen(views, target, registry);
                if (views.shown(Screen::Launcher)) launcherScreen(views);
                if (in.devModifierHeld) featureLegend(views);

                TracyCZoneEnd(zoneUi);
                if (opt.checkAbsorbance) check.frame(renderer, camera, registry);
                frameOpts.light.toLight = sun.toLight(worldNow());
                endPhase(5);  // the UI, and what comes before drawing
                // Drawing waits (the timeline, the swapchain's pacing) and reads
                // nothing reclamation frees: offline across it (v0.2.31 b).
                dispenser::frameOffline();
                if (lampOn) {  // first, so the renderer's limit never drops it
                    std::vector<PointLight> lit;
                    lit.reserve(lights.size() + 1);
                    lit.push_back(cameraLamp(camera.position));
                    lit.insert(lit.end(), lights.begin(), lights.end());
                    renderer.drawFrame(camera, frameOpts, lit, lines, ghosts);
                } else {
                    renderer.drawFrame(camera, frameOpts, lights, lines, ghosts);
                }
                dispenser::frameOnline();
                endPhase(6);
                {
                    const Renderer::DrawPhases& d = renderer.lastDrawPhases();
                    phaseNow[8] = d.wait, phaseNow[9] = d.readback, phaseNow[10] = d.acquire, phaseNow[11] = d.install;
                    phaseNow[12] = d.record, phaseNow[13] = d.submit, phaseNow[14] = d.present;
                }
                // Tests only (--inject-fault): each makes the mistake a built-in
                // check guards against, and the check must end the run.
                if (opt.fault == "timeline-wait" && frame == 0) renderer.waitForUnsignalledValue();
                if (opt.fault == "upload-over-budget" && frame == 0) renderer.setFault(Renderer::Fault::OverBudget);
                if (opt.fault == "dead-record" && frame == 3) renderer.setFault(Renderer::Fault::DeadRecord);
                if (opt.fault == "older-descriptor" && frame == 3 && lastWorld) {
                    renderer.setFault(Renderer::Fault::OlderDescriptor);
                    renderer.submitMesh(*lastWorld, 1);  // older than the installed one
                }
                if (soak && lastWorld) {
                    ZoneScopedN("soak");
                    soak->frame(renderer, *lastWorld, frame);
                }
                // The frame's end: the mesh path's allocations, then the
                // registry's merge; the run window starts after the warm-up.
                const std::uint64_t allocs = alloc_count::count(), growths = alloc_count::growths();
                reg.add(metrics.allocs, allocs - allocsSeen);
                reg.add(metrics.growths, growths - growthsSeen);
                allocsSeen = allocs;
                growthsSeen = growths;
                const double mergeStart = glfwGetTime();
                {
                    ZoneScopedN("telemetry merge");
                    recordBusy(reg);
                    reg.mergeFrame();
                }
                reg.record(metrics.mergeUs, telemetry::microseconds(glfwGetTime() - mergeStart));  // in the next merge
                if (frame + 1 == telemetry::kRunWarmupFrames) reg.restartRun();
                // Tracy: the frame mark, and a few plotted values.
                TracyPlot("frame ms", dt * 1000.0);
                TracyPlot("upload KiB", static_cast<double>(reg.window(uploadBytes, telemetry::Window::Frame).sum()) / 1024.0);
                TracyPlot("pool occupancy %", 100.0 * reg.value(metrics.poolOccupancy));
                dispenser::frameQuiescent();  // the frame's end: the frame thread holds nothing (v0.2.24)
                FrameMark;
                if (opt.fault == "device-lost" && frame == 3) throw vk::DeviceLostError("injected (--inject-fault device-lost)");
            }
        } catch (const vk::DeviceLostError& e) {
            // Fatal for now (device-lost recovery is out of scope): the
            // report adds what VK_EXT_device_fault says, where the driver has it.
            LOG_ERROR(Vulkan, "device lost: %s", e.what());
            if (opt.fault == "device-lost") LOG_ERROR(Vulkan, "device fault: not queried (the loss was injected)");
            else ctx.reportDeviceFault();
            fatal("device lost (VK_ERROR_DEVICE_LOST)");
        }
        // Clean shutdown (v0.2.23 e; design/dispenser.md): the intention to
        // System, its turns until its published state reads shut down (its
        // continuation retires the sources once nothing is in flight); then
        // the Surveyor withdraws and frees its goal actors and the Dispenser
        // joins its worker, as they go.
        dispenser::intend(dispenser::Intention::Shutdown);
        // (Free-running: System's turn asked of a worker, its state polled.)
        for (int i = 0; i < 2000 && dispenser::state() != dispenser::SystemState::ShutDown; ++i) {
            dispenser::service();
            if (dispenser::freeRunning() && dispenser::state() != dispenser::SystemState::ShutDown)
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        if (dispenser::workerNiceFailures() > 0)
            LOG_WARN(Engine, "dispenser: %d workers could not lower their priority", dispenser::workerNiceFailures());
        if (dispenser::state() == dispenser::SystemState::ShutDown) {
            const dispenser::Reclaimed r = dispenser::reclaimed();
            LOG_INFO(Engine, "dispenser: shut down; reclamation retired %llu, freed %llu after a grace period, at most %zu pending",
                     static_cast<unsigned long long>(r.retired), static_cast<unsigned long long>(r.freed), r.mostPending);
        }
        else LOG_ERROR(Engine, "dispenser: not shut down after 100 of System's turns");
        if (soak && !soak->report(renderer)) rc = 1;
        if (opt.checkSeen) seenRc = seenCheck.result(0, terrainView);
        if (opt.countUncovered && terrainView) {  // attic/surveyor-overhaul.md stage 1
            const SurveyorDraw::Coverage& cov = terrainView->coverage();
            LOG_INFO(Engine, "terrain holes: at most %d leaves uncovered (underground %d, surface %d, sky %d), %ld leaf-updates "
                             "(%ld, %ld, %ld), %ld updates with any, frames %ld to %ld",
                     cov.max, cov.maxByStratum[0], cov.maxByStratum[1], cov.maxByStratum[2], cov.leafUpdates, cov.leafUpdatesByStratum[0],
                     cov.leafUpdatesByStratum[1], cov.leafUpdatesByStratum[2], cov.updatesWith, uncoveredFirst, uncoveredLast);
        }
        if (opt.validateEvery > 0 && terrainSurveyor) {
            const auto w = reg.window(metrics.validateUs, telemetry::Window::Run);
            LOG_INFO(World, "terrain: validated every %d frames, %ld lines broken; %.0f us mean, %.0f us max", opt.validateEvery,
                     validateBroken, w.mean(), static_cast<double>(w.max()));
            if (validateBroken > 0) rc = 1;
        }
        if ((opt.checkWorld || !opt.writeWorld.empty()) && terrainSurveyor) {  // v0.2.23 a: after the invariants, on a valid world only
            const std::vector<std::string> broken = terrainSurveyor->validate();
            for (std::size_t i = 0; i < broken.size() && i < 3; ++i) LOG_ERROR(World, "world: invariant broken: %s", broken[i].c_str());
            if (!broken.empty()) {
                LOG_ERROR(World, "world: %zu invariants broken; no checks, no record", broken.size());
                rc = 1;
            } else {
                if (opt.checkWorld) {
                    const WorldReport r = terrainSurveyor->checkWorld();
                    for (const std::string& m : r.measurements) LOG_INFO(World, "world: %s", m.c_str());
                    for (std::size_t i = 0; i < r.findings.size() && i < 40; ++i) LOG_INFO(World, "world: finding: %s", r.findings[i].c_str());
                    for (std::size_t i = 0; i < r.failures.size() && i < 40; ++i) LOG_ERROR(World, "world: FAIL %s", r.failures[i].c_str());
                    LOG_INFO(World, "world: checked, %zu failures, %zu findings", r.failures.size(), r.findings.size());
                    if (!r.failures.empty()) rc = 1;
                }
                if (!opt.writeWorld.empty()) {
                    const std::vector<std::string> header{std::string("build ") + BEACON_VERSION + " " + __VERSION__,
                                                          "seed " + worldSeed};
                    if (std::FILE* f = std::fopen(opt.writeWorld.c_str(), "w")) {
                        const std::string rec = terrainSurveyor->worldRecord(header);
                        std::fwrite(rec.data(), 1, rec.size(), f);
                        std::fclose(f);
                        LOG_INFO(World, "world: record written to %s", opt.writeWorld.c_str());
                    } else {
                        LOG_ERROR(World, "world: cannot write %s", opt.writeWorld.c_str());
                        rc = 1;
                    }
                }
            }
        }
        if (opt.goalOrder && terrainSurveyor) {  // v0.2.22 acceptance 3: valid, and nothing made twice
            const std::vector<std::string> broken = terrainSurveyor->validate();
            for (std::size_t i = 0; i < broken.size() && i < 3; ++i) LOG_ERROR(World, "terrain: invariant broken: %s", broken[i].c_str());
            LOG_INFO(World, "terrain: at the end, %zu invariants broken, %d leaves remade, %zu goal actors in flight", broken.size(),
                     terrainSurveyor->remade(), terrainSurveyor->requestsOutstanding());
            if (!broken.empty()) rc = 1;
        }
        if (opt.digestTerrain && terrainView)  // at the run's end (v0.2.21 g)
            LOG_INFO(Engine, "terrain digest: trees %016llx meshes %016llx", static_cast<unsigned long long>(terrainView->treesDigest()),
                     static_cast<unsigned long long>(terrainView->meshDigest()));
        if (opt.gpuReport) gpuReport();
        LOG_INFO(Engine, "telemetry: %u metrics, %.0f KiB; merging took %.1f us a frame on average", reg.size(),
                 static_cast<double>(reg.bytes()) / 1024.0, reg.window(metrics.mergeUs, telemetry::Window::Run).mean());
        state.renderer = nullptr;
        state.intentions = nullptr;
        // renderer then ctx destruct here, before the window.
    }
    glfwDestroyWindow(window);

    if (!opt.dumpTelemetry.empty()) {
        if (telemetry::registry().dump(opt.dumpTelemetry.c_str())) LOG_INFO(Engine, "telemetry dumped to %s", opt.dumpTelemetry.c_str());
        else {
            LOG_ERROR(Engine, "cannot write %s", opt.dumpTelemetry.c_str());
            rc = 1;
        }
    }

    // Every screen and feature the scenario opened was drawn (acceptance 8:
    // seen through the UI's state, not pixels).
    {
        std::string drawn;
        for (std::size_t i = 0; i < kScreenCount; ++i)
            if (views.drawnScreens.test(i)) drawn += std::string(drawn.empty() ? "" : " ") + info(static_cast<Screen>(i)).name;
        for (std::size_t i = 0; i < kFeatureCount; ++i)
            if (views.drawnFeatures.test(i)) drawn += std::string(drawn.empty() ? "" : " ") + info(static_cast<Feature>(i)).name;
        LOG_INFO(Engine, "dev views drawn: %s", drawn.empty() ? "none" : drawn.c_str());
        for (std::size_t i = 0; i < kScreenCount; ++i)
            if (sc.screens.test(i) && !views.drawnScreens.test(i)) {
                LOG_ERROR(Engine, "the scenario opened screen %s, but it was never drawn", info(static_cast<Screen>(i)).name);
                rc = 1;
            }
        for (std::size_t i = 0; i < kFeatureCount; ++i)
            if (sc.features.test(i) && !views.drawnFeatures.test(i)) {
                LOG_ERROR(Engine, "the scenario turned on feature %s, but it was never drawn", info(static_cast<Feature>(i)).name);
                rc = 1;
            }
        for (std::size_t i = 0; i < kScreenCount; ++i)
            if (sc.tabs[i] && !views.tabDrawn[i]) {
                LOG_ERROR(Engine, "the scenario selected tab \"%s\" of screen %s, but it was never drawn",
                          tabsOf(static_cast<Screen>(i))[*sc.tabs[i]], info(static_cast<Screen>(i)).name);
                rc = 1;
            }
    }

    const std::uint32_t validationErrors = validationStats().errors.load();
    if (validationErrors > 0) {
        LOG_ERROR(Engine, "%u validation error(s) reported", validationErrors);
        return 1;
    }
    if (opt.checkAbsorbance) return check.result(rc);
    if (opt.checkSeen) return seenRc ? seenRc : rc;
    return rc;
}
