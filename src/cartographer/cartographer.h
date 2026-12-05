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

#include <array>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <variant>
#include <vector>

#include "cartographer/grid.h"
#include "cartographer/request.h"
#include "cartographer/seed_keys.h"
#include "cartographer/toy_noise.h"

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
    // The nodes, taken out (the result is left empty).
    std::vector<NodeData> release() && { return std::move(nodes_); }

private:
    std::vector<NodeData> nodes_;
};

// A missing key is a fact, not a wait: the request can't run until the
// World gives these keys (derived on the server, requested from it on a
// client), and is then reissued unchanged.
struct NeedsKeys {
    std::vector<KeyId> keys;
};

// A caller's cache for estimateSurface: each key region's prepared octaves
// (derived constants, not values: BLAKE3 over the key and the octave's
// rotations), kept across calls; cleared when it grows past kMaxEntries.
class ProbeCache {
public:
    static constexpr std::size_t kMaxEntries = 8192;

private:
    friend class Cartographer;
    struct Entry {
        std::uint32_t field, octave;
        KeyId region;
        bool operator==(const Entry&) const = default;
    };
    struct EntryHash {
        std::size_t operator()(const Entry& e) const { return KeyIdHash{}(e.region) * 31u + e.field * 131u + e.octave; }
    };
    std::unordered_map<Entry, ToyOctave, EntryHash> prepared_;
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
    // root. `self`, optionally, is the request's own node's data (a Children
    // request), from earlier in the same pass: its 2D grids are
    // reused instead of recomputing the chain from the root, with the same
    // values (sampled regeneration always recomputes from the root).
    // An estimate of `surface` at (x, y), for planning (versions.md v0.2.14
    // step a; owner, 2026-12-04): its 2D fields' octaves of wavelength at
    // least `minWavelength` summed at the point, not the pyramid's
    // interpolated values. Or the keys it needs. Inside the entry guard.
    // A probe isn't a request: it declares no key set, it asks the key cache
    // for each region it blends, and a missing one is returned as needed.
    std::variant<double, NeedsKeys> estimateSurface(double x, double y, double minWavelength, ProbeCache& cache) const;

    std::variant<Result, NeedsKeys> generate(const Request& request, const NodeData* root = nullptr,
                                             const NodeData* self = nullptr) const;

    // Sampled regeneration (worldgen/cartographer's checks; versions.md
    // v0.2.11 step f), single-threaded (Stand-ins in v0.2): every Nth
    // successful request (0: none) records a fingerprint of its result,
    // BLAKE3 over all it holds. Pending checks run in batches, in a shuffled
    // order: each request is regenerated from scratch, its root too, with a
    // cold key cache holding only the declared keys, given in reverse. A
    // mismatch is counted (worldgen.regeneration.mismatches) and logged, and
    // is fatal in debug builds. On by default in debug builds, off in release.
    void setRegenerationInterval(std::uint32_t every) { regenerateEvery_ = every; }
    std::uint32_t regenerationInterval() const { return regenerateEvery_; }
    // Runs the pending checks now (they also run when a batch fills);
    // returns how many ran.
    std::size_t checkPending() const;

    using Fingerprint = std::array<std::uint8_t, 32>;

private:
    friend struct CartographerTestAccess;
    struct Pending {
        Request request;
        Fingerprint fingerprint;
    };
    std::vector<NodeData> compose(const Request& request, const NodeData* root, const NodeData* self,
                                  const KeyView& keys) const;

    Dimension dimension_;
    KeyCache keys_;
    std::uint32_t regenerateEvery_;
    mutable std::mutex checkMutex_;
    mutable std::uint64_t requests_ = 0, checksRun_ = 0;
    mutable std::vector<Pending> pending_;
};

// Placeholders: checks run in batches of this many; debug builds check every
// this-many-th request.
inline constexpr std::size_t kRegenerationBatch = 8;
inline constexpr std::uint32_t kDebugRegenerationInterval = 16;

// A fingerprint of everything a node holds (sampled regeneration).
Cartographer::Fingerprint fingerprint(const std::vector<NodeData>& nodes);

// Test-only access (versions.md: test-only APIs are called out in releases.md).
struct CartographerTestAccess {
    static void corruptPending(const Cartographer& c);  // flips a bit of every pending fingerprint
    static std::size_t pending(const Cartographer& c);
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
