#pragma once
// A Cartographer request (worldgen/cartographer; versions.md v0.2.11): which
// dimension, and which terrain node's box. Its own header so the key module
// (seed_keys.h) and the API (cartographer.h) can both use it.

#include <cstdint>

#include "coords.h"

namespace cartographer {

enum class Dimension : std::uint8_t { Terra };

// Terra's tree constants, hard-coded until another dimension needs otherwise
// (world/surveyor, owner 2026-11-29).
inline constexpr int kChunkLog2 = 6;          // full-detail leaves: 64 units, a chunk
inline constexpr int kRootLog2 = 17;          // roots: 2¹⁷ units, the view radius
inline constexpr int kCubeCeilingLog2 = 13;   // no cube node above 2¹³ units

// A column node covers its footprint at every height (2D data, four
// children); a cube node is a cube (3D data, eight children), down to
// chunk-sized leaves (world/surveyor).
enum class NodeKind : std::uint8_t { Column, Cube };
const char* kindName(NodeKind k);

// A terrain node's box: world-aligned, an edge of 2^log2Size units, its
// minimum corner a multiple of the edge. A column node's z is unused and is 0.
struct NodeBox {
    NodeKind kind = NodeKind::Column;
    CellPos min;
    int log2Size = kRootLog2;
    constexpr bool operator==(const NodeBox&) const = default;
};

// The tree level: 0 at a root, one more per halving.
constexpr int level(const NodeBox& b) { return kRootLog2 - b.log2Size; }
// Null if the box is valid for Terra, else why not.
const char* invalidBox(const NodeBox& b);

struct Request {
    Dimension dimension = Dimension::Terra;
    NodeBox box;
    constexpr bool operator==(const Request&) const = default;
};

}  // namespace cartographer
