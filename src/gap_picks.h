#pragma once
// The gap picks (versions.md v0.2.13 step c): the screen in tiles of
// kGapTile pixels; per tile and frame the lighting pass keeps one pick among
// its gap candidates (boundary faces join in step d) by atomic max over a
// key whose high bits are a per-pixel random number, so the pick is a
// uniform choice. shaders/lighting.frag mirrors this file.
//
// The per-frame buffer (std430): count, seed, tilesX, tilesY, then
// pick[kGapMaxTiles] (this frame's keys, 0: none) and shown[kGapMaxTiles]
// (the latest readback's keys, which the gaps view paints yellow).
//
// A key: bits 0–11 the pixel within its tile plus 1 (so a key is never 0),
// bit 12 the kind (0 a gap candidate, 1 a boundary face), bits 13–31 random.

#include <cstdint>

namespace gap {

inline constexpr std::uint32_t kGapTile = 40;          // pixels a side (32×18 tiles at 1280×720)
inline constexpr std::uint32_t kGapMaxTiles = 8192;    // 3840×2160 needs 5,184
inline constexpr std::uint32_t kHeaderWords = 4;
inline constexpr std::uint64_t kBufferBytes = 4ull * (kHeaderWords + 2ull * kGapMaxTiles);

struct Pick {
    std::uint32_t x = 0, y = 0;  // pixel
    bool face = false;           // a boundary face (step d), else a gap candidate
    constexpr bool operator==(const Pick&) const = default;
};

constexpr std::uint32_t key(std::uint32_t localX, std::uint32_t localY, bool face, std::uint32_t random) {
    return (random << 13) | (face ? 1u << 12 : 0u) | (localY * kGapTile + localX + 1u);
}

// The pick a tile's key names (a key of 0 names none).
constexpr Pick unpack(std::uint32_t key, std::uint32_t tileX, std::uint32_t tileY) {
    const std::uint32_t local = (key & 0xFFFu) - 1u;
    return {tileX * kGapTile + local % kGapTile, tileY * kGapTile + local / kGapTile, ((key >> 12) & 1u) != 0};
}

constexpr std::uint32_t tilesFor(std::uint32_t pixels) { return (pixels + kGapTile - 1) / kGapTile; }

}  // namespace gap
