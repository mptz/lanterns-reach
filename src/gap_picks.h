#pragma once
// The gap picks (versions.md v0.2.13 step c): the screen in a fixed grid of
// kGapTilesX × kGapTilesY tiles (owner, 2026-12-04: a few more than the CPU
// walks; step d walks at most 16 a frame, rotating, so 48 are served every 3
// frames). Per tile and frame the lighting pass keeps one pick among its gap
// candidates, unmasked boundary faces (step d) and the 2D's pixels in a 3D
// tile (v0.2.16 b5: gap candidates, uncounted, as the gap the unmade 3D
// would leave where the 2D was hidden there) by atomic max over a key
// whose high bits are a per-pixel random number, so the pick is a uniform
// choice. shaders/lighting.frag mirrors this file.
//
// The per-frame buffer (std430): count, seed, tile width and height (pixels;
// 0: no picks), then pick[kGapTiles] (this frame's keys, 0: none) and
// shown[kGapTiles] (the latest readback's keys, which the gaps view paints
// yellow).
//
// A key, from bit 0: the pixel's index within its tile (x + y · width) XOR
// the frame's scramble, so ties among equal random bits fall anywhere in the
// tile (kIndexBits); the kind (0 a gap candidate, 1 a boundary face); a 1
// (so a key is never 0); the random bits.

#include <cstdint>

namespace gap {

inline constexpr std::uint32_t kGapTilesX = 8, kGapTilesY = 6, kGapTiles = kGapTilesX * kGapTilesY;
inline constexpr std::uint32_t kIndexBits = 18;  // a tile's pixels: 480 × 360 at 3840 × 2160 fits
inline constexpr std::uint32_t kIndexMask = (1u << kIndexBits) - 1u;
inline constexpr std::uint32_t kKindBit = 1u << kIndexBits, kValidBit = 1u << (kIndexBits + 1);
inline constexpr std::uint32_t kRandomShift = kIndexBits + 2;  // 12 random bits
inline constexpr std::uint32_t kHeaderWords = 4;
// A render item's signal flag (Renderer::setSignal): its pixels are pick
// sources, as gap candidates (the 2D drawn in a 3D tile, v0.2.16 b5).
inline constexpr std::uint8_t kSignalPickSource = 0x80;
inline constexpr std::uint64_t kBufferBytes = 4ull * (kHeaderWords + 2ull * kGapTiles);

struct Pick {
    std::uint32_t x = 0, y = 0;  // pixel
    bool face = false;           // a boundary face (step d), else a gap candidate
    constexpr bool operator==(const Pick&) const = default;
};

// The tile size for a screen (pixels a side, rounded up).
constexpr std::uint32_t tileWidth(std::uint32_t width) { return (width + kGapTilesX - 1) / kGapTilesX; }
constexpr std::uint32_t tileHeight(std::uint32_t height) { return (height + kGapTilesY - 1) / kGapTilesY; }
// A frame's scramble of the pixel index, from its seed.
constexpr std::uint32_t scramble(std::uint32_t seed) { return (seed * 2654435761u >> 7) & kIndexMask; }

constexpr std::uint32_t key(std::uint32_t localX, std::uint32_t localY, std::uint32_t tileW, bool face, std::uint32_t random,
                            std::uint32_t scrambleBits) {
    return (random << kRandomShift) | kValidBit | (face ? kKindBit : 0u) | (((localY * tileW + localX) ^ scrambleBits) & kIndexMask);
}

// The pick tile t's key names (a key of 0 names none).
constexpr Pick unpack(std::uint32_t key, std::uint32_t t, std::uint32_t tileW, std::uint32_t tileH, std::uint32_t scrambleBits) {
    const std::uint32_t local = (key ^ scrambleBits) & kIndexMask;
    return {(t % kGapTilesX) * tileW + local % tileW, (t / kGapTilesX) * tileH + local / tileW, (key & kKindBit) != 0};
}

}  // namespace gap
