#pragma once
// Seed keys (worldgen/seed-keys; versions.md v0.2.11 step b, v0.2.16 step d):
// the world seed, stub keys per release tier and key region, the regions a
// request needs (requiredKeys), and each field's octave seeds per region. The
// noise is one worldwide field per octave (src/noise/lattice.h): each lattice
// corner hashed with the seed of the region it lies in, so there is no
// blending and no per-region rotation (v0.2.16 step d, owner 2026-12-11).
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

#include <glm/vec3.hpp>

#include "cartographer/request.h"

namespace cartographer {

// Release tiers (worldgen/seed-keys): octaves grouped by wavelength, each
// tier with its own grid of key regions (owner, 2026-12-05: two tiers, no
// mid and no world-wide continental key): near, octaves of 512 and finer,
// what is seen nearby (the caves' coarsest octave and the surface's fine
// detail), released within 32 × 512 = 2¹⁴ units (the level rule, levelK
// 128); far, octaves of 1,024 up to the top's 262,144, seen across the
// whole view, so released across it.
enum class Tier : std::uint8_t { Near, Far };
inline constexpr int kTierCount = 2;
inline constexpr Tier kAllTiers[kTierCount] = {Tier::Near, Tier::Far};
const char* tierName(Tier t);

// 2D fields are keyed by columns (every height), 3D fields by cells.
enum class KeyGrid : std::uint8_t { Column, Cell };

struct TierSpec {
    int log2Spacing;      // a key region's edge, 2^log2Spacing units
    std::int64_t offset;  // the grid's offset on every axis (units)
};
// Spacings (owner, 2026-12-05; worldgen/seed-keys): near 2¹³, the least a
// 2¹³ cube node (which samples the 512 octave) allows, so no box spans more
// than 3 regions an axis; far 2²⁰, 4 of the top octave's wavelengths.
// Offsets are odd and differ modulo the near spacing, so the tiers' region
// boundaries never coincide, and none lies on a node boundary; the far one,
// 2¹⁹ + 1, puts the origin mid-region.
inline constexpr TierSpec kTierSpecs[kTierCount] = {
    {13, 3011},
    {20, (std::int64_t{1} << 19) + 1},
};
constexpr const TierSpec& spec(Tier t) { return kTierSpecs[static_cast<int>(t)]; }
constexpr std::int64_t spacing(Tier t) { return std::int64_t{1} << spec(t).log2Spacing; }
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

// A field's octave's seed in one key region, derived one-way from the
// region's key (BLAKE3 keyed by it, over a label of the field, the grid and
// the octave's index in its field), so a seed cracked from the terrain says
// nothing of the region's other octaves or fields (v0.2.16 step d).
std::int32_t octaveSeed(const Key& key, std::uint32_t field, KeyGrid g, std::uint32_t octave);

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
// reach past the box (the far edge and the apron) and by the noise's reach
// at the band's coarsest octave (noise::regionPad): columns for 2D fields,
// cells for 3D ones.
KeySet requiredKeys(const Request& request);
// The column regions a lone point's 2D fields may read sampled down to
// `minWavelength` (the planning probe, Cartographer::estimateSurface): in
// each tier, those within the noise's margin of the point at the coarsest
// octave of any of the tier's 2D bands it samples (requiredKeys' rule).
KeySet probeKeys(double x, double y, double minWavelength);

}  // namespace cartographer
