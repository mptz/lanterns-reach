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
    {"gaps", "gap candidates", 'G', true, "in magenta, pixels where nothing was drawn and the view ray points below the horizon"},
    // v0.2.15 step b (owner, 2026-12-05): A/Bs of the far field's cost.
    {"noFar2D", "no far 2D", 'F', true, "the 2D isn't drawn beyond the 8-unit rung (2,048), where triangles are to go"},
    {"no2D", "no 2D", 'D', true, "the 2D isn't drawn at all"},
};

}  // namespace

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
