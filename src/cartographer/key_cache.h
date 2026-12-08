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
#include <deque>
#include <cstdint>
#include <mutex>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include <glm/vec3.hpp>

#include "cartographer/seed_keys.h"
#include "cartographer/terra_toy.h"
#include "cartographer/noise.h"

namespace cartographer {

// What a key region derives: per field of the region's grid, its parameters
// (BLAKE3 over the key) and its band of the region's tier, prepared.
struct RegionData {
    Key key;
    struct Field {
        bool used = false;      // a field of the region's grid
        FieldParams params;
        bool prepared = false;  // the field has a band in the region's tier
        NoiseField band;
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

// Evaluates one field's bands for one request: blends over key regions,
// looking regions up through the request's KeyView (so generation is held
// to its declared keys).
class FieldSampler {
public:
    FieldSampler(const KeyView& keys, terra::Field field) : keys_(keys), field_(field), grid_(terra::grid(field)) {}

    // Adds the band's first `octaves` octaves at p (z ignored for 2D
    // fields) to v: per region, in blendAt's order, v += factor ×
    // (amplitude × weight × FBm), where amplitude is the top octave's and
    // factor scales the band there (erosion's; 1 by default).
    void addBand(const terra::Band& b, int octaves, const glm::dvec3& p, double& v, double factor = 1.0);
    // The same at every point of a grid, given by its coordinates per axis
    // (one for z in 2D; v indexed x fastest): the blend per axis computed
    // once a coordinate, one noise call per key region over the points it
    // weights, and per point the same additions as the lone point's, so a
    // point's bits don't depend on its grid.
    // With zCount (one per column, x fastest), only each column's first
    // zCount z coordinates are sampled and added to; the rest of v is left.
    // With factor (one per column, x fastest; 2D), each column's terms are
    // scaled by its factor, as the lone point's.
    void addBand(const terra::Band& b, int octaves, const std::array<std::vector<double>, 3>& axes, std::span<double> v,
                 std::span<const int> zCount = {}, std::span<const double> factor = {});
    // The band's octave `octave` alone, unweighted, blended over key
    // regions: v += weight × noise (the per-octave engine, terra_toy.h),
    // at a point and over a 2D grid by the same additions.
    void addOctave(const terra::Band& b, int octave, const glm::dvec3& p, double& v);
    void addOctave(const terra::Band& b, int octave, const std::array<std::vector<double>, 3>& axes, std::span<double> v);

private:
    // A 2D grid's octaves alone, per tier: each key region's points, their
    // noise coordinates (found once for all the band's octaves) and their
    // blend weights (none with one region).
    struct OctavePlan {
        Tier tier;
        std::vector<double> xs, ys;
        struct Part {
            KeyId region;
            std::vector<float> tx, ty;
            std::vector<std::uint32_t> index;
            std::vector<double> weight;
        };
        std::vector<Part> parts;
    };
    const OctavePlan& octavePlan(Tier tier, const std::array<std::vector<double>, 3>& axes);
    std::deque<OctavePlan> plans_;  // a deque: references stay valid as plans are added
    void add(Tier tier, double amplitude, int octaves, int single, const std::array<std::vector<double>, 3>& axes, std::span<double> v,
             std::span<const int> zCount, std::span<const double> factor);
    const NoiseField& prepared(const KeyId& region);

    const KeyView& keys_;
    terra::Field field_;
    KeyGrid grid_;
    struct Seen {
        KeyId region;
        const RegionData* data;
    };
    std::vector<Seen> seen_;  // a request touches a few dozen regions at most
    std::size_t last_ = 0;    // the entry the previous lookup found (most samples repeat it)
};

}  // namespace cartographer
