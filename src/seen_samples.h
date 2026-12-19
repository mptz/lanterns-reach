#pragma once
// The seen samples' layout and keys (versions.md v0.2.13 steps c, d: the gap
// picks, removed in octree step 6e; attic/octree-overhaul-history.md, plan steps 2
// and 4): the screen in a fixed grid of kSeenTilesX × kSeenTilesY tiles (the
// grid the picks used). shaders/lighting.frag mirrors this file.
//
// The per-frame buffer (std430): the frame's seed, the tile width and height
// (pixels; 0: no samples) and a spare word, then the seen samples' keys, then
// their pixels for the seen-samples view (the dots).
//
// Seen samples (owner, 2026-12-12: a trickle): per tile and frame
// kSamplesPerTile 64-bit keys, the largest a pixel offers winning. Each drawn
// pixel is in exactly one class (octree step 6e) and offers its key to that
// class's slot. Slot 0 is the probes': only pixels of a probe's material
// (BlockDef: "probe") are eligible, so a tile with a probe in view always
// yields one, and a lone sliver is found at once. Slot 1 is the 2D standing as
// a probe for the missing 3D: pixels of an item the CPU flagged (a column node
// of the quadtree's finest size, in the 3D's reach; GB3's bit 15), which are
// visible only where the 3D drew nothing. Slot 2 is every other drawn pixel, so
// an item's chance is its share of the tile's other pixels. A key, from
// bit 0: the item id + 1 the pixel shows (GB3's high bits; 16 bits), the
// pixel's index in its tile XOR the frame's scramble (kIndexBits), the pixel's
// view distance (kSampleDepthBits, from bit 34: log2 from kSampleDepthLog2Lo
// to Hi; octree step 6a: each sample a point, so the CPU's requests need no
// more from the GPU), then random bits (16 a sample from bit 48, both from one
// hash: the owner's 30 can flex), on top, so they alone choose the winner. The
// lighting pass reads the stored key first and does the atomic only if its own
// is larger. 0: none.
//
// The dots (the seen-samples view, Right Alt+S): the latest readback's samples at their
// pixels, (x + 1) | y << 16, 0 none, by slot, written by the CPU; slot 0
// yellow, slot 1 green, slot 2 cyan.

#include <cmath>
#include <cstdint>

namespace seen {

inline constexpr std::uint32_t kSeenTilesX = 8, kSeenTilesY = 6, kSeenTiles = kSeenTilesX * kSeenTilesY;
inline constexpr std::uint32_t kIndexBits = 18;  // a tile's pixels: 480 × 360 at 3840 × 2160 fits
inline constexpr std::uint32_t kIndexMask = (1u << kIndexBits) - 1u;
inline constexpr std::uint32_t kHeaderWords = 4;  // seed, tile width, tile height, a spare (the 64-bit keys follow, 8-aligned)
inline constexpr std::uint32_t kSamplesPerTile = 3;  // slot 0 the probes', 1 the 2D standing as a probe, 2 every other drawn pixel
inline constexpr std::uint32_t kSampleDepthShift = 34, kSampleDepthBits = 14, kSampleRandomShift = 48;
inline constexpr std::uint32_t kSampleDepthMax = (1u << kSampleDepthBits) - 1u;
// The encoded distance's range (units, log2): the near plane (Camera::kNear,
// 0.05) to beyond the view radius (2¹⁷); steps of about 0.1% of it.
inline constexpr double kSampleDepthLog2Lo = -5.0, kSampleDepthLog2Hi = 18.0;
inline constexpr double kSampleNear = 0.05;  // Camera::kNear (depth = near / view z)
inline constexpr std::uint32_t kSamples = kSeenTiles * kSamplesPerTile;
inline constexpr std::uint64_t kSampleOffset = 4ull * kHeaderWords;  // bytes: the keys, 8-aligned
static_assert(kSampleOffset % 8 == 0, "the seen samples' 64-bit keys must be 8-aligned (std430)");
// The latest samples' pixels (the seen-samples view's dots, octree step 6e): per tile
// kDotsPerTile of them, by slot, (x + 1) | y << 16, 0 none, written by the
// CPU; slot 0 yellow, slot 1 green, slot 2 cyan. Its own constant: the dots
// are one a slot, and a slot past kDotsPerTile is not shown.
inline constexpr std::uint32_t kDotsPerTile = 3;
inline constexpr std::uint32_t kDots = kSeenTiles * kDotsPerTile;
inline constexpr std::uint64_t kShownSampleOffset = kSampleOffset + 8ull * kSamples;
inline constexpr std::uint64_t kBufferBytes = kShownSampleOffset + 4ull * kDots;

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
    return {(t % kSeenTilesX) * tileW + local % tileW, (t / kSeenTilesX) * tileH + local / tileW, static_cast<std::uint32_t>(key & 0xFFFFu),
            sampleDistance(depth)};
}

// The tile size for a screen (pixels a side, rounded up).
constexpr std::uint32_t tileWidth(std::uint32_t width) { return (width + kSeenTilesX - 1) / kSeenTilesX; }
constexpr std::uint32_t tileHeight(std::uint32_t height) { return (height + kSeenTilesY - 1) / kSeenTilesY; }
// A frame's scramble of the pixel index, from its seed.
constexpr std::uint32_t scramble(std::uint32_t seed) { return (seed * 2654435761u >> 7) & kIndexMask; }

}  // namespace seen
