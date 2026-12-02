#pragma once
// The Cartographer's API (worldgen/cartographer; versions.md v0.2.11): a
// stateless, player-independent generation service, conceptually a pure
// function of seed keys and the generator specification. This library,
// beacon_cartographer, may include only an allowed set of headers
// (tools/check_includes.py, a CTest test): it can't see the world, the
// Surveyor, chunks or the state table (invariant/cartographer/never-reads-world).
//
// Step a built the boundary (the request types, their validation, the entry
// guard, the request metrics); step b the keys (seed_keys.h); step d the
// composed fields (compose.h, grid.h). Bounds, heights and Bricks arrive in
// step e.
//
// A request names a node (or a node's children) and carries the root's
// resident data, the only ancestor data that exists between requests: below
// the roots nodes keep only metadata (world/surveyor), so every request
// composes its chain from the root down in one call, and regenerating a node
// and refining one are the same request.

#include <variant>
#include <vector>

#include "cartographer/grid.h"
#include "cartographer/request.h"
#include "cartographer/seed_keys.h"

namespace cartographer {

// An owned, move-only result (invariant/cartographer/transfers-ownership):
// the data of each box the request produces, in outputBoxes' order, const.
class Result {
public:
    Result() = default;
    Result(const Request& r, std::vector<NodeData> nodes) : request(r), nodes_(std::move(nodes)) {}
    Result(Result&&) = default;
    Result& operator=(Result&&) = default;
    Result(const Result&) = delete;
    Result& operator=(const Result&) = delete;

    Request request;
    const std::vector<NodeData>& nodes() const { return nodes_; }

private:
    std::vector<NodeData> nodes_;
};

// A missing key is a fact, not a wait: the request can't run until the
// World gives these keys (derived on the server, requested from it on a
// client), and is then reissued unchanged.
struct NeedsKeys {
    std::vector<KeyId> keys;
};

class Cartographer {
public:
    explicit Cartographer(Dimension dimension = Dimension::Terra);

    // The keys the World gives, kept until restart (`KeyCache`).
    void giveKey(const KeyId& id, const Key& key) { keys_.give(id, key); }
    const KeyCache& keys() const { return keys_; }

    // The result, or the declared keys not yet given. `root` is the data of
    // the root containing the request's box (its own Node request's result),
    // and none for a root's own Node request. Fatal outside an EntryScope
    // (the entry guard), on an invalid request, and on a missing or wrong
    // root.
    std::variant<Result, NeedsKeys> generate(const Request& request, const NodeData* root = nullptr) const;

private:
    Dimension dimension_;
    KeyCache keys_;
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
