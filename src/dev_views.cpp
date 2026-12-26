#include "dev_views.h"

namespace {

constexpr ScreenInfo kScreens[kScreenCount] = {
    {"stats", "Stats (F1)", 1, "the stats dashboard: every registered metric, in tabs per subsystem"},
    {"tuning", "Tuning (F3)", 3, "tuning panels: lighting, translucency"},
    {"inspector", "Inspector (F4)", 4, "what is under the crosshair: cell, block, state, face, chunk"},
    {"launcher", "Launcher (F5)", 5, "every screen and feature, with its key; binds the favourites F6-F10"},
};

constexpr FeatureInfo kFeatures[kFeatureCount] = {
    {"wireframe", "wireframe", 'W', true, "quad and triangle outlines"},
    {"orientation", "orientation axes", 'O', true, "the targeted block's local axes and its orientation"},
    {"lightGizmos", "light gizmos", 'L', true, "each point light's position and radius"},
    {"heatmap", "light-count heatmap", 'H', true, "a tint by how many lights reach each pixel"},
    {"targeting", "targeting", 'T', true, "the ray, the hit face and the regions the placement rule reads"},
    {"input", "input readout", 'I', false, "the mapping contexts and the intentions fired recently"},
    {"editSet", "edit set & tools", 'E', false, "the main hand's planned edits and the tools' settings"},
    {"bounds", "bounds", 'B', true, "each meshed chunk's box"},
    {"terrainNodes", "terrain nodes", 'N', true, "each drawn terrain node's boundary: a column node's square at its top, a cube node's box"},
    {"seenSamples", "seen samples", 'S', true, "the latest readback's samples as dots: the probes' (slot 0) yellow, the 2D standing as a probe's (slot 1) green, every other drawn pixel's (slot 2) cyan"},
    // Each tree alone (v0.2.16; owner, 2026-12-09: replacing v0.2.15's "no
    // far 2D" and "no 2D", whose near/far distinction is gone).
    {"no2D", "no 2D", '2', true, "the 2D isn't drawn"},
    {"no3D", "no 3D", '3', true, "the 3D isn't drawn"},
};

constexpr const char* kStatsTabs[] = {"frame", "render", "meshes & pool", "world", "terrain", "goals", "input"};
constexpr const char* kTuningTabs[] = {"lighting", "haze", "translucency", "terrain"};

}  // namespace

std::span<const char* const> tabsOf(Screen s) {
    switch (s) {
        case Screen::Stats: return kStatsTabs;
        case Screen::Tuning: return kTuningTabs;
        default: return {};
    }
}

std::optional<std::size_t> tabNamed(Screen s, std::string_view name) {
    const std::span<const char* const> tabs = tabsOf(s);
    for (std::size_t i = 0; i < tabs.size(); ++i)
        if (name == tabs[i]) return i;
    return std::nullopt;
}

const ScreenInfo& info(Screen s) { return kScreens[static_cast<std::size_t>(s)]; }
const FeatureInfo& info(Feature f) { return kFeatures[static_cast<std::size_t>(f)]; }

std::optional<Screen> screenNamed(std::string_view name) {
    for (std::size_t i = 0; i < kScreenCount; ++i)
        if (name == kScreens[i].name) return static_cast<Screen>(i);
    return std::nullopt;
}

std::optional<Feature> featureNamed(std::string_view name) {
    for (std::size_t i = 0; i < kFeatureCount; ++i)
        if (name == kFeatures[i].name) return static_cast<Feature>(i);
    return std::nullopt;
}

std::optional<Screen> screenOnKey(int fkey) {
    for (std::size_t i = 0; i < kScreenCount; ++i)
        if (kScreens[i].fkey == fkey) return static_cast<Screen>(i);
    return std::nullopt;
}

bool DevViews::pressFunctionKey(int fkey) {
    std::optional<Screen> s = screenOnKey(fkey);
    if (!s && fkey >= kFirstFavouriteKey && fkey < kFirstFavouriteKey + kFavouriteCount)
        s = favourites[static_cast<std::size_t>(fkey - kFirstFavouriteKey)];
    if (!s) return false;
    toggle(*s);
    return true;
}
