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
#include "cartographer/noise.h"

namespace cartographer {

// What a key region derives: per field of the region's grid, its parameters
// (BLAKE3 over the key) and its octaves of the region's tier, prepared.
struct RegionData {
    Key key;
    struct Field {
        bool used = false;                // a field of the region's grid
        FieldParams params;
        std::vector<NoiseOctave> octaves;  // by octave index
        std::vector<char> prepared;       // whether octaves[i] is (the region's tier's octaves)
    };
    std::array<Field, terra::kFieldCount> fields;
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

// Evaluates one field's octaves for one request: blends over key regions,
// looking regions up through the request's KeyView (so generation is held
// to its declared keys). An octave of the generator's table uses the
// region's prepared one; any other (tests) is prepared from the region's
// parameters and kept for the sampler's life.
class FieldSampler {
public:
    FieldSampler(const KeyView& keys, std::uint32_t field, KeyGrid grid) : keys_(keys), field_(field), grid_(grid) {}

    // Octave `octave` of the field, of wavelength λ and in tier `tier`, at p
    // (z ignored for 2D fields).
    double octave(Tier tier, std::uint32_t octave, double wavelength, const glm::dvec3& p);
    // The same octave times `amplitude`, added to v at every point of a
    // grid, given by its coordinates per axis (one for z in 2D; v indexed x
    // fastest): the blend per axis computed once a coordinate, one noise
    // call per key region over the points it weights, and per point the
    // same sum as octave()'s, so a point's bits don't depend on its grid.
    void addOctave(Tier tier, std::uint32_t octave, double wavelength, double amplitude,
                   const std::array<std::vector<double>, 3>& axes, std::span<double> v);

private:
    const NoiseOctave& prepared(const KeyId& region, std::uint32_t octave, double wavelength);

    const KeyView& keys_;
    std::uint32_t field_;
    KeyGrid grid_;
    struct Seen {
        KeyId region;
        const RegionData* data;
    };
    std::vector<Seen> seen_;  // a request touches a few dozen regions at most
    std::size_t last_ = 0;    // the entry the previous lookup found (most samples repeat it)
    struct Other {
        KeyId region;
        std::uint32_t octave;
        double wavelength;
        NoiseOctave prepared;
    };
    std::vector<Other> others_;
    // addOctave's scratch: per point its blend terms' weights and values
    // (up to 8, in blend order), and one region's points.
    std::vector<double> weights_;
    std::vector<float> values_;
    std::vector<std::uint32_t> slots_;
    std::vector<glm::dvec3> points_;
    std::vector<float> out_;
};

}  // namespace cartographer
