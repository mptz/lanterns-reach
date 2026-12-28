// Tests: input. Registered through beacon_tests.cpp.

#include "test_support.h"

namespace {

using namespace orient;

// --- hands, hotbars, use repeat --------------------------------------------------

Hotbar threeSlots() { return Hotbar({Item::blockStack(1), Item::blockStack(2), Item::blockStack(3)}); }

void testHotbar() {
    Hotbar h = threeSlots();
    CHECK(h.selected() == 0 && h.held() && h.held()->block == 1);
    h.scroll(-1);
    CHECK(h.selected() == 2);  // wraps backward
    h.scroll(+1);
    CHECK(h.selected() == 0);  // and forward
    h.select(1);
    h.setBare();
    CHECK(h.isBare() && !h.held() && h.lastSelected() == 1);
    h.scroll(+1);
    CHECK(h.selected() == 1);  // the wheel resumes at the last selected slot (bare is not a stop)
    h.setBare();
    h.select(2);
    CHECK(h.selected() == 2);  // selecting a slot leaves bare
    h.select(7);
    CHECK(h.selected() == 2);  // no slot 8: ignored
    h.pick(3);
    CHECK(h.selected() == 2);  // already on the hotbar: just select it
    h.pick(9);
    CHECK(h.selected() == 2 && h.slots()[2].block == 9);  // not on it: replaces the selected slot
    h.select(0);
    h.setBare();
    h.pick(8);
    CHECK(h.selected() == 0 && h.slots()[0].block == 8);  // bare: replaces the last selected slot
    CHECK(h.slots().size() == 3);

    Hands hands;  // right-handed
    CHECK(hands.main() == Hand::Right && hands.off() == Hand::Left);
    hands.bar(Hand::Right) = threeSlots();
    hands.bar(Hand::Right).select(2);
    hands.bar(Hand::Left) = Hotbar({Item::pick()});
    hands.swapHotbars();  // each hotbar keeps its selection
    CHECK(hands.bar(Hand::Left).selected() == 2 && hands.bar(Hand::Left).held()->block == 3);
    CHECK(hands.bar(Hand::Right).held()->kind == Item::Kind::Pick);
}

void testUseRepeater() {
    UseRepeater r;
    CHECK(r.update(true, true, 0.0) == 1);    // fires on press
    CHECK(r.update(true, false, 0.2) == 0);   // still inside the 250 ms delay
    CHECK(r.update(true, false, 0.25) == 1);  // first repeat at 250 ms
    CHECK(r.update(true, false, 0.40) == 0);
    CHECK(r.update(true, false, 0.45) == 1);  // then every 200 ms
    CHECK(r.update(true, false, 0.86) == 2);  // a long frame catches up (repeats due at 0.65 and 0.85)
    CHECK(r.update(false, false, 0.9) == 0);  // released
    CHECK(r.update(true, false, 1.5) == 0);   // held without a press we saw: nothing
}

// --- intention layer ------------------------------------------------------------------

// v0.1.8: F swaps the hotbars; R is unbound.
void testSwapKey() {
    IntentionLayer layer(Hand::Right);
    layer.push({Device::Key, GLFW_KEY_R, true, false});
    CHECK(layer.process({}).fired.empty());
    layer.push({Device::Key, GLFW_KEY_F, true, false});
    const IntentionFrame f = layer.process({});
    CHECK(f.fired.size() == 1 && f.fired[0].kind == IntentionKind::SwapHotbars);
}

// v0.1.8: free flight is camera-relative; C/V move along the camera's up
// (right × forward), perpendicular to the look direction.
void testCameraRelativeAscend() {
    Camera cam;
    cam.yaw = 0.0;      // looking along +x …
    cam.pitch = -1.0;   // … and down
    const glm::dvec3 u = cam.up();
    CHECK(std::abs(glm::dot(u, cam.forward())) < 1e-12 && std::abs(glm::dot(u, cam.right())) < 1e-12);
    CHECK(std::abs(glm::length(u) - 1.0) < 1e-12);
    const WorldPos start = cam.position;
    cam.update({.up = 1.0}, 0.5);
    const glm::dvec3 d = cam.position - start;
    CHECK(d.x > 0.0 && d.z > 0.0 && std::abs(d.y) < 1e-12);  // forward-and-up in the world, not straight up
    CHECK(std::abs(glm::dot(glm::normalize(d), cam.forward())) < 1e-12);
    cam.pitch = 0.0;  // level: up is world up
    CHECK(glm::length(cam.up() - glm::dvec3(0, 0, 1)) < 1e-12);
}

// v0.2.34: the fly speed scales free flight, fast or not, up to ten times
// (clamped there); F11 toggles fullscreen (v0.2.33).
void testFlySpeed() {
    auto moved = [](double scale, bool fast) {
        Camera cam;
        cam.speedScale = scale;
        cam.update({.forward = 1.0, .fast = fast}, 0.5);
        return cam.position.x;
    };
    const double base = moved(1.0, false), fastBase = moved(1.0, true);
    CHECK(std::abs(base - Camera::baseSpeed(false) * 0.5) < 1e-9 && fastBase > base);
    CHECK(std::abs(moved(10.0, false) - 10.0 * base) < 1e-9 && std::abs(moved(10.0, true) - 10.0 * fastBase) < 1e-9);
    CHECK(std::abs(moved(25.0, false) - 10.0 * base) < 1e-9 && std::abs(moved(0.5, false) - base) < 1e-9);
    IntentionLayer layer(Hand::Right);
    layer.push({Device::Key, GLFW_KEY_F11, true, false});
    const IntentionFrame f = layer.process({});
    CHECK(f.fired.size() == 1 && f.fired[0].kind == IntentionKind::ToggleFullscreen);
}

void testTravelKeys() {
    // J jumps to the aim (SurveyorDraw::groundAlong, tests_terrain_tree);
    // ? is Shift + / only.
    IntentionLayer layer(Hand::Right);
    layer.push({Device::Key, GLFW_KEY_J, true, false});
    const IntentionFrame f = layer.process({});
    CHECK(f.fired.size() == 1 && f.fired[0].kind == IntentionKind::JumpToAim);
    layer.push({Device::Key, GLFW_KEY_J, false, false});
    layer.push({Device::Key, GLFW_KEY_SLASH, true, true});
    const IntentionFrame q = layer.process({});
    CHECK(q.fired.size() == 1 && q.fired[0].kind == IntentionKind::Teleport);
    layer.push({Device::Key, GLFW_KEY_SLASH, false, true});
    layer.push({Device::Key, GLFW_KEY_SLASH, true, false});
    CHECK(layer.process({}).fired.empty());  // plain /: nothing
    layer.push({Device::Key, GLFW_KEY_SLASH, false, false});
    layer.push({Device::Key, GLFW_KEY_EQUAL, true, false});
    const IntentionFrame l = layer.process({});
    CHECK(l.fired.size() == 1 && l.fired[0].kind == IntentionKind::Land);
    layer.push({Device::Key, GLFW_KEY_EQUAL, false, false});
    layer.push({Device::Key, GLFW_KEY_L, true, false});
    const IntentionFrame lamp = layer.process({});
    CHECK(lamp.fired.size() == 1 && lamp.fired[0].kind == IntentionKind::ToggleLamp);
}

void testIntentions() {
    IntentionLayer layer(Hand::Right);
    auto press = [&](Device d, int code, bool shift = false) { layer.push({d, code, true, shift}); };
    auto release = [&](Device d, int code) { layer.push({d, code, false, false}); };

    // Shift routing: 1–9 and the wheel are main-hand; Shift+ is the off hand.
    press(Device::Key, GLFW_KEY_3);
    press(Device::Key, GLFW_KEY_3, true);
    press(Device::Wheel, -1);
    press(Device::Wheel, +1, true);
    press(Device::Key, GLFW_KEY_H, true);
    press(Device::MouseButton, GLFW_MOUSE_BUTTON_RIGHT);
    press(Device::MouseButton, GLFW_MOUSE_BUTTON_LEFT, true);
    press(Device::Key, GLFW_KEY_F2, true);
    press(Device::Key, GLFW_KEY_E);  // unbound
    IntentionFrame f = layer.process({});
    CHECK(f.fired.size() == 8);
    if (f.fired.size() == 8) {
        CHECK(f.fired[0].kind == IntentionKind::SelectSlot && f.fired[0].hand == Hand::Right && f.fired[0].arg == 2);
        CHECK(f.fired[1].kind == IntentionKind::SelectSlot && f.fired[1].hand == Hand::Left && f.fired[1].arg == 2);
        CHECK(f.fired[2].kind == IntentionKind::Scroll && f.fired[2].hand == Hand::Right && f.fired[2].arg == +1);
        CHECK(f.fired[3].kind == IntentionKind::Scroll && f.fired[3].hand == Hand::Left && f.fired[3].arg == -1);
        CHECK(f.fired[4].kind == IntentionKind::Bare && f.fired[4].hand == Hand::Left);
        CHECK(f.fired[5].kind == IntentionKind::Use && f.fired[5].hand == Hand::Right && !f.fired[5].secondary);
        CHECK(f.fired[6].kind == IntentionKind::Use && f.fired[6].hand == Hand::Left && f.fired[6].secondary);
        CHECK(f.fired[7].kind == IntentionKind::CycleBufferView && f.fired[7].secondary);
    }
    CHECK(f.useHeld[1] && !f.useHeld[0]);  // RMB primary held; LMB was a secondary
    CHECK(f.contexts.size() == 1 && f.contexts[0] == "gameplay");

    // Continuous intentions from held keys; Shift doesn't block them.
    press(Device::Key, GLFW_KEY_W, true);
    press(Device::Key, GLFW_KEY_A);
    press(Device::Key, GLFW_KEY_C);
    press(Device::Key, GLFW_KEY_CAPS_LOCK);
    f = layer.process({});
    CHECK(f.fired.empty() && f.forward == 1.0 && f.right == -1.0 && f.up == 1.0 && f.fast);

    // The dev-UI context: while ImGui wants the keyboard, held keys stop
    // driving movement and new key presses are swallowed; the mouse still works.
    press(Device::Key, GLFW_KEY_F);
    press(Device::MouseButton, GLFW_MOUSE_BUTTON_MIDDLE);
    f = layer.process({.devUiWantsMouse = false, .devUiWantsKeyboard = true});
    CHECK(f.forward == 0.0 && !f.fast && f.contexts.size() == 2 && f.contexts[1] == "dev-ui (keyboard)");
    CHECK(f.fired.size() == 1 && f.fired[0].kind == IntentionKind::PickBlock);
    // Releases pass through even while swallowed, so nothing stays held.
    release(Device::Key, GLFW_KEY_W);
    release(Device::MouseButton, GLFW_MOUSE_BUTTON_RIGHT);
    f = layer.process({.devUiWantsMouse = true, .devUiWantsKeyboard = true});
    f = layer.process({});
    CHECK(f.forward == 0.0 && f.right == -1.0 && !f.useHeld[1]);
    // A mouse press while ImGui wants the mouse fires nothing and isn't held.
    press(Device::MouseButton, GLFW_MOUSE_BUTTON_LEFT);
    f = layer.process({.devUiWantsMouse = true});
    CHECK(f.fired.empty());
    f = layer.process({});
    CHECK(!f.useHeld[0]);
}


}  // namespace

