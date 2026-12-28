// Tests: scenario. Registered through beacon_tests.cpp.

#include "test_support.h"

#include <filesystem>
#include <fstream>

namespace {

using namespace orient;

// --- v0.2.0: scenario files ----------------------------------------------------------

void testScenarioParse() {
    std::string err;
    // Defaults: the v0.1 start view, 1280×720, lit, no events, unlimited
    // interactive; capturing runs 60 frames.
    const auto empty = parseScenario("{}", ".", err);
    CHECK(empty && empty->generator == "empty" && empty->width == 1280 && empty->height == 720 && empty->bufferView == 1);
    CHECK(empty && !empty->runFrames(false) && empty->runFrames(true) == 60L);
    // Every section.
    const auto s = parseScenario(R"({
        "world": {"generator": "empty"},
        "scene": [{"fill": "stone", "from": [0,0,0], "to": [1,1,0]}, {"place": "log", "at": [3,4,5], "rotation": 8}],
        "camera": {"pos": [1, 2, 3.5], "look": [4, 5, 6]},
        "window": {"size": [800, 600], "resize": {"frame": 40, "size": [640, 480]}},
        "view": {"buffer": "variant", "screens": ["stats", "launcher"], "features": ["editSet"], "preview": true,
                 "tabs": {"stats": "render"}},
        "render": {"anisotropy": 4, "variants": false, "glassFrames": false, "momentBias": 1e-3,
                   "faceOrder": "shuffle:7", "oitView": 2, "mesher": "unmerged"},
        "tools": {"patch": 3, "consume": true},
        "events": [{"frame": 5, "key": "x"}, {"frame": 2, "hold": "x", "until": 9, "shift": true},
                   {"frame": 7, "click": "right"}, {"frame": 8, "wheel": "down"}],
        "checks": {"absorbance": [{"name": "c", "eye": [0,0,0], "look": [1,0,0], "cubes": [{"at": [1,0,0], "type": "glass_blue"}]}]}
    })", ".", err);
    CHECK(s.has_value());
    if (!s) return;
    CHECK(s->generator == "empty" && s->scene.size() == 2 && s->scene[1].rotation == 8 && s->scene[1].from == CellPos{3, 4, 5});
    CHECK(s->camera.z == 3.5 && s->look && s->look->y == 5.0 && s->width == 800 && s->resizeFrame == 40L && s->resizeWidth == 640);
    CHECK(s->bufferView == 7 && s->screens.test(static_cast<std::size_t>(Screen::Stats)) &&
          s->screens.test(static_cast<std::size_t>(Screen::Launcher)) && s->screens.count() == 2);
    CHECK(s->tabs[static_cast<std::size_t>(Screen::Stats)] == tabNamed(Screen::Stats, "render") &&
          !s->tabs[static_cast<std::size_t>(Screen::Launcher)]);
    CHECK(s->features.test(static_cast<std::size_t>(Feature::EditSet)) && s->features.count() == 1);
    CHECK(s->preview && s->anisotropy == 4.0f && !s->variants && !s->glassFrames && s->oitView == 2 && s->mesher == Mesher::Unmerged);
    CHECK(s->faceOrder.kind == FaceOrder::Kind::Shuffle && s->faceOrder.seed == 7 && s->patch == 3 && s->consume);
    CHECK(s->absorbance.size() == 1 && s->absorbance[0].cubes.size() == 1);
    // Events expand to raw press/release pairs, sorted by frame (stable):
    // hold 2→9, key 5/6, click 7/8, wheel 8 (no release).
    CHECK(s->events.size() == 7);
    CHECK(s->events[0].frame == 2 && s->events[0].event.press && s->events[0].event.shift);
    CHECK(s->events[1].frame == 5 && s->events[1].event.code == GLFW_KEY_X && s->events[2].frame == 6 && !s->events[2].event.press);
    CHECK(s->events.back().frame == 9 && !s->events.back().event.press);
    // Length: 20 past the last press (wheel at 8 → 28), but 60 past the resize at 40 → 100.
    CHECK(s->runFrames(true) == 100L && !s->runFrames(false));
    // v0.1's dense grid is gone: world.grid is rejected, naming its replacement.
    const auto grid = parseScenario(R"({"world": {"grid": 16}})", ".", err);
    CHECK(!grid && err.find("world.grid") != std::string::npos && err.find("world.generator") != std::string::npos);
    CHECK(!parseScenario(R"({"world": {"generator": "flat"}})", ".", err) && err.find("world.generator") != std::string::npos);
    // v0.1.8's merged-quad harness is gone: render.mergedQuad is rejected, naming its replacement.
    const auto merged = parseScenario(R"({"render": {"mergedQuad": true}})", ".", err);
    CHECK(!merged && err.find("render.mergedQuad") != std::string::npos && err.find("render.mesher") != std::string::npos);
    CHECK(!parseScenario(R"({"render": {"mesher": "voxel"}})", ".", err) && err.find("render.mesher") != std::string::npos);
    const auto def = parseScenario("{}", ".", err);
    CHECK(def && def->mesher == Mesher::Greedy);
    // window.fullscreen (v0.2.33): true (the monitor's mode), or a size (a mode change); windowed by default.
    const auto fs = parseScenario(R"({"window": {"fullscreen": true}})", ".", err);
    const auto fsSized = parseScenario(R"({"window": {"fullscreen": [1280, 720]}})", ".", err);
    CHECK(def && !def->fullscreen && fs && fs->fullscreen && fs->fullscreenWidth == 0 && fsSized && fsSized->fullscreen &&
          fsSized->fullscreenWidth == 1280 && fsSized->fullscreenHeight == 720);
    CHECK(!parseScenario(R"({"window": {"fullscreen": "yes"}})", ".", err) && err.find("window.fullscreen") != std::string::npos);
    // terrain.rungRadius, handover, reach3D (octree stage 4b): positive numbers; terrain.rungs is rejected.
    const auto rungs = parseScenario(R"({"terrain": {"rungRadius": 200, "handover": 900, "reach3D": 1800}})", ".", err);
    CHECK(rungs && rungs->rungRadius == 200.0 && rungs->handover == 900.0 && rungs->reach3D == 1800.0 && !def->rungRadius);
    CHECK(!parseScenario(R"({"terrain": {"rungRadius": -1}})", ".", err) && err.find("terrain.rungRadius") != std::string::npos);
    CHECK(!parseScenario(R"({"terrain": {"rungs": [200, 400, 900, 1800]}})", ".", err));
    // render.slopeNormals (v0.2.15 step d2): [start, end], ordered.
    const auto sn = parseScenario(R"({"render": {"slopeNormals": [100, 900]}})", ".", err);
    CHECK(sn && sn->slopeNormals && (*sn->slopeNormals)[1] == 900.0f && !def->slopeNormals);
    CHECK(!parseScenario(R"({"render": {"slopeNormals": [900, 100]}})", ".", err) && err.find("render.slopeNormals") != std::string::npos);
    // terrain.farPixels (v0.2.15 step d): positive.
    const auto px = parseScenario(R"({"terrain": {"farPixels": 4}})", ".", err);
    CHECK(px && px->farPixels == 4.0 && !def->farPixels);
    CHECK(!parseScenario(R"({"terrain": {"farPixels": 0}})", ".", err) && err.find("terrain.farPixels") != std::string::npos);
    // terrain.blockSpacingMax (v0.2.15): 4 or 8.
    const auto bs = parseScenario(R"({"terrain": {"blockSpacingMax": 4}})", ".", err);
    CHECK(bs && bs->blockSpacingMax == 4 && !def->blockSpacingMax);
    CHECK(!parseScenario(R"({"terrain": {"blockSpacingMax": 2}})", ".", err) && err.find("terrain.blockSpacingMax") != std::string::npos);
    // terrain.gains and terrain.caveFloor (v0.2.15, tuning by eye): gains per
    // tier in (0, 1], in Tier's order; the floor in [−1, 1].
    const auto tg = parseScenario(R"({"terrain": {"gains": {"far": 0.7}, "caveFloor": 0.05}})", ".", err);
    CHECK(tg && !tg->gains[0] && tg->gains[1] == 0.7 && tg->caveFloor == 0.05);
    CHECK(!def->gains[1] && !def->caveFloor);
    CHECK(!parseScenario(R"({"terrain": {"gains": {"far": 0}}})", ".", err) && err.find("terrain.gains.far") != std::string::npos);
    CHECK(!parseScenario(R"({"terrain": {"gains": {"mid": 0.5}}})", ".", err) && err.find("terrain.gains") != std::string::npos);
    CHECK(!parseScenario(R"({"terrain": {"caveFloor": 2}})", ".", err) && err.find("terrain.caveFloor") != std::string::npos);
    struct Bad { const char* text; const char* where; };
    // terrain.erosion (v0.2.15 step h): decay, at and spread, and each
    // landmass octave's contrast by wavelength; each optional.
    const auto er = parseScenario(R"({"terrain": {"erosion": {"decay": 0.4, "spread": 2, "contrast": {"262144": 0.1, "32768": 0.9, "4": 0}}}})", ".", err);
    CHECK(er && er->erosionDecay == 0.4 && er->erosionSpread == 2.0 && !er->erosionAt && er->erosionContrast[0] == 0.1 &&
          er->erosionContrast[3] == 0.9 && er->erosionContrast[16] == 0.0 && !er->erosionContrast[1]);
    CHECK(!def->erosionDecay && !def->erosionContrast[0] && !def->erosionContrast[16]);
    for (const Bad& b : {Bad{R"({"terrain": {"erosion": {"decay": 1}}})", "terrain.erosion.decay"},
                         Bad{R"({"terrain": {"erosion": {"contrast": {"32768": 1}}}})", "terrain.erosion.contrast.32768"},
                         Bad{R"({"terrain": {"erosion": {"contrast": {"3000": 0.5}}}})", "terrain.erosion.contrast.3000"},
                         Bad{R"({"terrain": {"erosion": {"contrast": [0.5]}}})", "terrain.erosion.contrast"},
                         Bad{R"({"terrain": {"erosion": {"far": {"max": 1}}}})", "terrain.erosion"},
                         Bad{R"({"terrain": {"erosion": {"knee": 0.1}}})", "terrain.erosion"},
                         Bad{R"({"terrain": {"erosion": {"fine": {}}}})", "terrain.erosion"},
                         Bad{R"({"terrain": {"erosion": 3}})", "terrain.erosion"}})
        CHECK(!parseScenario(b.text, ".", err) && err.find(b.where) != std::string::npos);
    // The default start: the toy terrain from a new seed
    // each run, no camera (a random start). No default view: a chunk-world
    // file without camera.pos fails to load.
    const auto st = loadScenario(BEACON_SCENARIO_DIR "/start.json", err);
    CHECK(st && st->generator == "toy" && st->randomSeed && !st->cameraPosSet && !st->look);
    CHECK(!def->randomSeed && !def->cameraPosSet && !def->look);
    for (const Bad& b : {Bad{R"({"world": {"randomSeed": 1}})", "world.randomSeed"}, Bad{R"({"camera": {"teleport": true}})", "camera"}})
        CHECK(!parseScenario(b.text, ".", err) && err.find(b.where) != std::string::npos);
    {
        const std::string path = (std::filesystem::temp_directory_path() / "beacon_no_camera.json").string();
        std::ofstream(path) << R"({"window": {"size": [640, 360]}})";
        CHECK(!loadScenario(path, err) && err.find("camera.pos") != std::string::npos);
        std::filesystem::remove(path);
    }
    // terrain.terraces' styles (v0.2.15 step j): windingF three integers,
    // windingR two, each in [0, 3]; blend (0, 1]; top [4, 262144].
    const auto tw = parseScenario(R"({"terrain": {"terraces": {"windingF": [1, 2, 3], "windingR": [0, 2], "blend": 0.2, "top": 32768}}})", ".", err);
    CHECK(tw && tw->terraceWindingF == std::array<int, 3>{1, 2, 3} && tw->terraceWindingR == std::array<int, 2>{0, 2} &&
          tw->terraceBlend == 0.2 && tw->terraceTop == 32768.0);
    CHECK(!def->terraceWindingF && !def->terraceWindingR && !def->terraceBlend && !def->terraceTop);
    for (const Bad& b : {Bad{R"({"terrain": {"terraces": {"windingF": [0, 2]}}})", "terrain.terraces.windingF"},
                         Bad{R"({"terrain": {"terraces": {"windingR": [0, 4]}}})", "terrain.terraces.windingR"},
                         Bad{R"({"terrain": {"terraces": {"windingF": [0, 1.5, 2]}}})", "terrain.terraces.windingF"},
                         Bad{R"({"terrain": {"terraces": {"blend": 0}}})", "terrain.terraces.blend"},
                         Bad{R"({"terrain": {"terraces": {"winding": 2}}})", "terrain.terraces"}})
        CHECK(!parseScenario(b.text, ".", err) && err.find(b.where) != std::string::npos);
    // render.sun (v0.2.17): each field optional; unset, the sun moves.
    const auto su = parseScenario(R"({"render": {"sun": {"mode": "fixed", "cycleMinutes": 2, "latitude": 40, "low": 3}}})", ".", err);
    CHECK(su && su->sun && su->sun->mode == SunSettings::Mode::Fixed && su->sun->cycleSeconds == 120.0 && su->sun->latitude == 40.0 &&
          su->sun->low == 3.0);
    CHECK(!def->sun && st && !st->sun);
    for (const Bad& b : {Bad{R"({"render": {"sun": {"mode": "spinning"}}})", "render.sun.mode"},
                         Bad{R"({"render": {"sun": {"cycleMinutes": 0}}})", "render.sun.cycleMinutes"},
                         Bad{R"({"render": {"sun": {"latitude": 90}}})", "render.sun.latitude"},
                         Bad{R"({"render": {"sun": {"tilt": 1}}})", "render.sun"}})
        CHECK(!parseScenario(b.text, ".", err) && err.find(b.where) != std::string::npos);
    // Camera moves (v0.2.18 a): kept by frame, and the run lasts 20 past the last.
    const auto mv = parseScenario(R"({"events": [{"frame": 70, "camera": {"pos": [1, 2, 3], "look": [4, 5, 6]}}]})", ".", err);
    CHECK(mv && mv->cameraMoves.size() == 1 && mv->cameraMoves[0].frame == 70 && mv->cameraMoves[0].pos.z == 3.0 &&
          mv->cameraMoves[0].look.x == 4.0 && mv->runFrames(true) == 90L && mv->events.empty());
    for (const Bad& b : {Bad{R"({"events": [{"frame": 1, "camera": {"pos": [1, 2, 3]}}]})", "events[0].camera"},
                         Bad{R"({"events": [{"frame": 1, "camera": {"pos": [1, 2, 3], "look": [1, 2, 4], "up": 1}}]})", "events[0].camera.up"},
                         Bad{R"({"events": [{"frame": 1, "camera": {"pos": [1, 2, 3], "look": [1, 2, 4]}, "shift": true}]})", "events[0].shift"}})
        CHECK(!parseScenario(b.text, ".", err) && err.find(b.where) != std::string::npos);
    // Unknown fields, keys and buttons are errors naming the field.
    for (const Bad& b : {Bad{R"({"camera": {"pos": [0,0,0], "zoom": 2}})", "camera.zoom"},
                         Bad{R"({"bogus": 1})", "bogus"},
                         Bad{R"({"events": [{"frame": 1, "key": "Q1"}]})", "events[0].key"},
                         Bad{R"({"events": [{"frame": 1, "click": "side"}]})", "events[0].click"},
                         Bad{R"({"view": {"buffer": "shiny"}})", "view.buffer"},
                         Bad{R"({"view": {"screens": ["stats", "f12"]}})", "view.screens[1]"},
                         Bad{R"({"view": {"features": ["stats"]}})", "view.features[0]"},
                         Bad{R"({"view": {"overlays": ["stats"]}})", "view.overlays"},
                         Bad{R"({"view": {"screens": ["stats"], "tabs": {"stats": "gpu"}}})", "view.tabs.stats"},
                         Bad{R"({"view": {"screens": ["stats"], "tabs": {"f12": "frame"}}})", "view.tabs.f12"},
                         Bad{R"({"view": {"screens": ["launcher"], "tabs": {"launcher": "frame"}}})", "view.tabs.launcher"},
                         Bad{R"({"view": {"tabs": {"tuning": "haze"}}})", "view.tabs.tuning"},
                         Bad{R"({"render": {"faceOrder": "sideways"}})", "render.faceOrder"},
                         Bad{R"({"scene": [{"fill": "stone", "from": [0,0,0]}]})", "scene[0]"},
                         Bad{R"({"scene": [{"place": "log", "at": [0,0,0], "rotation": 24}]})", "scene[0].rotation"},
                         Bad{R"({"tools": {"patch": 10}})", "tools.patch"}}) {
        CHECK(!parseScenario(b.text, ".", err));
        CHECK(err.find(b.where) != std::string::npos);
    }
    // view.overlays is rejected with what replaced each of its names.
    CHECK(!parseScenario(R"({"view": {"overlays": ["lighting", "targeting"]}})", ".", err));
    CHECK(err.find("removed in v0.2.7") != std::string::npos && err.find("lighting: view.screens [\"tuning\"]") != std::string::npos &&
          err.find("targeting: view.features [\"targeting\"]") != std::string::npos);
    CHECK(keyFromName("right_alt") == GLFW_KEY_RIGHT_ALT);
    CHECK(keyFromName("a") == GLFW_KEY_A && keyFromName("9") == GLFW_KEY_9 && keyFromName("F12") == GLFW_KEY_F12);
    CHECK(!keyFromName("F13") && !keyFromName("esc") && !keyFromName(""));
}

