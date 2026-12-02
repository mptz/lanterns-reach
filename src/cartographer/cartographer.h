#pragma once
// The Cartographer's API (worldgen/cartographer; versions.md v0.2.11): a
// stateless, player-independent generation service, conceptually a pure
// function of seed keys and the generator specification. This library,
// beacon_cartographer, may include only an allowed set of headers
// (tools/check_includes.py, a CTest test): it can't see the world, the
// Surveyor, chunks or the state table (invariant/cartographer/never-reads-world).
//
// Step a builds the boundary: the request types, their validation, the entry
// guard and the request metrics. What a request returns (composed fields,
// bounds, heights, Bricks) arrives in steps d and e.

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

// An owned, move-only result (invariant/cartographer/transfers-ownership).
struct Result {
    Request request;
    Result() = default;
    explicit Result(const Request& r) : request(r) {}
    Result(Result&&) = default;
    Result& operator=(Result&&) = default;
    Result(const Result&) = delete;
    Result& operator=(const Result&) = delete;
};

class Cartographer {
public:
    explicit Cartographer(Dimension dimension = Dimension::Terra);

    // Fatal outside an EntryScope (the entry guard) and on an invalid request.
    Result generate(const Request& request) const;

private:
    Dimension dimension_;
};

// The entry guard (invariant/cartographer/worker-turns-only), single-threaded
// (versions.md, Stand-ins in v0.2): until the Dispenser (v0.2.23), the caller
// opens this scope around its calls (tests, the dump tool, from v0.2.12 the
// planner's inline executor) in place of the Dispenser's worker marker. It
// also attaches the thread to the telemetry registry, so requests can record.
class EntryScope {
public:
    EntryScope();
    ~EntryScope();
    EntryScope(const EntryScope&) = delete;
    EntryScope& operator=(const EntryScope&) = delete;
};
bool inEntryScope();

}  // namespace cartographer
