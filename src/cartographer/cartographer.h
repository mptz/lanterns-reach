#pragma once
// The Cartographer's API (worldgen/cartographer; versions.md v0.2.11): a
// stateless, player-independent generation service, conceptually a pure
// function of seed keys and the generator specification. This library,
// beacon_cartographer, may include only an allowed set of headers
// (tools/check_includes.py, a CTest test): it can't see the world, the
// Surveyor, chunks or the state table (invariant/cartographer/never-reads-world).
//
// Step a built the boundary (the request types, their validation, the entry
// guard, the request metrics); step b the keys (seed_keys.h). What a request
// returns (composed fields, bounds, heights, Bricks) arrives in steps d and e.

#include <variant>
#include <vector>

#include "cartographer/request.h"
#include "cartographer/seed_keys.h"

namespace cartographer {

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

    // The result, or the declared keys not yet given. Fatal outside an
    // EntryScope (the entry guard) and on an invalid request.
    std::variant<Result, NeedsKeys> generate(const Request& request) const;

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