// The developer views' keys (input/debug-keys, two tiers): function keys
// fire ToggleScreen; Right Alt held pushes the dev-features context, whose
// letters toggle features; letters it doesn't bind fall through; keys held
// before Right Alt keep their gameplay meaning; the dev UI swallows them.
void testDevViewKeys() {
    IntentionLayer layer(Hand::Right);
    auto press = [&](int code) { layer.push({Device::Key, code, true, false}); };
    auto release = [&](int code) { layer.push({Device::Key, code, false, false}); };

    press(GLFW_KEY_F1);
    press(GLFW_KEY_F2);
    press(GLFW_KEY_F7);
    IntentionFrame f = layer.process({});
    CHECK(f.fired.size() == 3);
    if (f.fired.size() == 3) {
        CHECK(f.fired[0].kind == IntentionKind::ToggleScreen && f.fired[0].arg == 1);
        CHECK(f.fired[1].kind == IntentionKind::CycleBufferView && !f.fired[1].secondary);
        CHECK(f.fired[2].kind == IntentionKind::ToggleScreen && f.fired[2].arg == 7);
    }
    release(GLFW_KEY_F1);
    release(GLFW_KEY_F2);
    release(GLFW_KEY_F7);

    // W held first (moving), then Right Alt: still moving; Right Alt + L, H
    // toggle features; Right Alt + A still moves; nothing else fires.
    press(GLFW_KEY_W);
    press(GLFW_KEY_RIGHT_ALT);
    press(GLFW_KEY_L);
    press(GLFW_KEY_H);
    press(GLFW_KEY_A);
    f = layer.process({});
    CHECK(f.devModifierHeld && f.forward == 1.0 && f.right == -1.0);
    CHECK(f.fired.size() == 2);
    if (f.fired.size() == 2) {
        CHECK(f.fired[0].kind == IntentionKind::ToggleFeature && f.fired[0].arg == static_cast<int>(Feature::LightGizmos));
        CHECK(f.fired[1].kind == IntentionKind::ToggleFeature && f.fired[1].arg == static_cast<int>(Feature::Heatmap));
    }
    CHECK(f.contexts.size() == 2 && f.contexts[1] == "dev features (Right Alt)");
    release(GLFW_KEY_W);
    release(GLFW_KEY_L);
    release(GLFW_KEY_H);
    release(GLFW_KEY_A);
    // With Right Alt held, W toggles the wireframe and doesn't move.
    press(GLFW_KEY_W);
    f = layer.process({});
    CHECK(f.forward == 0.0 && f.fired.size() == 1 && f.fired[0].kind == IntentionKind::ToggleFeature &&
          f.fired[0].arg == static_cast<int>(Feature::Wireframe));
    release(GLFW_KEY_W);
    release(GLFW_KEY_RIGHT_ALT);
    // Right Alt released: W moves again, H is bare hands again.
    press(GLFW_KEY_W);
    press(GLFW_KEY_H);
    f = layer.process({});
    CHECK(!f.devModifierHeld && f.forward == 1.0 && f.fired.size() == 1 && f.fired[0].kind == IntentionKind::Bare);
    release(GLFW_KEY_W);
    release(GLFW_KEY_H);
    // The dev UI wanting the keyboard swallows Right Alt's letters too.
    press(GLFW_KEY_RIGHT_ALT);
    layer.process({});
    press(GLFW_KEY_B);
    f = layer.process({.devUiWantsMouse = false, .devUiWantsKeyboard = true});
    CHECK(f.fired.empty());
    release(GLFW_KEY_B);
    release(GLFW_KEY_RIGHT_ALT);
    layer.process({});
}

