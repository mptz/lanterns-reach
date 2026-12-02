// worldgen_translation.h.

#include "worldgen_translation.h"

#include <algorithm>
#include <string>

#include "fatal.h"

using cartographer::WorldgenMaterial;

WorldgenTranslation::WorldgenTranslation(const cartographer::WorldgenPalette& palette, StateTable& states) {
    states_.assign(1, kAirState);  // material 0 is air
    for (const cartographer::WorldgenPaletteEntry& e : palette.entries) {
        FATAL_UNLESS(e.material != cartographer::kWorldgenAir, "a worldgen palette names air");
        const std::optional<StateId> s = states.parse(e.block);
        if (!s) fatal((std::string("a worldgen palette's block is not a known state: ") + e.block).c_str());
        FATAL_UNLESS(*s != kAirState, "a worldgen palette maps a material to air");
        if (states_.size() <= e.material.value) states_.resize(e.material.value + 1u, StateTable::kNoState);
        FATAL_UNLESS(states_[e.material.value] == StateTable::kNoState, "a worldgen palette names a material twice");
        FATAL_UNLESS(std::find(states_.begin(), states_.end(), *s) == states_.end(),
                     "a worldgen palette maps two materials to one state");
        states_[e.material.value] = *s;
    }
}

StateId WorldgenTranslation::state(WorldgenMaterial m) const {
    FATAL_UNLESS(m.value < states_.size() && states_[m.value] != StateTable::kNoState,
                 "a worldgen material the palette doesn't name");
    return states_[m.value];
}

std::unique_ptr<Brick<StateId>> WorldgenTranslation::translate(std::unique_ptr<Brick<WorldgenMaterial>> brick) const {
    FATAL_UNLESS(brick != nullptr, "translating no Brick");
    return mapBrickEntries<StateId>(std::move(brick), [this](const WorldgenMaterial& m) { return state(m); });
}