void testScenarioIncludeAndScene() {
    std::string err;
    // Include: the included file's fields are the defaults; scene appends,
    // sections override field by field, events replace (tests/fixtures/
    // include_base.json, a scene of its own: v0.2.19).
    const auto base = loadScenario(BEACON_TEST_DIR "/fixtures/include_base.json", err);
    CHECK(base.has_value());
    const auto s = parseScenario(R"({"include": "include_base.json",
                                     "camera": {"pos": [2.5, 2.5, 6.0]},
                                     "view": {"features": ["orientation"]},
                                     "events": [{"frame": 5, "key": "6"}],
                                     "scene": [{"place": "gravel", "at": [7, 7, 2]}]})",
                                 BEACON_TEST_DIR "/fixtures", err);
    CHECK(s.has_value());
    if (!base || !s) return;
    CHECK(s->scene.size() == base->scene.size() + 1 && s->absorbance.size() == 1 && base->absorbance.size() == 1);
    CHECK(s->camera.x == 2.5 && s->look && s->look->x == 4.0);  // pos overridden, look kept
    CHECK(s->features.test(static_cast<std::size_t>(Feature::Orientation)) &&
          !s->features.test(static_cast<std::size_t>(Feature::Targeting)));  // features replaced
    CHECK(base->events.size() == 4 && s->events.size() == 2);  // a key: its press and its release
    // The scene applied as one edit set: later operations overwrite earlier
    // ones, rotations land, the include's scene first.
    ChunkWorld g(registry());
    std::vector<std::string> warnings;
    g.apply(sceneEdits(*s, registry(), warnings));
    CHECK(warnings.empty());
    CHECK(testStates().type(g.probe({0, 0, 0})) == typeOf("stone") && testStates().type(g.probe({6, 6, 1})) == typeOf("stone"));
    CHECK(testStates().type(g.probe({2, 2, 1})) == typeOf("dirt") && g.probe({3, 3, 1}) == kAirState);
    CHECK(g.probe({0, 0, 2}) == registry().state(typeOf("log"), rotationAbout({0, 1, 0}, 90)));
    CHECK(testStates().type(g.probe({6, 6, 2})) == typeOf("glass_blue") && testStates().type(g.probe({7, 7, 2})) == typeOf("gravel"));
    CHECK(g.probe({0, 0, 8}) == kAirState);
    // A missing block type is skipped with one warning.
    const auto missing = parseScenario(R"({"scene": [{"place": "unobtainium", "at": [0,0,0]},
                                                     {"place": "unobtainium", "at": [1,0,0]}]})", ".", err);
    warnings.clear();
    CHECK(missing && sceneEdits(*missing, registry(), warnings).edits.empty() && warnings.size() == 1);
    // Every shipped scenario loads (the stored captures and the runs at them).
    for (const char* dir : {BEACON_SCENARIO_DIR "/headless", BEACON_SCENARIO_DIR "/captures"})
        for (const auto& e : std::filesystem::directory_iterator(dir)) {
            const bool ok = loadScenario(e.path().string(), err).has_value();
            CHECK(ok);
            if (!ok) std::printf("  %s\n", err.c_str());
        }
}


}  // namespace

void runScenarioTests() {
    testScenarioParse();
    testScenarioIncludeAndScene();
}
