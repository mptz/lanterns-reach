#pragma once
// Worldgen materials and worldgen palettes (worldgen/cartographer, owner
// 2026-11-29; versions.md v0.2.11 step a). The Cartographer's Bricks hold a
// generator's own small, stable set of worldgen materials, never the World's
// interned state ids, so the Cartographer never sees the state table. Each
// generator's worldgen palette maps its materials to block definitions; a
// translation step outside the Cartographer (worldgen_translation.h, in
// beacon_core) turns a Brick's entries into state ids before it enters a
// chunk.

#include <compare>
#include <cstdint>
#include <span>

namespace cartographer {

// One of a generator's materials. 0 is always air.
struct WorldgenMaterial {
    std::uint16_t value = 0;
    constexpr auto operator<=>(const WorldgenMaterial&) const = default;
};
inline constexpr WorldgenMaterial kWorldgenAir{0};

// Brick's reverse lookup and the Cartographer's digest (brick.h) key entries
// by this, found by argument-dependent lookup.
constexpr std::uint64_t lookupKey(const WorldgenMaterial& m) { return m.value; }

// A material's block: `block` is the canonical state text the state table
// parses (world/block-states: a definition's ULID, then any property values),
// so a palette names blocks by identity, never by an in-process id. Air
// (material 0) has no entry: it is always the World's air.
struct WorldgenPaletteEntry {
    WorldgenMaterial material;
    const char* name;   // for logs and the dump tool ("grass", "water")
    const char* block;  // canonical state text, e.g. "01M8F3N34NT0J4AT96PQW8A0GH"
};

// A generator's worldgen palette: every non-air material it emits, once each.
struct WorldgenPalette {
    std::span<const WorldgenPaletteEntry> entries;
};

}  // namespace cartographer
