#pragma once
// The gap picks (versions.md v0.2.13 step c): the screen in a fixed grid of
// kGapTilesX × kGapTilesY tiles (owner, 2026-12-04: a few more than the CPU
// walks; step d walks at most 16 a frame, rotating, so 48 are served every 3
// frames). Per tile and frame the lighting pass keeps one pick among its gap
// candidates and unmasked boundary faces (step d) by atomic max over a key
// whose high bits are a per-pixel random number, so the pick is a uniform
// choice. shaders/lighting.frag mirrors this file.
//
// The per-frame buffer (std430): count, seed, tile width and height (pixels;
// 0: no picks), then pick[kGapTiles] (this frame's keys, 0: none) and
// shown[kGapTiles] (the latest readback's keys, which the gaps view paints
// yellow), then the seen samples.
//
// Seen samples (proposals/octree-overhaul.md, plan step 2; owner,
// 2026-12-12: a trickle, like the picks): per tile and frame
// kSamplesPerTile pixels, chosen by the CPU at random within the tile's
// part of the screen when it resets the buffer; only that pixel writes, so
// no atomics and no hashing per pixel. Each sample is kSampleWords words:
// its pixel ((x + 1) | y << 16, the CPU's; 0: none), the item id + 1 it
// shows (GB3's high bits; 0: nothing drawn), and its depth's bits
// (reverse-Z; the CPU's kUnwritten until the pixel writes).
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
inline constexpr std::uint32_t kSamplesPerTile = 2;
inline constexpr std::uint32_t kSamples = kGapTiles * kSamplesPerTile;
inline constexpr std::uint32_t kSampleWords = 3;
inline constexpr std::uint32_t kUnwritten = 0xFFFFFFFFu;  // a depth no pixel wrote (a NaN's bits)
inline constexpr std::uint64_t kBufferBytes = 4ull * (kHeaderWords + 2ull * kGapTiles + std::uint64_t{kSampleWords} * kSamples);

// A seen sample, as read back.
struct Sample {
    std::uint32_t x = 0, y = 0;  // pixel
    std::uint32_t item = 0;      // the item id + 1 drawn there (0: nothing)
    float depth = 0.0f;          // reverse-Z (0: nothing drawn)
};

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
