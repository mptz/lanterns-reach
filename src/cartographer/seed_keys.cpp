// Seed keys (seed_keys.h; versions.md v0.2.11 step b).

#include "cartographer/seed_keys.h"
#include "cartographer/grid.h"
#include "cartographer/terra.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

#include <blake3.h>
#include <utf8proc.h>

#include "fatal.h"
#include "noise/lattice.h"
#include "uid.h"

namespace cartographer {

namespace {

// Context strings name one use each (deps/hashing).
constexpr std::string_view kKeyContext = "lanterns-reach 2026-11-29 terrain stub key v1";

void put64(std::string& s, std::int64_t v) {
    const auto u = static_cast<std::uint64_t>(v);
    for (int i = 0; i < 8; ++i) s.push_back(static_cast<char>((u >> (8 * i)) & 0xFF));
}

std::int64_t floorToInt(double v) { return static_cast<std::int64_t>(std::floor(v)); }

}  // namespace

namespace {

// The region indices covering [lo, hi] on one axis of a tier's grid.
std::pair<std::int64_t, std::int64_t> regionRange(Tier t, double lo, double hi) {
    const double s = static_cast<double>(spacing(t));
    const double o = static_cast<double>(spec(t).offset);
    return {floorToInt((lo - o) / s), floorToInt((hi - o) / s)};
}

std::uint32_t le32(const std::uint8_t* b) {
    return std::uint32_t{b[0]} | std::uint32_t{b[1]} << 8 | std::uint32_t{b[2]} << 16 | std::uint32_t{b[3]} << 24;
}

}  // namespace

const char* tierName(Tier t) {
    switch (t) {
        case Tier::Near: return "near";
        case Tier::Far: return "far";
    }
    return "?";
}

std::size_t KeyIdHash::operator()(const KeyId& k) const {
    std::uint64_t h = static_cast<std::uint64_t>(k.tier) * 3 + static_cast<std::uint64_t>(k.grid);
    for (std::int64_t v : {k.x, k.y, k.z}) h = (h ^ static_cast<std::uint64_t>(v)) * 0x9E3779B97F4A7C15ull;
    return static_cast<std::size_t>(h ^ (h >> 29));
}

namespace {

// Unicode's White_Space property (PropList.txt), unchanged since Unicode 6.3,
// which utf8proc doesn't carry: the 25 code points.
bool isWhiteSpace(utf8proc_int32_t c) {
    return (c >= 0x09 && c <= 0x0D) || c == 0x20 || c == 0x85 || c == 0xA0 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F ||
           c == 0x3000;
}

void appendUtf8(std::string& out, utf8proc_int32_t c) {
    utf8proc_uint8_t buf[4];
    const utf8proc_ssize_t n = utf8proc_encode_char(c, buf);
    out.append(reinterpret_cast<const char*>(buf), static_cast<std::size_t>(n));
}

// The code points of valid UTF-8, or no value.
std::optional<std::vector<utf8proc_int32_t>> decode(std::string_view s) {
    std::vector<utf8proc_int32_t> out;
    auto p = reinterpret_cast<const utf8proc_uint8_t*>(s.data());
    utf8proc_ssize_t left = static_cast<utf8proc_ssize_t>(s.size());
    while (left > 0) {
        utf8proc_int32_t c;
        const utf8proc_ssize_t n = utf8proc_iterate(p, left, &c);
        if (n <= 0 || c < 0) return std::nullopt;
        out.push_back(c);
        p += n;
        left -= n;
    }
    return out;
}

}  // namespace

// The steps, in order (the decisions are worldgen/seed-keys'):
//  1. Valid UTF-8 only.
//  2. Per code point: unassigned (Cn, which includes the noncharacters) and
//     private use (Co) are rejected, so a later Unicode version, which may
//     assign them and change their normalisation, can't change a seed;
//     default-ignorable code points (Default_Ignorable_Code_Point: ZWSP, the
//     BOM, joiners, variation selectors, soft hyphen, tags, ...) are removed,
//     as UTS #46 does; controls (Cc) other than White_Space are rejected.
//  3. NFC.
//  4. Space separators (Zs) mapped to U+0020, as OpaqueString does.
//  5. White_Space trimmed from both ends (OpaqueString doesn't trim).
//  6. Whitespace left inside other than U+0020 (tab, line breaks) is
//     rejected, as is an empty result. Runs of spaces are kept.
// Bumping utf8proc's Unicode version only accepts more strings: NFC is stable
// for assigned characters. (Default_Ignorable_Code_Point and White_Space are
// not formally stable, but haven't changed for assigned characters since 6.3.)
std::optional<std::string> canonicalSeedString(std::string_view seed) {
    const auto in = decode(seed);
    if (!in) return std::nullopt;
    std::string filtered;
    for (utf8proc_int32_t c : *in) {
        const utf8proc_property_t* prop = utf8proc_get_property(c);
        if (prop->category == UTF8PROC_CATEGORY_CN || prop->category == UTF8PROC_CATEGORY_CO ||
            prop->category == UTF8PROC_CATEGORY_CS)
            return std::nullopt;
        if (prop->ignorable) continue;
        if (prop->category == UTF8PROC_CATEGORY_CC && !isWhiteSpace(c)) return std::nullopt;
        appendUtf8(filtered, c);
    }

    utf8proc_uint8_t* nfc = nullptr;
    const utf8proc_ssize_t n =
        utf8proc_map(reinterpret_cast<const utf8proc_uint8_t*>(filtered.data()),
                     static_cast<utf8proc_ssize_t>(filtered.size()), &nfc,
                     UTF8PROC_STABLE | UTF8PROC_COMPOSE | UTF8PROC_REJECTNA);
    if (n < 0) return std::nullopt;
    const auto composed = decode(std::string_view(reinterpret_cast<const char*>(nfc), static_cast<std::size_t>(n)));
    utf8proc_free(nfc);
    if (!composed) return std::nullopt;

    std::vector<utf8proc_int32_t> cps = *composed;
    for (utf8proc_int32_t& c : cps)
        if (utf8proc_category(c) == UTF8PROC_CATEGORY_ZS) c = 0x20;
    std::size_t first = 0, last = cps.size();
    while (first < last && isWhiteSpace(cps[first])) ++first;
    while (last > first && isWhiteSpace(cps[last - 1])) --last;
    if (first == last) return std::nullopt;

    std::string out;
    for (std::size_t i = first; i < last; ++i) {
        if (cps[i] != 0x20 && isWhiteSpace(cps[i])) return std::nullopt;
        appendUtf8(out, cps[i]);
    }
    return out;
}

std::optional<WorldSeed> WorldSeed::fromString(std::string_view seed) {
    const auto canonical = canonicalSeedString(seed);
    if (!canonical) return std::nullopt;
    blake3_hasher h;
    blake3_hasher_init(&h);
    blake3_hasher_update(&h, canonical->data(), canonical->size());
    WorldSeed w;
    blake3_hasher_finalize(&h, w.bytes.data(), w.bytes.size());
    return w;
}

Key KeyDeriver::derive(const KeyId& id) const {
    std::string material(reinterpret_cast<const char*>(seed_.bytes.data()), seed_.bytes.size());
    material.push_back(static_cast<char>(dimension_));
    material.push_back(static_cast<char>(id.tier));
    material.push_back(static_cast<char>(id.grid));
    put64(material, id.x);
    put64(material, id.y);
    put64(material, id.z);
    return Key{blake3DeriveKey256(kKeyContext, material)};
}

KeyId regionAt(Tier t, KeyGrid g, const glm::dvec3& p) {
    const double s = static_cast<double>(spacing(t));
    const double o = static_cast<double>(spec(t).offset);
    KeyId k{t, g, floorToInt((p.x - o) / s), floorToInt((p.y - o) / s), 0};
    if (g == KeyGrid::Cell) k.z = floorToInt((p.z - o) / s);
    return k;
}

std::int32_t octaveSeed(const Key& key, std::uint32_t field, KeyGrid g, std::uint32_t octave) {
    // The label: its purpose, then the field, the grid and the octave
    // (deps/hashing: one context a use).
    static constexpr char kLabel[] = "octave seed v1";
    std::uint8_t in[sizeof kLabel + 9];
    std::memcpy(in, kLabel, sizeof kLabel);
    std::uint8_t* p = in + sizeof kLabel;
    for (int i = 0; i < 4; ++i) *p++ = static_cast<std::uint8_t>(field >> (8 * i));
    *p++ = static_cast<std::uint8_t>(g);
    for (int i = 0; i < 4; ++i) *p++ = static_cast<std::uint8_t>(octave >> (8 * i));
    blake3_hasher h;
    blake3_hasher_init_keyed(&h, key.bytes.data());
    blake3_hasher_update(&h, in, sizeof in);
    std::uint8_t out[4];
    blake3_hasher_finalize(&h, out, sizeof out);
    return static_cast<std::int32_t>(le32(out));
}

bool KeySet::contains(const KeyId& k) const { return std::binary_search(keys.begin(), keys.end(), k); }

namespace {

void addKeys(const NodeBox& box, KeySet& set) {
    const std::int64_t size = std::int64_t{1} << box.log2Size;
    const std::int64_t s = box.log2Size == kRootLog2 ? kRoot2DSpacing : size / kGridSamples;
    // The grid's reach past the box: the apron below, the far edge and the
    // apron above (in x and y the 2D's, wider, v0.2.42; in z the 3D's).
    const double below = static_cast<double>(kApron2D * s), above = static_cast<double>((1 + kApron2D) * s);
    const double belowZ = static_cast<double>(kApronSamples * s), aboveZ = static_cast<double>((1 + kApronSamples) * s);
    for (const terra::Field f : terra::kFields) {
        const bool cell = terra::grid(f) == KeyGrid::Cell;
        const bool lattice = terra::onLattice(f);
        if (cell && !lattice && box.kind != NodeKind::Cube) continue;  // column nodes hold no 3D field but the lattice's
        if (terra::forMembersOnly(f) && (box.kind != NodeKind::Cube || s > terra::kMemberSpacing)) continue;  // v0.2.44 c
        // A lattice field's points (v0.2.43): the box aligned outward to the
        // lattice and its apron, within three lattice spacings of the box; in
        // a column node every height a surface may have.
        const std::int64_t l = terra::latticeSpacing(s);
        const double reach = static_cast<double>(3 * l);
        for (const terra::Band& b : terra::bands(f)) {
            if (terra::octavesSampled(b, terra::sampledInFull(f) ? 0.0 : terra::finestSampled(lattice ? l : s)) == 0) continue;
            const Tier t = b.tier;
            // The noise's own margin at the band's coarsest octave (its
            // largest): every region a corner it reads may lie in.
            const double h = noise::regionPad(terra::noiseKind(f), 1.0 / b.top);
            const auto range = [&](std::int64_t lo, double down, double up) {
                return regionRange(t, static_cast<double>(lo) - down - h, static_cast<double>(lo + size) + up + h);
            };
            const bool wide = lattice || terra::readOnLattice2D(f);
            const double down = wide ? std::max(below, reach) : below, up = wide ? std::max(above, reach) : above;
            const auto [ix0, ix1] = range(box.min.x, down, up);
            const auto [iy0, iy1] = range(box.min.y, down, up);
            const auto [iz0, iz1] = !cell     ? std::pair<std::int64_t, std::int64_t>{0, 0}
                                    : !lattice ? range(box.min.z, belowZ, aboveZ)
                                    : box.kind == NodeKind::Cube
                                        ? range(box.min.z, reach, reach)
                                        : regionRange(t, terra::kSurfaceFloor - reach - h, terra::kSurfaceCeiling + reach + h);
            for (std::int64_t i = ix0; i <= ix1; ++i)
                for (std::int64_t j = iy0; j <= iy1; ++j)
                    for (std::int64_t k = iz0; k <= iz1; ++k) set.keys.push_back({t, terra::grid(f), i, j, k});
        }
    }
}

}  // namespace

KeySet probeKeys(double x, double y, double minWavelength) {
    KeySet set;
    for (const Tier t : kAllTiers) {
        double pad = 0.0;
        for (const terra::Field f : terra::kFields) {
            if (terra::grid(f) != KeyGrid::Column) continue;
            for (const terra::Band& b : terra::bands(f))
                if (b.tier == t && terra::octavesSampled(b, terra::sampledInFull(f) ? 0.0 : minWavelength) > 0)
                    pad = std::max(pad, noise::regionPad(terra::noiseKind(f), 1.0 / b.top));
        }
        if (pad == 0.0) continue;
        const auto [ix0, ix1] = regionRange(t, x - pad, x + pad);
        const auto [iy0, iy1] = regionRange(t, y - pad, y + pad);
        for (std::int64_t i = ix0; i <= ix1; ++i)
            for (std::int64_t j = iy0; j <= iy1; ++j) set.keys.push_back({t, KeyGrid::Column, i, j, 0});
    }
    std::sort(set.keys.begin(), set.keys.end());
    return set;
}

KeySet requiredKeys(const Request& request) {
    KeySet set;
    for (const NodeBox& b : outputBoxes(request)) addKeys(b, set);
    std::sort(set.keys.begin(), set.keys.end());
    set.keys.erase(std::unique(set.keys.begin(), set.keys.end()), set.keys.end());
    return set;
}

}  // namespace cartographer
