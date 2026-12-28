#pragma once
// The intention layer (sim/player-embodiment, input/*): raw input maps to
// INTENTIONS through a stack of mapping contexts. The base context is
// gameplay; an orientation context is pushed while X (the orientation
// modifier) is held, remapping the wheel to ghost rotation; a dev-features
// context while Right Alt is held, remapping the features' mnemonic letters
// to toggling them (input/debug-keys: keys are physical, so AltGr layouts
// don't matter, and a letter it doesn't bind falls through); a dev-UI
// context is pushed while ImGui wants the mouse and/or keyboard and swallows
// that device's presses. A press is matched against the topmost context
// that binds it. Releases always pass through
// (so nothing stays stuck "held"), but fire nothing.
//
// Edge intentions (use, select, scroll, bare, swap, pick, toggle) fire on
// press; continuous intentions (move, ascend, descend, fast, use-held) are
// sampled from what is held each frame. All bindings are in ONE table,
// bindings.cpp. Window management (Esc release/quit, the swallowed
// recapture click, mouse-look) stays outside this layer.

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "hands.h"

enum class IntentionKind : std::uint8_t {
    Move, Ascend, Descend, Fast, OrientModifier, DevModifier,  // continuous
    Use, SelectSlot, Scroll, Bare, SwapHotbars, PickBlock,
    ToggleScreen,     // a function key: arg = its number (F1 = 1); dev_views.h maps it
    CycleBufferView,  // F2: the buffer view; secondary = backward (Shift+F2)
    ToggleFeature,    // Right Alt + a mnemonic: arg = the Feature
    TogglePreview,    // Q (input/preview-mode)
    CycleMode,        // M: the held container's placement mode (for now)
    RotateGhost,      // orientation context: arg +1 = wheel up, −1 = wheel down; secondary = Shift (tip axis)
    JumpToAim,        // J: to the terrain under the crosshairs (SurveyorDraw::groundAlong), if any
    Teleport,         // ? (Shift + /): to a random (x, y) within ±Camera::kTeleportReach
    Land,             // =: set the camera down at Camera::kEyeHeight above the surface below it
    ToggleLamp,       // L: a light at the camera on or off, to see in caves
    Here,             // .: log the seed, the camera and its look, as a scenario's fields (to paste)
    PauseTerrain,     // P: the terrain's making paused or resumed (System's halt, v0.2.23 e)
    ToggleFullscreen, // F11: fullscreen on the primary monitor, or back to the window (v0.2.33)
};

struct Intention {
    IntentionKind kind;
    Hand hand = Hand::Right;  // physical hand (Use, SelectSlot, Scroll, Bare)
    int arg = 0;              // slot index / scroll ±1 / F-key number / Feature
    bool secondary = false;   // Use: secondary action; CycleBufferView: backward (Shift+F2)
};
std::string describe(const Intention& i);

enum class Device : std::uint8_t { Key, MouseButton, Wheel };

struct RawEvent {
    Device device;
    int code;     // GLFW key / mouse button; Wheel: +1 = wheel up, −1 = wheel down
    bool press;   // false = release (the wheel only presses)
    bool shift;   // Shift held at the time of the event
};

// One binding: (device, code, Shift requirement) → intention. Hands are
// written as main/off for hotbar bindings (resolved through handedness) and
// left/right for the mouse buttons.
enum class ShiftReq : std::uint8_t { Any, Without, With };
enum class HandRef : std::uint8_t { None, Left, Right, Main, Off };
enum class Context : std::uint8_t { Gameplay, Orientation, DevFeatures };
struct Binding {
    Device device;
    int code;
    ShiftReq shift;
    IntentionKind kind;
    HandRef hand = HandRef::None;
    int arg = 0;
    bool secondary = false;
    Context context = Context::Gameplay;
};
std::span<const Binding> bindings();  // bindings.cpp

struct InputContextState {
    bool devUiWantsMouse = false;
    bool devUiWantsKeyboard = false;
};

struct IntentionFrame {
    std::vector<Intention> fired;  // edge intentions, in event order
    double forward = 0.0, right = 0.0, up = 0.0;  // move/ascend/descend, each in [−1, 1]
    bool fast = false;
    bool orientHeld = false;                  // X held: the orientation context is on the stack
    bool devModifierHeld = false;             // Right Alt held: the dev-features context (and the legend)
    std::array<bool, kHandCount> useHeld{};  // primary use held, per physical hand
    std::vector<std::string> contexts;       // the context stack this frame, bottom → top
};

class IntentionLayer {
public:
    explicit IntentionLayer(Hand main = Hand::Right) : main_(main) {}

    void push(const RawEvent& e) { queue_.push_back(e); }
    // Drains the queued events through the context stack.
    IntentionFrame process(const InputContextState& ctx);

private:
    struct Held {
        Device device;
        int code;
        const Binding* binding;  // the binding matched at press time
    };
    Hand resolve(HandRef h) const;
    const Binding* match(const RawEvent& e, bool orientation, bool devFeatures) const;

    Hand main_;
    std::vector<RawEvent> queue_;
    std::vector<Held> held_;
};
