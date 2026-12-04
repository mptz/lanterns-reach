#pragma once
// A Cartographer request (worldgen/cartographer; versions.md v0.2.11): which
// dimension, and which terrain node's box. Its own header so the key module
// (seed_keys.h) and the API (cartographer.h) can both use it.

#include <cstdint>
#include <vector>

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

// Grids (world/octave-pyramid). Below the roots every node's grid has N = 64
// samples per axis over its box (plus the far edge and the apron), so the
// spacing is its size / 64. The roots' grids are each field's own: the 2D
// fields at a spacing of 1,024 (128² over a root), the regional 3D field at
// 4,096, over z within ±2¹⁶ (Stand-ins in v0.2: Terra's 3D extent).
inline constexpr int kGridSamples = 64;
inline constexpr int kGridLog2 = 6;
inline constexpr std::int64_t kRoot2DSpacing = 1024;
inline constexpr std::int64_t kRootRegionalSpacing = 4096;
inline constexpr std::int64_t kRegionalHalfHeight = std::int64_t{1} << 16;
// 3D density noise composes from the cube ceiling down: column nodes above
// it hold no 3D data, so a cube node's 3D chain starts at the 2¹³ cube
// containing it (versions.md v0.2.11 step d).
inline constexpr int k3DChainTopLog2 = kCubeCeilingLog2;

// What a request produces: the node itself; its children, made together
// from one grid at their spacing (world/octave-pyramid: refinement makes a
// node's children at once): a column's four columns, a cube's eight cubes;
// or a column node's conversion to 3D: cube nodes of its own size over a z
// range the caller gives (where its relief passes; the rest are certainly
// solid or air), so any column node, at any size, can become 3D by itself
// (owner, 2026-11-29). The z range is in childZMin/childZMax, with childKind
// Cube; a column never splits into cubes.
enum class Produce : std::uint8_t { Node, Children, Convert };

struct Request {
    Dimension dimension = Dimension::Terra;
    NodeBox box;
    Produce produce = Produce::Node;
    NodeKind childKind = NodeKind::Column;          // Children: the children's kind
    std::int64_t childZMin = 0, childZMax = 0;      // a column's cube children: z range, aligned to their size
    // Children and Convert: which of outputBoxes to make, bit k for box k
    // (0: all). Only those are composed (the grids cover just their
    // region) and returned, in outputBoxes' order (owner, 2026-12-03: make
    // only what the Surveyor's plan needs).
    std::uint32_t childMask = 0;
    // Bricks for cube nodes above chunk size too (coarse Bricks, for their
    // meshes later); without it only chunks get one.
    bool coarseBricks = false;
    constexpr bool operator==(const Request&) const = default;
};

// The tallest stack of cube children one request may make (placeholder; it
// bounds a request's memory).
inline constexpr std::int64_t kMaxChildStack = 16;

// Null if the request is valid, else why not.
const char* invalidRequest(const Request& r);
// The boxes a valid request produces, in order (x fastest, then y, then z).
std::vector<NodeBox> outputBoxes(const Request& r);
// The boxes a request makes: outputBoxes, less those childMask leaves out.
std::vector<NodeBox> madeBoxes(const Request& r);

}  // namespace cartographer
