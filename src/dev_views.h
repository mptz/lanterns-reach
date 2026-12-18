#pragma once
// The developer views in two tiers (input/debug-keys; versions.md v0.2.7
// step d): SCREENS on the function keys (dashboards and panels) and
// FEATURES toggled by Right Alt + a mnemonic letter (world overlays and
// single readouts). This is the one table of both: their names (scenarios'
// `view.screens` and `view.features`), keys, and which features draw in the
// world rather than as text. CPU only; the app draws them (dev_overlays.h).

#include <array>
#include <bitset>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

enum class Screen : std::uint8_t { Stats, Tuning, Inspector, Launcher };
inline constexpr std::size_t kScreenCount = 4;

enum class Feature : std::uint8_t {
    Wireframe, Orientation, LightGizmos, Heatmap, Targeting, Input, EditSet, Bounds, TerrainNodes, SeenSamples, No2D, No3D
};
inline constexpr std::size_t kFeatureCount = 12;

struct ScreenInfo {
    const char* name;   // the scenario's name for it
    const char* title;  // its window's title
    int fkey;           // F1..F10
    const char* about;
};

struct FeatureInfo {
    const char* name;
    const char* title;
    char mnemonic;      // with Right Alt; the physical key of this letter on a US layout
    bool worldSpace;    // drawn in the world (captures may show it), not as a text panel
    const char* about;
};

const ScreenInfo& info(Screen s);
const FeatureInfo& info(Feature f);
std::optional<Screen> screenNamed(std::string_view name);
std::optional<Feature> featureNamed(std::string_view name);
// The screen on a fixed function key (F1, F3, F4, F5); F2 is the buffer
// view's cycle, F6–F10 are favourites.
std::optional<Screen> screenOnKey(int fkey);
// Each screen's tabs, in order: the names the screen draws them by and a
// scenario's `view.tabs` selects (owner, 2026-12-11). Empty: none.
std::span<const char* const> tabsOf(Screen s);
std::optional<std::size_t> tabNamed(Screen s, std::string_view name);
inline constexpr int kFirstFavouriteKey = 6, kFavouriteCount = 5;  // F6..F10

struct DevViews {
    std::bitset<kScreenCount> screens;
    std::bitset<kFeatureCount> features;
    std::array<std::optional<Screen>, kFavouriteCount> favourites{};  // F6..F10; none bound by default

    bool shown(Screen s) const { return screens.test(static_cast<std::size_t>(s)); }
    bool on(Feature f) const { return features.test(static_cast<std::size_t>(f)); }
    void toggle(Screen s) { screens.flip(static_cast<std::size_t>(s)); }
    void toggle(Feature f) { features.flip(static_cast<std::size_t>(f)); }
    // A function key's press: its fixed screen or its favourite; false if
    // the key has neither (an unbound favourite).
    bool pressFunctionKey(int fkey);

    // What the app drew, over the run (acceptance 8: every screen and
    // feature opens by name, seen through the UI's state, not pixels).
    std::bitset<kScreenCount> drawnScreens;
    std::bitset<kFeatureCount> drawnFeatures;
    void drawn(Screen s) { drawnScreens.set(static_cast<std::size_t>(s)); }
    void drawn(Feature f) { drawnFeatures.set(static_cast<std::size_t>(f)); }

    // A tab to select per screen (a scenario's `view.tabs`), held until the
    // screen has drawn it, and whether it has.
    std::array<std::optional<std::size_t>, kScreenCount> pendingTab{};
    std::array<bool, kScreenCount> tabDrawn{};
};