// The table of screens and features: names and mnemonics unique; every
// feature bound to its letter in the dev-features context and every screen
// to its function key; function keys toggle screens and favourites.
void testDevViewTable() {
    for (std::size_t i = 0; i < kScreenCount; ++i)
        for (std::size_t j = i + 1; j < kScreenCount; ++j)
            CHECK(std::string(info(static_cast<Screen>(i)).name) != info(static_cast<Screen>(j)).name &&
                  info(static_cast<Screen>(i)).fkey != info(static_cast<Screen>(j)).fkey);
    for (std::size_t i = 0; i < kFeatureCount; ++i) {
        const FeatureInfo& a = info(static_cast<Feature>(i));
        for (std::size_t j = i + 1; j < kFeatureCount; ++j)
            CHECK(std::string(a.name) != info(static_cast<Feature>(j)).name && a.mnemonic != info(static_cast<Feature>(j)).mnemonic);
        CHECK(featureNamed(a.name) == static_cast<Feature>(i));
        bool bound = false;
        for (const Binding& b : bindings())
            bound = bound || (b.context == Context::DevFeatures && b.kind == IntentionKind::ToggleFeature &&
                              b.arg == static_cast<int>(i) && b.code == GLFW_KEY_A + (a.mnemonic - 'A'));
        CHECK(bound);
    }
    for (std::size_t i = 0; i < kScreenCount; ++i) {
        const ScreenInfo& s = info(static_cast<Screen>(i));
        CHECK(screenNamed(s.name) == static_cast<Screen>(i) && screenOnKey(s.fkey) == static_cast<Screen>(i));
        bool bound = false;
        for (const Binding& b : bindings())
            bound = bound || (b.kind == IntentionKind::ToggleScreen && b.arg == s.fkey && b.code == GLFW_KEY_F1 + s.fkey - 1);
        CHECK(bound);
    }
    CHECK(!screenOnKey(2) && !screenNamed("overlays") && !featureNamed("stats"));
    DevViews v;
    CHECK(v.pressFunctionKey(1) && v.shown(Screen::Stats));
    CHECK(v.pressFunctionKey(1) && !v.shown(Screen::Stats));
    CHECK(!v.pressFunctionKey(6) && !v.pressFunctionKey(2));  // an unbound favourite; F2 is the buffer view's
    v.favourites[0] = Screen::Inspector;
    CHECK(v.pressFunctionKey(6) && v.shown(Screen::Inspector));
    v.toggle(Feature::Bounds);
    CHECK(v.on(Feature::Bounds) && !v.on(Feature::Wireframe));
}

void runInputTests() {
    testHotbar();
    testUseRepeater();
    testSwapKey();
    testCameraRelativeAscend();
    testTravelKeys();
    testFlySpeed();
    testIntentions();
    testDevViewKeys();
    testDevViewTable();
}
