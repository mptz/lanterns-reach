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
// spacing is its size / 64. A root's 2D grid has a spacing of 1,024 (128²
// over a root).
inline constexpr int kGridSamples = 64;
inline constexpr int kGridLog2 = 6;
inline constexpr std::int64_t kRoot2DSpacing = 1024;

// What a request produces: the node itself, or its children, made together
// from one grid at their spacing (world/octave-pyramid: refinement makes a
// node's children at once): a column's four columns, a cube's eight cubes.
// Columns and cubes are separate trees (owner, 2026-12-04: two trees); a
// column never becomes cubes.
enum class Produce : std::uint8_t { Node, Children };

struct Request {
    Dimension dimension = Dimension::Terra;
    NodeBox box;
    Produce produce = Produce::Node;
    // Children: which of outputBoxes to make, bit k for box k
    // (0: all). Only those are composed (the grids cover just their
    // region) and returned, in outputBoxes' order (owner, 2026-12-03: make
    // only what the Surveyor's plan needs).
    std::uint32_t childMask = 0;
    // Bricks for cube nodes above chunk size too (coarse Bricks, for their
    // meshes later); without it only chunks get one.
    bool coarseBricks = false;
    constexpr bool operator==(const Request&) const = default;
};

// Null if the request is valid, else why not.
const char* invalidRequest(const Request& r);
// The boxes a valid request produces, in order (x fastest, then y, then z).
std::vector<NodeBox> outputBoxes(const Request& r);
// The boxes a request makes: outputBoxes, less those childMask leaves out.
std::vector<NodeBox> madeBoxes(const Request& r);

}  // namespace cartographer
