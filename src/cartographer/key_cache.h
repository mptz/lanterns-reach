#pragma once
// The keys the Cartographer has been given and what each one's region
// derives (versions.md v0.2.14 step a; owner, 2026-12-04: set a key up once,
// so nothing after its retrieval derives anything again). Above the noise in
// the library's layering (seed_keys: ids, derivation and blending; noise:
// an octave prepared and evaluated; here: the keys with their prepared
// data), so a generator's change of noise changes this file alone.
//
// A region's data is built when its key is given, before it is installed,
// and never changes after: a reader takes the lock only to find it, and
// holds the reference without it (entries are never removed, and an
// unordered_map's elements don't move when it rehashes).

#include <array>
#include <cstdint>
#include <mutex>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include <glm/vec3.hpp>

#include "cartographer/seed_keys.h"
#include "cartographer/terra_toy.h"
#include "noise/lattice.h"

namespace cartographer {

// What a key region derives: per field of the region's grid, the seeds of
// its octaves in the region's tier (by the octave's index in its field;
// BLAKE3 over the key, once, when the key is given).
inline constexpr std::size_t kMaxFieldOctaves = 24;
struct RegionData {
    Key key;
    struct Field {
        bool used = false;  // a field of the region's grid
        std::array<std::int32_t, kMaxFieldOctaves> seeds{};
        std::array<bool, kMaxFieldOctaves> has{};  // an octave of the region's tier
    };
    std::array<Field, terra::kFieldIdCount> fields;
};
RegionData deriveRegion(const KeyId& id, const Key& key);

// The keys, kept until restart, shared across threads under a short lock
// (invariant/cartographer/never-waits). Giving a region a different key than
// before is fatal.
class KeyCache {
public:
    void give(const KeyId& id, const Key& key);
    std::optional<Key> find(const KeyId& id) const;
    // The region's data, or null if its key isn't given; valid as long as
    // the cache, read without the lock.
    const RegionData* region(const KeyId& id) const;
    // The declared keys not yet given, in order.
    std::vector<KeyId> missing(const KeySet& declared) const;
    std::size_t size() const;
    std::size_t bytes() const;  // the regions' data and the map's buckets, roughly

private:
    mutable std::mutex mutex_;
    std::unordered_map<KeyId, RegionData, KeyIdHash> regions_;
};

// Whether every lookup is checked against the request's declared keys (debug
// builds). In every build, a needed key that is neither declared nor given is
// fatal (worldgen/cartographer: "a needed key outside the declared set").
#ifdef NDEBUG
inline constexpr bool kAuditKeyLookups = false;
#else
inline constexpr bool kAuditKeyLookups = true;
#endif

// One request's access to the cache: lookups are held to its declared keys.
class KeyView {
public:
    KeyView(const KeyCache& cache, const KeySet& declared) : cache_(cache), declared_(declared) {}
    Key lookup(const KeyId& id) const { return region(id).key; }
    const RegionData& region(const KeyId& id) const;

private:
    const KeyCache& cache_;
    const KeySet& declared_;
};

// Evaluates one field's bands for one request: each octave one worldwide
// field (src/noise), its corners seeded by the regions they lie in, looked
// up through the request's KeyView (so generation is held to its declared
// keys). A point's value is a grid's at that point, bit for bit.
class FieldSampler {
public:
    FieldSampler(const KeyView& keys, terra::Field field) : keys_(keys), field_(field), grid_(terra::grid(field)) {}

    // Adds the band's first `octaves` octaves at p (z ignored for 2D
    // fields) to v: v += factor × (amplitude × sum), where the sum is
    // FastNoise2's FBm's, Σ gainⁱ × noiseᵢ (ridged for a ridged field:
    // (1 − 2|noiseᵢ|), each octave's weight also × lerp(1, 1 − |noiseᵢ₋₁|,
    // weighting)), amplitude the top octave's and factor erosion's (1 by
    // default).
    void addBand(const terra::Band& b, int octaves, const glm::dvec3& p, double& v, double factor = 1.0);
    // The same at every point of a grid, given by its coordinates per axis
    // (one for z in 2D; v indexed x fastest), one noise call an octave.
    // With zCount (one per column, x fastest), only each column's first
    // zCount z coordinates are sampled and added to; the rest of v is left.
    // With factor (one per column, x fastest; 2D), each column's terms are
    // scaled by its factor, as the lone point's.
    void addBand(const terra::Band& b, int octaves, const std::array<std::vector<double>, 3>& axes, std::span<double> v,
                 std::span<const int> zCount = {}, std::span<const double> factor = {});
    // The band's octave `octave` alone, unweighted: v += noise (the
    // per-octave engine, terra_toy.h), at a point and over a 2D grid.
    void addOctave(const terra::Band& b, int octave, const glm::dvec3& p, double& v);
    void addOctave(const terra::Band& b, int octave, const std::array<std::vector<double>, 3>& axes, std::span<double> v);

private:
    // An octave's noise over the grid (packed by zCount) into `out`.
    std::size_t sample(const terra::Band& b, int octave, const std::array<std::vector<double>, 3>& axes, std::span<const int> zCount,
                       std::span<float> out);
    const RegionData& region(const KeyId& id);

    const KeyView& keys_;
    terra::Field field_;
    KeyGrid grid_;
    struct Seen {
        KeyId region;
        const RegionData* data;
    };
    std::vector<Seen> seen_;  // a request touches a few dozen regions at most
    std::size_t last_ = 0;    // the entry the previous lookup found (most repeat it)
};

}  // namespace cartographer
