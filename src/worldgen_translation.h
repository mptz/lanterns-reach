#pragma once
// The translation from a generator's worldgen materials to the World's
// interned block states (worldgen/cartographer, owner 2026-11-29; versions.md
// v0.2.11 step a). Outside the Cartographer, which never sees the state
// table: built once per generator at startup from its worldgen palette, then
// applied to each Brick the Cartographer returns before it enters a chunk.
// A Brick's indices are kept and only its palette is rewritten.

#include <memory>
#include <vector>

#include "brick.h"
#include "cartographer/worldgen_material.h"
#include "state_table.h"

class WorldgenTranslation {
public:
    // Interns every entry's block. Fatal if a block's text isn't a known
    // definition's canonical state, if a material appears twice or is air,
    // or if two materials name the same state (a Brick's palette would then
    // hold one state twice).
    WorldgenTranslation(const cartographer::WorldgenPalette& palette, StateTable& states);

    // The state of a material (air for air). Fatal for a material the
    // palette doesn't name.
    StateId state(cartographer::WorldgenMaterial m) const;

    // The Brick with every entry translated, consuming it.
    std::unique_ptr<Brick<StateId>> translate(std::unique_ptr<Brick<cartographer::WorldgenMaterial>> brick) const;

private:
    std::vector<StateId> states_;  // by material value; kNoState where the palette names none
};
