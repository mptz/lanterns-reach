// The harness: an editable chunk world behind WorldQuery and, with the toy
// generator, Terra's terrain (terrain_view.h), rendered with
// deferred PBR (point lights from emitters), commutative translucency
// (moment-based OIT) and 16×16 block textures with variant sets; the
// intention layer, two hotbars, tools as pure edit-set functions with a
// preview, the X orientation quasimode; a free camera and the dev UI.
//
// A run is a scenario file (scenarios/README.md): the world and scene,
// camera, window, view, render and tool settings, a timed input script, the
// run length and checks. main() only parses the command line, loads the
// block definitions and the scenario, and runs it (app.cpp).
//
//   --scenario PATH      the scenario (default: scenarios/v0.1-scene.json),
//                        interactive unless it sets `frames` or --capture
//   --capture FILE.png   write the final image and exit (the run length is
//                        the scenario's `frames`, or 20 frames past its last
//                        event, at least 60)
//   --gpu-report         at exit, print each pass's mean GPU time over the
//                        run (after a 120-frame warm-up)
//   --check-absorbance   run the scenario's checks.absorbance cases; exits
//                        non-zero on any failure (glass frames are off for it)
//   --check-quads        run the shaders' packed-quad unpacking over pinned
//                        quads and compare with the C++ (quad_check.h);
//                        exits non-zero on any difference, drawing no frame
//   --inject-fault NAME  tests only: make the mistake a built-in fatal check
//                        guards against, so the test sees it fire
//                        (timeline-wait: wait for a value never signalled;
//                        upload-over-budget: install past the copy budget;
//                        older-descriptor: install a mesh older than the
//                        installed one; dead-record: free a drawn range)
//                        (device-lost: report a device loss, as if a submit
//                        had returned VK_ERROR_DEVICE_LOST)
//   --log FILE           also write the log to FILE, with each line's time,
//                        frame, thread, level and channel (log.h)
//   --dump-telemetry FILE  at exit, write every metric (telemetry.h) as JSON:
//                        the run window, after a 120-frame warm-up
//   --blocks DIR         block definitions directory (default: assets/blocks)
//   --check-blocks       load the definitions, report, and exit (no window;
//                        non-zero if any definition is rejected)
//   --dump-terrain DIR   write the toy terrain as images to DIR and exit (no
//                        window, no GPU; terrain_dump.h), with
//   --seed TEXT          its seed (ASCII; default "lantern") and
//   --at X,Y             the viewpoint's column (default 0,0)
// Every other setting is a scenario field; the old flags are rejected with
// the field that replaced them. Exit status is non-zero if the validation
// layers reported any error, or (Debug builds) if the validation layer is
// unavailable or a block definition is rejected.
//
// BEACON_GPU=<part of a device name> picks the Vulkan device by name
// (default: a discrete GPU before an integrated one; vk_context.cpp).
// BEACON_GLFW_PLATFORM=x11|wayland forces GLFW's window-system backend
// (default: GLFW's own choice, which prefers Wayland when available).

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string>
#include <string_view>
#include <utility>

#include <GLFW/glfw3.h>

#include "app.h"
#include "blocks.h"
#include "log.h"
#include "telemetry.h"
#include "scenario.h"
#include "terrain_dump.h"
#include "vk_context.h"

namespace {

struct CommandLine {
    RunOptions run;
    std::string scenario = BEACON_SCENARIO_DIR "/v0.1-scene.json";
    std::string blocksDir = BEACON_ASSET_DIR "/blocks";
    std::string logFile;
    bool checkBlocks = false;
    TerrainDumpOptions dump;  // dump.dir set: --dump-terrain
};

// Flags v0.2.0 replaced with scenario fields (scenarios/README.md).
constexpr std::pair<std::string_view, std::string_view> kRemovedFlags[] = {
    {"--frames", "frames"},
    {"--view", "view.buffer"},
    {"--stats", "view.screens: \"stats\""},
    {"--wireframe", "view.features: \"wireframe\""},
    {"--orientation", "view.features: \"orientation\""},
    {"--lighting", "view.screens: \"tuning\" and view.features: \"lightGizmos\", \"heatmap\""},
    {"--targeting", "view.features: \"targeting\" and view.screens: \"inspector\""},
    {"--input", "view.features: \"input\""},
    {"--bounds", "view.features: \"bounds\""},
    {"--edit-set", "view.features: \"editSet\""},
    {"--preview", "view.preview"},
    {"--oit-view", "render.oitView"},
    {"--translucent-order", "render.faceOrder"},
    {"--moment-bias", "render.momentBias"},
    {"--no-glass-frames", "render.glassFrames"},
    {"--anisotropy", "render.anisotropy"},
    {"--no-variants", "render.variants"},
    {"--merged-quad", "render.mesher"},
    {"--patch", "tools.patch"},
    {"--consume", "tools.consume"},
    {"--cam", "camera.pos"},
    {"--look", "camera.look"},
    {"--click-at", "events: {\"frame\", \"click\"}"},
    {"--key-at", "events: {\"frame\", \"key\"}"},
    {"--hold-key", "events: {\"frame\", \"hold\", \"until\"}"},
    {"--wheel-at", "events: {\"frame\", \"wheel\"}"},
    {"--resize-at", "window.resize"},
};

[[noreturn]] void usage(const std::string& message) {
    LOG_ERROR(Engine, "%s", message.c_str());
    logging::logger().pump();
    std::exit(2);
}

CommandLine parseCommandLine(int argc, char** argv) {
    CommandLine c;
    for (int i = 1; i < argc; ++i) {
        const std::string_view a = argv[i];
        auto value = [&]() -> std::string {
            if (i + 1 >= argc) usage("missing value for " + std::string(a));
            return argv[++i];
        };
        if (a == "--scenario") c.scenario = value();
        else if (a == "--capture") c.run.capture = value();
        else if (a == "--gpu-report") c.run.gpuReport = true;
        else if (a == "--check-absorbance") c.run.checkAbsorbance = true;
        else if (a == "--check-quads") c.run.checkQuads = true;
        else if (a == "--inject-fault") c.run.fault = value();
        else if (a == "--blocks") c.blocksDir = value();
        else if (a == "--log") c.logFile = value();
        else if (a == "--dump-telemetry") c.run.dumpTelemetry = value();
        else if (a == "--check-blocks") c.checkBlocks = true;
        else if (a == "--dump-terrain") c.dump.dir = value();
        else if (a == "--seed") c.dump.seed = value();
        else if (a == "--at") {
            const std::string v = value();
            long long x = 0, y = 0;
            if (std::sscanf(v.c_str(), "%lld,%lld", &x, &y) != 2) usage("--at wants X,Y");
            c.dump.x = x;
            c.dump.y = y;
        }
        else {
            for (const auto& [flag, field] : kRemovedFlags)
                if (a == flag)
                    usage(std::string(a) + " was removed in v0.2.0: set the scenario field " + std::string(field) +
                          " (scenarios/README.md)");
            usage("unknown argument: " + std::string(a));
        }
    }
    return c;
}

}  // namespace

