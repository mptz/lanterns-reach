#pragma once
// Seed keys (worldgen/seed-keys; versions.md v0.2.11 step b): the world seed,
// stub keys per release tier and key region, the regions a request needs
// (requiredKeys), the blend between neighbouring regions, a field's seed and
// rotation per region, the Cartographer's key cache, and a request's view of
// it (KeyView), which holds generation to the keys it declared.
//
// Stub keys stand in for v0.3's real derivation: BLAKE3 in key-derivation
// mode (the crypto hash, owner 2026-11-29) over the world seed, dimension,
// tier, grid and region coordinates. They are one-way, so a client given keys
// can't recover the world seed; only one kind of key exists until clients do.

#include <array>
#include <compare>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <glm/mat3x3.hpp>
#include <glm/vec3.hpp>

#include "cartographer/request.h"

namespace cartographer {

// Release tiers (worldgen/seed-keys' placeholder table): octaves grouped by
// band, each tier with its own grid of key regions. The continental tier
// (owner, 2026-12-05; v0.2.15 step f) holds the octaves coarser than the far
// tier's key spacing: one region holds the whole world, so nothing blends
// across them (f32 holds at that scale without keys, and the continents'
// layout is fine to leak).
enum class Tier : std::uint8_t { Near, Mid, Far, Continental };
inline constexpr int kTierCount = 4;
inline constexpr Tier kAllTiers[kTierCount] = {Tier::Near, Tier::Mid, Tier::Far, Tier::Continental};
const char* tierName(Tier t);

// 2D fields are keyed by columns (every height), 3D fields by cells.
enum class KeyGrid : std::uint8_t { Column, Cell };

struct TierSpec {
    int log2Spacing;      // a key region's edge, 2^log2Spacing units
    std::int64_t offset;  // the grid's offset on every axis (units)
};
// Placeholders. Spacings from worldgen/seed-keys (2¹⁰, 2¹³, 2¹⁷). Offsets are
// odd and differ modulo each finer spacing, so no two tiers' region
// boundaries coincide, and none lies on a node boundary. The continental
// tier's one region, 2⁴⁰ across and centred on the origin, holds every
// point of the ±10⁹ world, with its boundaries far outside it.
inline constexpr TierSpec kTierSpecs[kTierCount] = {
    {10, 379},
    {13, 3011},
    {17, 48611},
    {40, -(std::int64_t{1} << 39)},
};
constexpr const TierSpec& spec(Tier t) { return kTierSpecs[static_cast<int>(t)]; }
constexpr std::int64_t spacing(Tier t) { return std::int64_t{1} << spec(t).log2Spacing; }
// The transition band between neighbouring regions, centred on their
// boundary: an eighth of the tier's spacing (a placeholder).
constexpr double transitionWidth(Tier t) { return static_cast<double>(spacing(t)) / 8.0; }

// A key region: its tier, grid and index on that grid (z is 0 for columns).
struct KeyId {
    Tier tier = Tier::Far;
    KeyGrid grid = KeyGrid::Column;
    std::int64_t x = 0, y = 0, z = 0;
    constexpr auto operator<=>(const KeyId&) const = default;
};
struct KeyIdHash {
    std::size_t operator()(const KeyId& k) const;
};

struct Key {
    std::array<std::uint8_t, 32> bytes{};
    constexpr bool operator==(const Key&) const = default;
};

// A seed string's canonical form (worldgen/seed-keys), modelled on RFC 8265's
// OpaqueString with trimming, at utf8proc's Unicode version (18): default-
// ignorable code points removed, NFC, every space separator (Zs) mapped to
// U+0020, White_Space trimmed from both ends. No value for invalid UTF-8, an
// unassigned, private-use or noncharacter code point, a control character
// other than leading or trailing whitespace, any whitespace inside other
// than U+0020, or nothing left. Idempotent; seeds that are the same text
// (canonically equivalent, or differing only in invisibles or surrounding
// whitespace) have the same form.
std::optional<std::string> canonicalSeedString(std::string_view seed);

// The world seed: BLAKE3 of the seed string's canonical form, so no value
// where canonicalSeedString has none.
struct WorldSeed {
    std::array<std::uint8_t, 32> bytes{};
    static std::optional<WorldSeed> fromString(std::string_view seed);
};

// The server's key provider: derives any region's key from the world seed.
// A client never holds one (it is given keys instead).
class KeyDeriver {
public:
    KeyDeriver(const WorldSeed& seed, Dimension dimension) : seed_(seed), dimension_(dimension) {}
    Key derive(const KeyId& id) const;

private:
    WorldSeed seed_;
    Dimension dimension_;
};

// The region of a tier's grid containing a point (z ignored for columns).
KeyId regionAt(Tier t, KeyGrid g, const glm::dvec3& p);

// The regions whose keys a point's fields blend, with their weights, which
// are positive and sum to 1: weight 1 inside a region, a linear ramp across
// the transition band around each boundary, a product over axes (two for
// columns, three for cells), so at most 4 or 8 regions. Terms come in
// ascending region order on each axis, x's outermost (so every point sums
// its terms in the order a grid visits regions).
struct Blend {
    struct Term {
        KeyId region;
        double weight = 0.0;
    };
    std::array<Term, 8> terms{};
    int count = 0;
};
Blend blendAt(Tier t, KeyGrid g, const glm::dvec3& p);

// The same terms, each passed to f(region, weight) in blendAt's order, with
// no array: the per-sample path (FieldSampler).
struct AxisBlend {
    std::int64_t index[2];
    double weight[2];
    int count;
};
AxisBlend axisBlend(Tier t, double p);
template <class F>
void forEachBlendTerm(Tier t, KeyGrid g, const glm::dvec3& p, F&& f) {
    const AxisBlend ax = axisBlend(t, p.x), ay = axisBlend(t, p.y);
    const AxisBlend az = g == KeyGrid::Cell ? axisBlend(t, p.z) : AxisBlend{{0, 0}, {1.0, 0.0}, 1};
    for (int i = 0; i < ax.count; ++i)
        for (int j = 0; j < ay.count; ++j)
            for (int k = 0; k < az.count; ++k)
                f(KeyId{t, g, ax.index[i], ay.index[j], az.index[k]}, ax.weight[i] * ay.weight[j] * az.weight[k]);
}

// A field's seed and rotation in one key region, derived one-way from the
// region's key (worldgen/seed-keys): for 2D fields the rotation is about z,
// for 3D fields a uniformly random rotation.
struct FieldParams {
    std::uint32_t seed = 0;
    glm::dmat3 rotation{1.0};
};
FieldParams fieldParams(const Key& key, std::uint32_t field, KeyGrid g);

// A sorted set of key regions.
struct KeySet {
    std::vector<KeyId> keys;
    bool contains(const KeyId& k) const;
};

// The key regions a request touches (worldgen/cartographer): pure and cheap.
// For a Children request, the union over its children. Every node samples
// its fields at its own grid points (v0.2.15 step f), so a box needs, for
// each field of its grids and each tier holding one of the octaves its
// spacing samples, that tier's regions over the box, widened by its grid's
// reach past the box (the far edge and the apron) and half the tier's
// transition band: columns for 2D fields, cells for 3D ones.
KeySet requiredKeys(const Request& request);

}  // namespace cartographer
