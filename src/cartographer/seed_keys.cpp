// Seed keys (seed_keys.h; versions.md v0.2.11 step b).

#include "cartographer/seed_keys.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>
#include <string>

#include <blake3.h>
#include <utf8proc.h>

#include "fatal.h"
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

// One axis of a blend: the region index and, within the transition band
// around a boundary, the neighbour and the weights.
AxisBlend axisBlend(Tier t, double p) {
    const double s = static_cast<double>(spacing(t));
    const double rel = p - static_cast<double>(spec(t).offset);
    const std::int64_t i = floorToInt(rel / s);
    const double u = rel - static_cast<double>(i) * s;  // in [0, s)
    const double h = transitionWidth(t) / 2.0;
    if (u < h) {
        const double w = 0.5 + 0.5 * u / h;
        return {{i, i - 1}, {w, 1.0 - w}, w < 1.0 ? 2 : 1};
    }
    if (s - u < h) {
        const double w = 0.5 + 0.5 * (s - u) / h;
        return {{i, i + 1}, {w, 1.0 - w}, w < 1.0 ? 2 : 1};
    }
    return {{i, i}, {1.0, 0.0}, 1};
}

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
double unit(const std::uint8_t* b) {  // [0, 1) from 8 bytes, 53 bits
    std::uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v |= std::uint64_t{b[i]} << (8 * i);
    return static_cast<double>(v >> 11) * 0x1.0p-53;
}

}  // namespace

const char* tierName(Tier t) {
    switch (t) {
        case Tier::Near: return "near";
        case Tier::Mid: return "mid";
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

Blend blendAt(Tier t, KeyGrid g, const glm::dvec3& p) {
    Blend b;
    forEachBlendTerm(t, g, p, [&](const KeyId& r, double w) { b.terms[static_cast<std::size_t>(b.count++)] = {r, w}; });
    return b;
}

FieldParams fieldParams(const Key& key, std::uint32_t field, KeyGrid g) {
    std::uint8_t in[5] = {static_cast<std::uint8_t>(field), static_cast<std::uint8_t>(field >> 8),
                          static_cast<std::uint8_t>(field >> 16), static_cast<std::uint8_t>(field >> 24),
                          static_cast<std::uint8_t>(g)};
    blake3_hasher h;
    blake3_hasher_init_keyed(&h, key.bytes.data());
    blake3_hasher_update(&h, in, sizeof in);
    std::uint8_t out[32];
    blake3_hasher_finalize(&h, out, sizeof out);
    FieldParams f;
    f.seed = le32(out);
    constexpr double kTau = 2.0 * std::numbers::pi;
    if (g == KeyGrid::Column) {
        const double a = kTau * unit(out + 4);
        const double c = std::cos(a), s = std::sin(a);
        f.rotation = glm::dmat3(glm::dvec3(c, s, 0.0), glm::dvec3(-s, c, 0.0), glm::dvec3(0.0, 0.0, 1.0));
    } else {
        // A uniformly random unit quaternion (Shoemake), as a matrix.
        const double u1 = unit(out + 4), u2 = unit(out + 12), u3 = unit(out + 20);
        const double a = std::sqrt(1.0 - u1), b = std::sqrt(u1);
        const double x = a * std::sin(kTau * u2), y = a * std::cos(kTau * u2);
        const double z = b * std::sin(kTau * u3), w = b * std::cos(kTau * u3);
        f.rotation = glm::dmat3(glm::dvec3(1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)),
                                glm::dvec3(2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x)),
                                glm::dvec3(2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)));
    }
    return f;
}

bool KeySet::contains(const KeyId& k) const { return std::binary_search(keys.begin(), keys.end(), k); }

namespace {

void addKeys(const NodeBox& box, KeySet& set) {
    for (Tier t : {Tier::Near, Tier::Mid, Tier::Far}) {
        const int top = spec(t).topLog2;
        if (box.log2Size > top) continue;  // the chain never reaches the tier's octaves
        const std::int64_t size = std::int64_t{1} << top;
        const std::int64_t mask = ~(size - 1);
        // The ancestor at the tier's top size (aligned), widened.
        const double margin = gridOverhang(top) + transitionWidth(t) / 2.0;
        const double x0 = static_cast<double>(box.min.x & mask) - margin, x1 = static_cast<double>((box.min.x & mask) + size) + margin;
        const double y0 = static_cast<double>(box.min.y & mask) - margin, y1 = static_cast<double>((box.min.y & mask) + size) + margin;
        const auto [ix0, ix1] = regionRange(t, x0, x1);
        const auto [iy0, iy1] = regionRange(t, y0, y1);
        for (std::int64_t i = ix0; i <= ix1; ++i)
            for (std::int64_t j = iy0; j <= iy1; ++j) set.keys.push_back({t, KeyGrid::Column, i, j, 0});
        std::optional<std::pair<double, double>> zSpan;
        if (t == Tier::Far) {
            zSpan = {{static_cast<double>(-kRegionalHalfHeight) - margin, static_cast<double>(kRegionalHalfHeight) + margin}};
        } else if (box.kind == NodeKind::Cube) {
            const std::int64_t z = box.min.z & mask;
            zSpan = {{static_cast<double>(z) - margin, static_cast<double>(z + size) + margin}};
        }
        if (zSpan) {
            const auto [iz0, iz1] = regionRange(t, zSpan->first, zSpan->second);
            for (std::int64_t i = ix0; i <= ix1; ++i)
                for (std::int64_t j = iy0; j <= iy1; ++j)
                    for (std::int64_t k = iz0; k <= iz1; ++k) set.keys.push_back({t, KeyGrid::Cell, i, j, k});
        }
    }
}

}  // namespace

KeySet requiredKeys(const Request& request) {
    KeySet set;
    for (const NodeBox& b : outputBoxes(request)) addKeys(b, set);
    std::sort(set.keys.begin(), set.keys.end());
    set.keys.erase(std::unique(set.keys.begin(), set.keys.end()), set.keys.end());
    return set;
}

void KeyCache::give(const KeyId& id, const Key& key) {
    std::lock_guard lock(mutex_);
    const auto [it, inserted] = keys_.try_emplace(id, key);
    FATAL_UNLESS(inserted || it->second == key, "a key region given two different keys");
}

std::optional<Key> KeyCache::find(const KeyId& id) const {
    std::lock_guard lock(mutex_);
    const auto it = keys_.find(id);
    if (it == keys_.end()) return std::nullopt;
    return it->second;
}

std::vector<KeyId> KeyCache::missing(const KeySet& declared) const {
    std::lock_guard lock(mutex_);
    std::vector<KeyId> out;
    for (const KeyId& k : declared.keys)
        if (!keys_.contains(k)) out.push_back(k);
    return out;
}

std::size_t KeyCache::size() const {
    std::lock_guard lock(mutex_);
    return keys_.size();
}

Key KeyView::lookup(const KeyId& id) const {
    const bool declared = declared_.contains(id);
    if (kAuditKeyLookups) FATAL_UNLESS(declared, "generation looked up a key outside requiredKeys (the key audit)");
    const std::optional<Key> k = cache_.find(id);
    FATAL_UNLESS(k || declared, "generation needed a key outside requiredKeys: key release is wrong");
    FATAL_UNLESS(k, "generation needed a declared key that wasn't given (requests check first)");
    return *k;
}

}  // namespace cartographer