namespace {

int runMain(const CommandLine& cl) {
    LOG_INFO(Engine, "Beacon %s", BEACON_VERSION);
    // The variables were SANDBOX_* before the engine was named Beacon
    // (v0.2.8): one still set would otherwise be ignored without a word.
    for (const auto& [old, now] : {std::pair{"SANDBOX_GPU", "BEACON_GPU"}, std::pair{"SANDBOX_GLFW_PLATFORM", "BEACON_GLFW_PLATFORM"}})
        if (std::getenv(old)) LOG_WARN(Engine, "%s is ignored: it is now %s", old, now);

    // Block definitions: CPU only, so this also runs without a display.
    const BlockRegistry registry = BlockRegistry::load(cl.blocksDir);
    for (const std::string& e : registry.errors())
        LOG_ERROR(Assets, "block definition rejected: %s", e.c_str());
    LOG_INFO(Assets, "%zu block type(s), %zu texture layer(s) from %s", registry.defs().size(), registry.layers().size(),
             cl.blocksDir.c_str());
    if (cl.checkBlocks) return registry.errors().empty() ? 0 : 1;
    if (!cl.dump.dir.empty()) return runTerrainDump(cl.dump);
#ifdef BEACON_VALIDATION
    if (!registry.errors().empty()) {
        LOG_ERROR(Assets, "Debug builds refuse to run with rejected block definitions");
        return 1;
    }
#endif

    std::string error;
    const auto scenario = loadScenario(cl.scenario, error);
    if (!scenario) {
        LOG_ERROR(Scenario, "scenario %s", error.c_str());
        return 2;
    }

    // Validation must not fail silently. Checked before GLFW so it needs no
    // display: a Debug build without the layer exits non-zero right here.
#ifdef BEACON_VALIDATION
    const bool validation = validationLayerAvailable();
    LOG_INFO(Engine, "validation: %s", validation ? "on" : "off");
    if (!validation) {
        LOG_ERROR(Engine, "Debug build requires VK_LAYER_KHRONOS_validation, which is not available "
                          "(install vulkan-validationlayers, or check VK_LOADER_LAYERS_DISABLE / VK_LAYER_PATH)");
        return 1;
    }
#else
    const bool validation = false;
    LOG_INFO(Engine, "validation: off");
#endif

    if (const char* p = std::getenv("BEACON_GLFW_PLATFORM")) {
        const std::string platform = p;
        if (platform == "x11") glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_X11);
        else if (platform == "wayland") glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_WAYLAND);
    }
    if (!glfwInit()) {
        LOG_ERROR(Engine, "glfwInit failed (no display?)");
        return 1;
    }
    int rc = 1;
    try {
        rc = run(cl.run, *scenario, validation, registry);
    } catch (const std::exception& e) {
        LOG_ERROR(Engine, "fatal: %s", e.what());
    }
    glfwTerminate();
    return rc;
}

}  // namespace

int main(int argc, char** argv) {
    logging::setThreadName("main");
    telemetry::registry().attachThread();
    const CommandLine cl = parseCommandLine(argc, argv);
    if (!cl.logFile.empty() && !logging::logger().openFile(cl.logFile.c_str())) usage("--log: cannot open " + cl.logFile);
    const int rc = runMain(cl);
    logging::logger().pump();
    return rc;
}
