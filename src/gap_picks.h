#pragma once
// The gap picks (versions.md v0.2.13 step c): the screen in a fixed grid of
// kGapTilesX × kGapTilesY tiles (owner, 2026-12-04: a few more than the CPU
// walks; step d walks at most 16 a frame, rotating, so 48 are served every 3
// frames). Per tile and frame the lighting pass keeps one pick among its gap
// candidates by atomic max over a key whose high bits are a per-pixel random
// number, so the pick is a uniform choice. (Octree step 6d: the boundary
// faces' picks, step d's, are gone; the visibility mechanism is to be the
// probes, `proposals/terrain-signals.md`.) shaders/lighting.frag mirrors
// this file.
//
// The per-frame buffer (std430): count, seed, tile width and height (pixels;
// 0: no picks), then pick[kGapTiles] (this frame's keys, 0: none) and
// shown[kGapTiles] (the latest readback's keys, which the gaps view paints
// yellow), then the seen samples, then their pixels for the same view.
//
// Seen samples (proposals/octree-overhaul.md, plan steps 2 and 4; owner,
// 2026-12-12: a trickle, like the picks): per tile and frame
// kSamplesPerTile 64-bit keys, the largest a pixel offers winning, as the
// picks are chosen among their candidates. Slot 0 is the probes' (octree step
// 6e): only pixels of a probe's material (BlockDef: "probe") are eligible, so
// a tile with a probe in view always yields one, and a lone sliver is found at
// once. Slot 1 is every other drawn pixel, so a tile with anything drawn
// always yields one and an item's chance is its share of the tile's drawn,
// non-probe pixels. No pixel is offered to both. A key, from bit 0: the item id + 1 the pixel shows
// (GB3's high bits; 16 bits), the pixel's index in its tile XOR the frame's
// scramble (kIndexBits), the pixel's view distance (kSampleDepthBits, from
// bit 34: log2 from kSampleDepthLog2Lo to Hi; octree step 6a: each sample
// a point, so the CPU's requests need no more from the GPU), then random
// bits (16 a sample from bit 48, both from one hash: the owner's 30 can
// flex), on top, so they alone choose the winner. The lighting pass reads
// the stored key first and does the atomic only if its own is larger. 0:
// none.
//
// A key, from bit 0: the pixel's index within its tile (x + y · width) XOR
// the frame's scramble, so ties among equal random bits fall anywhere in the
// tile (kIndexBits); a 1 (so a key is never 0); the random bits.

#include <cmath>
#include <cstdint>

namespace gap {

inline constexpr std::uint32_t kGapTilesX = 8, kGapTilesY = 6, kGapTiles = kGapTilesX * kGapTilesY;
inline constexpr std::uint32_t kIndexBits = 18;  // a tile's pixels: 480 × 360 at 3840 × 2160 fits
inline constexpr std::uint32_t kIndexMask = (1u << kIndexBits) - 1u;
inline constexpr std::uint32_t kValidBit = 1u << kIndexBits;
inline constexpr std::uint32_t kRandomShift = kIndexBits + 1;  // 13 random bits
inline constexpr std::uint32_t kHeaderWords = 4;
inline constexpr std::uint32_t kSamplesPerTile = 2;
inline constexpr std::uint32_t kSampleDepthShift = 34, kSampleDepthBits = 14, kSampleRandomShift = 48;
inline constexpr std::uint32_t kSampleDepthMax = (1u << kSampleDepthBits) - 1u;
// The encoded distance's range (units, log2): the near plane (Camera::kNear,
// 0.05) to beyond the view radius (2¹⁷); steps of about 0.1% of it.
inline constexpr double kSampleDepthLog2Lo = -5.0, kSampleDepthLog2Hi = 18.0;
inline constexpr double kSampleNear = 0.05;  // Camera::kNear (depth = near / view z)
inline constexpr std::uint32_t kSamples = kGapTiles * kSamplesPerTile;
inline constexpr std::uint64_t kSampleOffset = 4ull * (kHeaderWords + 2ull * kGapTiles);  // bytes: the keys, 8-aligned
static_assert(kSampleOffset % 8 == 0, "the seen samples' 64-bit keys must be 8-aligned (std430)");
// The latest samples' pixels (the gaps view's dots, octree step 6e): per tile
// kSamplesPerTile of them, by slot, (x + 1) | y << 16, 0 none, written by the
// CPU like shown[]; slot 0 yellow, slot 1 cyan.
inline constexpr std::uint64_t kShownSampleOffset = kSampleOffset + 8ull * kSamples;
inline constexpr std::uint64_t kBufferBytes = kShownSampleOffset + 4ull * kSamples;

// A seen sample, as read back.
struct Sample {
    std::uint32_t x = 0, y = 0;  // pixel
    std::uint32_t item = 0;      // the item id + 1 drawn there
    double distance = 0.0;       // its view distance (view z, units; 0: none, as made-up samples in tests)
};

// An encoded view distance's value.
inline double sampleDistance(std::uint32_t code) {
    return std::exp2(kSampleDepthLog2Lo + (kSampleDepthLog2Hi - kSampleDepthLog2Lo) * static_cast<double>(code) / kSampleDepthMax);
}

// The sample a key names in tile t (a key of 0 names none).
inline Sample unpackSample(std::uint64_t key, std::uint32_t t, std::uint32_t tileW, std::uint32_t tileH, std::uint32_t scrambleBits) {
    const auto local = static_cast<std::uint32_t>((key >> 16) ^ scrambleBits) & kIndexMask;
    const auto depth = static_cast<std::uint32_t>(key >> kSampleDepthShift) & kSampleDepthMax;
    return {(t % kGapTilesX) * tileW + local % tileW, (t / kGapTilesX) * tileH + local / tileW, static_cast<std::uint32_t>(key & 0xFFFFu),
            sampleDistance(depth)};
}

struct Pick {
    std::uint32_t x = 0, y = 0;  // pixel
    constexpr bool operator==(const Pick&) const = default;
};

// The tile size for a screen (pixels a side, rounded up).
constexpr std::uint32_t tileWidth(std::uint32_t width) { return (width + kGapTilesX - 1) / kGapTilesX; }
constexpr std::uint32_t tileHeight(std::uint32_t height) { return (height + kGapTilesY - 1) / kGapTilesY; }
// A frame's scramble of the pixel index, from its seed.
constexpr std::uint32_t scramble(std::uint32_t seed) { return (seed * 2654435761u >> 7) & kIndexMask; }

constexpr std::uint32_t key(std::uint32_t localX, std::uint32_t localY, std::uint32_t tileW, std::uint32_t random,
                            std::uint32_t scrambleBits) {
    return (random << kRandomShift) | kValidBit | (((localY * tileW + localX) ^ scrambleBits) & kIndexMask);
}

// The pick tile t's key names (a key of 0 names none).
constexpr Pick unpack(std::uint32_t key, std::uint32_t t, std::uint32_t tileW, std::uint32_t tileH, std::uint32_t scrambleBits) {
    const std::uint32_t local = (key ^ scrambleBits) & kIndexMask;
    return {(t % kGapTilesX) * tileW + local % tileW, (t / kGapTilesX) * tileH + local / tileW};
}

}  // namespace gap
