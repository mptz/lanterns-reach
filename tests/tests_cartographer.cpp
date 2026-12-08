// Tests: the Cartographer (versions.md v0.2.11): its boundary (step a: node
// boxes, the entry guard, the request metrics, the worldgen palette's
// translation into the World's states) and its keys (step b: the world seed,
// stub keys, regions and blends, requiredKeys, the key cache and the audit).
// Registered through beacon_tests.cpp.

#include <optional>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <map>
#include <tuple>
#include <cstdio>
#include <numbers>
#include <random>
#include <set>
#include <type_traits>
#include <variant>

#include "cartographer/cartographer.h"
#include "cartographer/compose.h"
#include "cartographer/terrain.h"
#include "cartographer/terra_toy.h"
#include "cartographer/key_cache.h"
#include "cartographer/noise.h"
#include "telemetry.h"
#include "test_support.h"
#include "worldgen_translation.h"

namespace {

using cartographer::Cartographer;
using cartographer::EntryScope;
using cartographer::NodeBox;
using cartographer::NodeKind;
using cartographer::Request;
using cartographer::WorldgenMaterial;
using cartographer::KeyGrid;
using cartographer::KeyId;
using cartographer::Tier;
namespace terra = cartographer::terra;
using terra::Field;

const cartographer::KeyDeriver& testDeriver() {
    static const cartographer::KeyDeriver d(*cartographer::WorldSeed::fromString("v0.2.11 tests"),
                                            cartographer::Dimension::Terra);
    return d;
}
// Gives the Cartographer every key the request declares, as a server would.
void giveKeys(Cartographer& c, const Request& r) {
    for (const KeyId& k : cartographer::requiredKeys(r).keys) c.giveKey(k, testDeriver().derive(k));
}
// A request that must succeed: its keys given, then generated.
cartographer::Result run(Cartographer& c, const Request& r) {
    giveKeys(c, r);
    auto out = c.generate(r);
    CHECK(std::holds_alternative<cartographer::Result>(out));
    return std::get<cartographer::Result>(std::move(out));
}
constexpr NodeBox rootBox(std::int64_t x, std::int64_t y) { return {NodeKind::Column, {x, y, 0}, cartographer::kRootLog2}; }
Request nodeRequest(const NodeBox& b) { return {cartographer::Dimension::Terra, b}; }

template <class F>
bool fires(F&& f) {
    const FatalHandler saved = fatalHandler();
    fatalHandler() = throwingFatalHandler;
    bool fired = false;
    try {
        f();
    } catch (const FatalError&) {
        fired = true;
    }
    fatalHandler() = saved;
    return fired;
}

void testBoxes() {
    using cartographer::invalidBox;
    CHECK(invalidBox({NodeKind::Column, {0, 0, 0}, 17}) == nullptr);                    // a root
    CHECK(invalidBox({NodeKind::Column, {-131072, 131072, 0}, 17}) == nullptr);          // another
    CHECK(invalidBox({NodeKind::Column, {192, -64, 0}, 6}) == nullptr);                  // a 64-unit column
    CHECK(invalidBox({NodeKind::Cube, {0, -8192, -8192}, 13}) == nullptr);               // at the ceiling
    CHECK(invalidBox({NodeKind::Cube, {-64, 64, -128}, 6}) == nullptr);                  // a chunk leaf
    CHECK(invalidBox({NodeKind::Cube, {0, 0, 0}, 14}) != nullptr);                       // above the ceiling
    CHECK(invalidBox({NodeKind::Column, {0, 0, 0}, 18}) != nullptr);                     // above a root
    CHECK(invalidBox({NodeKind::Cube, {0, 0, 0}, 5}) != nullptr);                        // below a chunk
    CHECK(invalidBox({NodeKind::Column, {32, 0, 0}, 6}) != nullptr);                     // misaligned x
    CHECK(invalidBox({NodeKind::Cube, {0, 0, 96}, 6}) != nullptr);                       // misaligned z
    CHECK(invalidBox({NodeKind::Column, {0, 0, 64}, 6}) != nullptr);                     // a column's z isn't 0
    CHECK(cartographer::level({NodeKind::Column, {0, 0, 0}, 17}) == 0);
    CHECK(cartographer::level({NodeKind::Cube, {0, 0, 0}, 6}) == 11);
}

void testEntryGuard() {
    Cartographer c;
    const Request chunk = nodeRequest(rootBox(0, 0));  // a root: needs no other data
    giveKeys(c, chunk);
    CHECK(!cartographer::inEntryScope());
    CHECK(fires([&] { (void)c.generate(chunk); }));  // outside any turn
    {
        const EntryScope turn;
        CHECK(cartographer::inEntryScope());
        CHECK(!fires([&] { (void)c.generate(chunk); }));
        {
            const EntryScope nested;
            CHECK(!fires([&] { (void)c.generate(chunk); }));
        }
        CHECK(cartographer::inEntryScope());  // still in the outer one
        // An invalid request is fatal too.
        CHECK(fires([&] { (void)c.generate({cartographer::Dimension::Terra, {NodeKind::Cube, {0, 0, 0}, 14}}); }));
    }
    CHECK(!cartographer::inEntryScope());
    CHECK(fires([&] { (void)c.generate(chunk); }));  // after the turn
    static_assert(!std::is_copy_constructible_v<cartographer::Result>, "results are owned, move-only values");
}

void testMetrics() {
    telemetry::Registry& r = telemetry::registry();
    Cartographer c;
    const EntryScope turn;
    r.mergeFrame();
    const auto cube = r.find("worldgen.request.cube"), column = r.find("worldgen.request.column");
    const auto size64 = r.find("worldgen.request.size64"), root = r.find("worldgen.request.size131072");
    const auto cubeTime = r.find("worldgen.request.cube_us");
    CHECK(cube && column && size64 && root && cubeTime);
    if (!(cube && column && size64 && root && cubeTime)) return;
    auto total = [&](std::uint32_t i) { return r.total(telemetry::CounterId{i}); };
    const std::uint64_t cube0 = total(*cube), column0 = total(*column), size0 = total(*size64), root0 = total(*root);
    (void)run(c, nodeRequest(rootBox(0, 0)));
    (void)run(c, {cartographer::Dimension::Terra, {NodeKind::Cube, {64, 0, 0}, 6}});
    (void)run(c, {cartographer::Dimension::Terra, {NodeKind::Column, {0, 0, 0}, 6}});
    r.mergeFrame();
    CHECK(total(*cube) == cube0 + 1);
    CHECK(total(*column) == column0 + 2);
    CHECK(total(*size64) == size0 + 2);
    CHECK(total(*root) == root0 + 1);
    CHECK(r.kind(*cubeTime) == telemetry::Kind::Histogram);
}

// A palette for the translation tests: the toy's materials, by ULID.
constexpr cartographer::WorldgenPaletteEntry kEntries[] = {
    {WorldgenMaterial{1}, "grass", "01M8F3N34M3986D3R50903C7NN"},
    {WorldgenMaterial{2}, "dirt", "01M8F3N34KP3V5GR6YZN05KRG3"},
    {WorldgenMaterial{3}, "stone", "01M8F3N34NT0J4AT96PQW8A0GH"},
    {WorldgenMaterial{5}, "water", "01M8F3N34M3986D3R50903C7NG"},  // blue glass; 4 is unused
};
constexpr cartographer::WorldgenPalette kPalette{kEntries};

void testTranslation() {
    StateTable& states = testStates();
    const WorldgenTranslation t(kPalette, states);
    CHECK(t.state(cartographer::kWorldgenAir) == kAirState);
    CHECK(t.state(WorldgenMaterial{1}) == stateOf("grass"));
    CHECK(t.state(WorldgenMaterial{3}) == stateOf("stone"));
    CHECK(t.state(WorldgenMaterial{5}) == stateOf("glass_blue"));
    CHECK(fires([&] { (void)t.state(WorldgenMaterial{4}); }));  // not in the palette
    CHECK(fires([&] { (void)t.state(WorldgenMaterial{9}); }));

    // A uniform Brick.
    auto u = t.translate(std::make_unique<UniformBrick<WorldgenMaterial>>(WorldgenMaterial{3}));
    CHECK(u->width() == 0 && u->at(0) == stateOf("stone"));

    // A palette Brick at every width: the same cells, indices kept, and the
    // digest of a Brick built directly with the states.
    const auto term = [&](const StateId& s) { return states.digestTerm(s); };
    const WorldgenMaterial used[] = {cartographer::kWorldgenAir, WorldgenMaterial{1}, WorldgenMaterial{2},
                                     WorldgenMaterial{3}, WorldgenMaterial{5}};
    for (unsigned w : kBrickWidths) {
        const std::uint32_t n = std::min<std::uint32_t>(5, brickIndexLimit(w));
        auto g = makePaletteBrick<WorldgenMaterial>(w);
        auto direct = makePaletteBrick<StateId>(w);
        for (std::uint32_t i = 0; i < n; ++i) {
            g->append(used[i]);
            direct->append(t.state(used[i]));
        }
        std::vector<std::uint32_t> pattern(kBrickCells);
        for (std::uint32_t c = 0; c < kBrickCells; ++c) {
            pattern[c] = (c * 2654435761u >> 7) % n;
            g->setIndex(c, pattern[c]);
            direct->setIndex(c, pattern[c]);
        }
        const std::size_t indexBytes = g->indexBytes();
        std::unique_ptr<Brick<WorldgenMaterial>> before = std::move(g);
        auto out = t.translate(std::move(before));
        CHECK(out->width() == w);
        CHECK(out->indexBytes() == indexBytes);
        bool same = true;
        for (std::uint32_t c = 0; c < kBrickCells; ++c) same = same && out->at(c) == t.state(used[pattern[c]]);
        CHECK(same);
        const auto* p = dynamic_cast<const PaletteBrick<StateId>*>(out.get());
        CHECK(p != nullptr);
        if (p) {
            CHECK(p->entries() == n);
            for (std::uint32_t c = 0; c < 1000; ++c) CHECK(p->indexAt(c) == pattern[c]);
        }
        CHECK(out->fullDigest(term) == direct->fullDigest(term));
    }

    // Bad palettes.
    const cartographer::WorldgenPaletteEntry unknown[] = {{WorldgenMaterial{1}, "x", "01M8F3N34M3986D3R50903C7ZZ"}};
    CHECK(fires([&] { WorldgenTranslation(cartographer::WorldgenPalette{unknown}, states); }));
    const cartographer::WorldgenPaletteEntry twice[] = {{WorldgenMaterial{1}, "a", "01M8F3N34NT0J4AT96PQW8A0GH"},
                                                        {WorldgenMaterial{1}, "b", "01M8F3N34KP3V5GR6YZN05KRG3"}};
    CHECK(fires([&] { WorldgenTranslation(cartographer::WorldgenPalette{twice}, states); }));
    const cartographer::WorldgenPaletteEntry oneState[] = {{WorldgenMaterial{1}, "a", "01M8F3N34NT0J4AT96PQW8A0GH"},
                                                           {WorldgenMaterial{2}, "b", "01M8F3N34NT0J4AT96PQW8A0GH"}};
    CHECK(fires([&] { WorldgenTranslation(cartographer::WorldgenPalette{oneState}, states); }));
    const cartographer::WorldgenPaletteEntry air[] = {{cartographer::kWorldgenAir, "air", "01M8F3N34NT0J4AT96PQW8A0GH"}};
    CHECK(fires([&] { WorldgenTranslation(cartographer::WorldgenPalette{air}, states); }));
}

void testSeedsAndKeys() {
    using cartographer::WorldSeed;
    // BLAKE3 of "abc" (the published value): an ASCII seed is hashed as is.
    static constexpr std::uint8_t kAbc[4] = {0x64, 0x37, 0xb3, 0xac};
    CHECK(std::equal(kAbc, kAbc + 4, WorldSeed::fromString("abc")->bytes.begin()));
    CHECK(WorldSeed::fromString("lantern")->bytes == WorldSeed::fromString("lantern")->bytes);
    CHECK(WorldSeed::fromString("lantern")->bytes != WorldSeed::fromString("Lantern")->bytes);
    // The same text gives the same seed: composed and decomposed é.
    CHECK(WorldSeed::fromString("caf\xc3\xa9")->bytes == WorldSeed::fromString("cafe\xcc\x81")->bytes);

    using cartographer::canonicalSeedString;
    const auto canon = [](std::string_view s) { return canonicalSeedString(s).value_or("<none>"); };
    CHECK(canon("caf\xc3\xa9") == "caf\xc3\xa9");
    CHECK(canon("cafe\xcc\x81") == "caf\xc3\xa9");               // NFC
    CHECK(canon("\xef\xbc\xac") == "\xef\xbc\xac");              // fullwidth L kept (NFC, not NFKC)
    CHECK(canon("  lantern\t\r\n") == "lantern");                 // trimmed
    CHECK(canon("\xe3\x80\x80lantern\xc2\xa0") == "lantern");     // ideographic space, NBSP
    CHECK(canon("my  world") == "my  world");                     // runs of spaces kept
    CHECK(canon("my\xc2\xa0world") == "my world");                // Zs mapped to U+0020
    CHECK(canon("\xef\xbb\xbflantern") == "lantern");              // BOM removed
    CHECK(canon("lan\xe2\x80\x8btern") == "lantern");              // ZWSP removed
    CHECK(canon("lan\xc2\xadtern") == "lantern");                 // soft hyphen removed
    CHECK(canon("\xe2\x9d\xa4\xef\xb8\x8f") == "\xe2\x9d\xa4");      // variation selector removed
    CHECK(canon(" \xe2\x80\x8b ") == "<none>");                    // nothing left
    CHECK(canon("") == "<none>");
    CHECK(canon("my\tworld") == "<none>");                        // whitespace inside other than U+0020
    CHECK(canon("my\nworld") == "<none>");
    CHECK(canon("my\xe2\x80\xa8world") == "<none>");               // line separator
    CHECK(canon(std::string_view("a\0b", 3)) == "<none>");         // control
    CHECK(canon("a\x7f") == "<none>");
    CHECK(canon("\xee\x80\x80") == "<none>");                      // private use U+E000
    CHECK(canon("\xef\xb7\x90") == "<none>");                      // noncharacter U+FDD0
    CHECK(canon("\xf3\xb0\x80\x80") == "<none>");                  // plane 15 private use
    CHECK(canon("\xf0\xaf\xbf\xbe") == "<none>");                  // noncharacter U+2FFFE
    CHECK(canon("\xf3\xa0\x87\xb0") == "<none>");                  // unassigned U+E01F0
    CHECK(canon("\xc3") == "<none>");                              // invalid UTF-8: truncated
    CHECK(canon("\xc0\xaf") == "<none>");                          // overlong
    CHECK(canon("\xed\xa0\x80") == "<none>");                      // surrogate
    for (std::string_view s : {"caf\xc3\xa9", "cafe\xcc\x81", " a \xc2\xa0" "b\xe2\x80\x8b ", "\xe1\x84\x80\xe1\x85\xa1"})
        CHECK(canonicalSeedString(*canonicalSeedString(s)) == canonicalSeedString(s));  // idempotent

    const cartographer::KeyDeriver a(*WorldSeed::fromString("a"), cartographer::Dimension::Terra);
    const cartographer::KeyDeriver b(*WorldSeed::fromString("b"), cartographer::Dimension::Terra);
    const KeyId k{Tier::Mid, KeyGrid::Cell, -3, 7, 1};
    CHECK(a.derive(k) == a.derive(k));
    CHECK(a.derive(k) != b.derive(k));
    std::set<std::array<std::uint8_t, 32>> distinct;
    for (Tier t : {Tier::Near, Tier::Mid, Tier::Far})
        for (KeyGrid g : {KeyGrid::Column, KeyGrid::Cell})
            for (std::int64_t x : {-1, 0, 1})
                for (std::int64_t z : {0, 1}) distinct.insert(a.derive({t, g, x, 0, z}).bytes);
    CHECK(distinct.size() == 3 * 2 * 3 * 2);
}

void testRegionsAndBlends() {
    using cartographer::blendAt;
    using cartographer::regionAt;
    using cartographer::spacing;
    using cartographer::spec;
    // Region boundaries sit at offset + i·spacing; floor below zero.
    for (Tier t : {Tier::Near, Tier::Mid, Tier::Far}) {
        const double o = static_cast<double>(spec(t).offset), s = static_cast<double>(spacing(t));
        CHECK(regionAt(t, KeyGrid::Column, {o, o, 0}).x == 0);
        CHECK(regionAt(t, KeyGrid::Column, {o - 0.5, o, 0}).x == -1);
        CHECK(regionAt(t, KeyGrid::Cell, {o + s, o, o - s}).x == 1);
        CHECK(regionAt(t, KeyGrid::Cell, {o + s, o, o - s}).z == -1);
        CHECK(regionAt(t, KeyGrid::Column, {o, o, 1e9}).z == 0);  // columns ignore height
    }
    // No two tiers' boundaries coincide, and none lies on a node boundary:
    // the offsets differ modulo every finer spacing, and are odd.
    CHECK(spec(Tier::Mid).offset % spacing(Tier::Near) != spec(Tier::Near).offset % spacing(Tier::Near));
    CHECK(spec(Tier::Far).offset % spacing(Tier::Near) != spec(Tier::Near).offset % spacing(Tier::Near));
    CHECK(spec(Tier::Far).offset % spacing(Tier::Mid) != spec(Tier::Mid).offset % spacing(Tier::Mid));
    for (Tier t : {Tier::Near, Tier::Mid, Tier::Far}) CHECK(spec(t).offset % 2 == 1);

    std::mt19937_64 rng(2026112901);
    std::uniform_real_distribution<double> coord(-400000.0, 400000.0);
    int interiorSeen = 0, bandSeen = 0;
    for (int i = 0; i < 20000; ++i) {
        const Tier t = static_cast<Tier>(i % 3);
        const KeyGrid g = (i / 3) % 2 ? KeyGrid::Cell : KeyGrid::Column;
        const glm::dvec3 p{coord(rng), coord(rng), coord(rng)};
        const auto bl = blendAt(t, g, p);
        double sum = 0;
        bool positive = true, containsOwn = false, adjacent = true;
        const KeyId own = regionAt(t, g, p);
        for (int k = 0; k < bl.count; ++k) {
            const auto& term = bl.terms[static_cast<std::size_t>(k)];
            sum += term.weight;
            positive = positive && term.weight > 0;
            containsOwn = containsOwn || term.region == own;
            adjacent = adjacent && std::abs(term.region.x - own.x) <= 1 && std::abs(term.region.y - own.y) <= 1 &&
                       std::abs(term.region.z - own.z) <= 1;
        }
        CHECK(std::abs(sum - 1.0) < 1e-12);
        CHECK(positive && containsOwn && adjacent);
        // In ascending region order, x's outermost (the order grids visit them).
        bool ascending = true;
        for (int k = 1; k < bl.count; ++k) {
            const KeyId &a = bl.terms[static_cast<std::size_t>(k - 1)].region, &b = bl.terms[static_cast<std::size_t>(k)].region;
            ascending = ascending && std::tie(a.x, a.y, a.z) < std::tie(b.x, b.y, b.z);
        }
        CHECK(ascending);
        CHECK(bl.count <= (g == KeyGrid::Cell ? 8 : 4));
        (bl.count == 1 ? interiorSeen : bandSeen)++;
    }
    CHECK(interiorSeen > 0 && bandSeen > 0);
    // At a boundary the two neighbours weigh half each; the weights are
    // continuous across it.
    const double o = static_cast<double>(spec(Tier::Near).offset);
    const glm::dvec3 mid{o + 512.0, o + 512.0, 0};  // a region's centre on y
    const auto at = blendAt(Tier::Near, KeyGrid::Column, {o, mid.y, 0});
    CHECK(at.count == 2 && std::abs(at.terms[0].weight - 0.5) < 1e-12);
    const auto lo = blendAt(Tier::Near, KeyGrid::Column, {o - 1e-6, mid.y, 0});
    const auto hi = blendAt(Tier::Near, KeyGrid::Column, {o + 1e-6, mid.y, 0});
    auto weightOf = [](const cartographer::Blend& b, std::int64_t x) {
        for (int k = 0; k < b.count; ++k)
            if (b.terms[static_cast<std::size_t>(k)].region.x == x) return b.terms[static_cast<std::size_t>(k)].weight;
        return 0.0;
    };
    CHECK(std::abs(weightOf(lo, 0) - weightOf(hi, 0)) < 1e-6);
    CHECK(std::abs(weightOf(lo, -1) - weightOf(hi, -1)) < 1e-6);

    // Field parameters: deterministic, per field and grid; rotations proper.
    const auto key = testDeriver().derive({Tier::Far, KeyGrid::Column, 0, 0, 0});
    const auto f0 = cartographer::fieldParams(key, 0, KeyGrid::Column), f1 = cartographer::fieldParams(key, 1, KeyGrid::Column);
    CHECK(f0.seed == cartographer::fieldParams(key, 0, KeyGrid::Column).seed);
    CHECK(f0.seed != f1.seed);
    for (KeyGrid g : {KeyGrid::Column, KeyGrid::Cell})
        for (std::uint32_t field = 0; field < 50; ++field) {
            const glm::dmat3 m = cartographer::fieldParams(key, field, g).rotation;
            const glm::dmat3 id = glm::transpose(m) * m;
            bool orthonormal = true;
            for (int c = 0; c < 3; ++c)
                for (int rr = 0; rr < 3; ++rr) orthonormal = orthonormal && std::abs(id[c][rr] - (c == rr ? 1.0 : 0.0)) < 1e-12;
            CHECK(orthonormal);
            CHECK(std::abs(glm::determinant(m) - 1.0) < 1e-12);
            if (g == KeyGrid::Column) CHECK(std::abs(m[2][2] - 1.0) < 1e-12);  // about z
        }
}

// Every point a request's grids sample blends only declared regions
// (acceptance 4's reach, checked on the key geometry ahead of generation),
// and a tier's keys are declared exactly where the node's spacing samples
// one of its octaves.
void testRequiredKeys() {
    using cartographer::requiredKeys;
    std::mt19937_64 rng(2026112902);
    std::uniform_int_distribution<std::int64_t> where(-(std::int64_t{1} << 20), std::int64_t{1} << 20);
    std::uniform_real_distribution<double> unit01(0.0, 1.0);
    std::size_t maxColumns[cartographer::kTierCount] = {}, maxCells[cartographer::kTierCount] = {};
    for (int i = 0; i < 400; ++i) {
        const NodeKind kind = i % 2 ? NodeKind::Cube : NodeKind::Column;
        const int log2 = kind == NodeKind::Cube ? 6 + i % 8 : 6 + i % 12;
        const std::int64_t mask = ~((std::int64_t{1} << log2) - 1);
        const NodeBox box{kind, {where(rng) & mask, where(rng) & mask, kind == NodeKind::Cube ? where(rng) / 8 & mask : 0}, log2};
        CHECK(cartographer::invalidBox(box) == nullptr);
        const Request req{cartographer::Dimension::Terra, box};
        const auto set = requiredKeys(req);
        CHECK(std::is_sorted(set.keys.begin(), set.keys.end()));
        std::size_t columns[cartographer::kTierCount] = {}, cells[cartographer::kTierCount] = {};
        for (const KeyId& k : set.keys) (k.grid == KeyGrid::Column ? columns : cells)[static_cast<int>(k.tier)]++;
        for (int t = 0; t < cartographer::kTierCount; ++t) {
            maxColumns[t] = std::max(maxColumns[t], columns[t]);
            maxCells[t] = std::max(maxCells[t], cells[t]);
        }
        // landmass: continental and far always; mid once 256 is sampled
        // (spacing 64: 2¹²), near once 32 is (spacing 8: 2⁹). caves: far
        // cells for every cube node (512 is sampled at the ceiling's spacing,
        // 128), mid and near on the landmass rule; none continental.
        const bool cube = kind == NodeKind::Cube;
        CHECK(columns[3] == 1 && columns[2] > 0);
        CHECK((columns[1] > 0) == (log2 <= 12) && (columns[0] > 0) == (log2 <= 9));
        CHECK((cells[2] > 0) == cube && (cells[1] > 0) == (cube && log2 <= 12) && (cells[0] > 0) == (cube && log2 <= 9));
        CHECK(cells[3] == 0);
        // Points across the box's grid: the apron below, the far edge and the
        // apron above.
        const std::int64_t size = std::int64_t{1} << log2;
        const std::int64_t sp = log2 == cartographer::kRootLog2 ? cartographer::kRoot2DSpacing : size / cartographer::kGridSamples;
        const double below = static_cast<double>(cartographer::kApronSamples * sp), across = static_cast<double>(size + (1 + 2 * cartographer::kApronSamples) * sp);
        const auto along = [&](std::int64_t lo) { return static_cast<double>(lo) - below + unit01(rng) * across; };
        for (int s = 0; s < 200; ++s) {
            const glm::dvec3 p{along(box.min.x), along(box.min.y), cube ? along(box.min.z) : 0.0};
            for (const Field f : terra::kFields) {
                if (terra::is3D(f) && !cube) continue;
                for (const terra::Band& b : terra::bands(f)) {
                    if (terra::octavesSampled(b, terra::finestSampled(sp)) == 0) continue;
                    const auto blend = cartographer::blendAt(b.tier, terra::grid(f), p);
                    for (int k = 0; k < blend.count; ++k) CHECK(set.contains(blend.terms[static_cast<std::size_t>(k)].region));
                }
            }
        }
    }
    // worldgen/seed-keys: at most 3×3 columns and 3×3×3 cells per tier.
    for (int t = 0; t < cartographer::kTierCount; ++t) CHECK(maxColumns[t] <= 9 && maxCells[t] <= 27);
}

void testKeyCacheAndAudit() {
    using cartographer::KeyCache;
    using cartographer::KeySet;
    using cartographer::KeyView;
    const cartographer::KeyDeriver& d = testDeriver();
    KeyCache cache;
    const KeyId a{Tier::Far, KeyGrid::Column, 0, 0, 0}, b{Tier::Far, KeyGrid::Column, 1, 0, 0},
                c{Tier::Near, KeyGrid::Cell, 4, 5, 6};
    cache.give(a, d.derive(a));
    cache.give(a, d.derive(a));  // again, the same key: fine
    CHECK(cache.size() == 1);
    CHECK(fires([&] { cache.give(a, d.derive(b)); }));  // another key for the region
    CHECK(cache.find(a) == d.derive(a) && !cache.find(b));
    KeySet declared{{a, b}};
    std::sort(declared.keys.begin(), declared.keys.end());
    CHECK(cache.missing(declared) == std::vector<KeyId>{b});

    const KeyView view(cache, declared);
    CHECK(view.lookup(a) == d.derive(a));
    CHECK(fires([&] { (void)view.lookup(c); }));  // neither declared nor given: fatal in every build
    cache.give(c, d.derive(c));
    // Given but undeclared: the audit catches it in debug builds only.
    CHECK(fires([&] { (void)view.lookup(c); }) == cartographer::kAuditKeyLookups);

    // A request with keys missing says which, and runs once they are given.
    Cartographer cart;
    const EntryScope turn;
    const Request rootReq = nodeRequest(rootBox(-131072, 0));
    const auto need0 = cartographer::requiredKeys(rootReq);
    auto first = cart.generate(rootReq);
    CHECK(std::holds_alternative<cartographer::NeedsKeys>(first));
    if (auto* n = std::get_if<cartographer::NeedsKeys>(&first)) CHECK(n->keys == need0.keys);
    for (std::size_t i = 0; i < need0.keys.size(); i += 2) cart.giveKey(need0.keys[i], d.derive(need0.keys[i]));
    auto second = cart.generate(rootReq);
    CHECK(std::holds_alternative<cartographer::NeedsKeys>(second));
    if (auto* n = std::get_if<cartographer::NeedsKeys>(&second)) {
        CHECK(n->keys.size() == need0.keys.size() / 2);
        for (const KeyId& k : n->keys) CHECK(!cart.keys().find(k));
    }
    for (const KeyId& k : need0.keys) cart.giveKey(k, d.derive(k));
    auto third = cart.generate(rootReq);
    CHECK(std::holds_alternative<cartographer::Result>(third));
    if (auto* r = std::get_if<cartographer::Result>(&third)) {
        CHECK(r->request == rootReq);
        // Below the root: only the keys the root's request didn't need are asked for.
        const Request req{cartographer::Dimension::Terra, {NodeKind::Cube, {-128, 64, -64}, 6}};
        auto fourth = cart.generate(req);
        CHECK(std::holds_alternative<cartographer::NeedsKeys>(fourth));
        if (auto* n = std::get_if<cartographer::NeedsKeys>(&fourth)) {
            CHECK(!n->keys.empty());
            for (const KeyId& k : n->keys) CHECK(!cart.keys().find(k) && cartographer::requiredKeys(req).contains(k));
        }
        for (const KeyId& k : cartographer::requiredKeys(req).keys) cart.giveKey(k, d.derive(k));
        CHECK(std::holds_alternative<cartographer::Result>(cart.generate(req)));
    }
}

// --- step c: the toy generator ----------------------------------------------


// FastNoise2's noise (noise.h; v0.2.15 steps e2 and f): one octave within
// [−1, 1], about zero mean; an FBm of n octaves within its amplitudes' sum;
// deterministic, a 2D field blind to height, a point alone the same bits as
// in a batch, and every SIMD level this CPU has the same bits
// (FASTNOISE2_STRICT_FP). One octave's steepest change, for the bounds.
double gNoiseSlope = 0.0;  // the most |Δvalue| per wavelength seen (both kinds)
void testNoise() {
    using cartographer::NoiseKind;
    using cartographer::SimdLevel;
    std::mt19937_64 rng(2026120501);
    std::uniform_real_distribution<double> small(-1.0, 1.0);
    for (KeyGrid g : {KeyGrid::Column, KeyGrid::Cell})
        for (NoiseKind kind : {NoiseKind::Simplex, NoiseKind::SuperSimplex})
            for (Tier tier : {Tier::Near, Tier::Far}) {
                const KeyId id{tier, g, 3, -2, g == KeyGrid::Cell ? 1 : 0};
                const auto params = cartographer::fieldParams(testDeriver().derive(id), 7, g);
                const double s = static_cast<double>(cartographer::spacing(tier));
                std::uniform_real_distribution<double> within(-0.6 * s, 0.6 * s);
                const auto proto = cartographer::prepareField(params, id, 64.0, kind, 0.5f);
                constexpr int kN = 20000;
                std::vector<glm::dvec3> pts(kN);
                for (auto& p : pts) p = proto.centre + glm::dvec3(within(rng), within(rng), g == KeyGrid::Cell ? within(rng) : 0.0);
                double sum = 0.0, sumSq = 0.0;
                bool bounded = true, fbmBounded = true;
                for (int i = 0; i < kN; ++i) {
                    // Wavelengths to a sixteenth of the region (many features, for the mean).
                    const double lambda = 4.0 * std::pow(2.0, static_cast<double>(i % (tier == Tier::Near ? 4 : 12)));
                    const auto f = cartographer::prepareField(params, id, lambda, kind, 0.5f);
                    const glm::dvec3& p = pts[static_cast<std::size_t>(i)];
                    const double v = cartographer::evaluate(f, 1, p);
                    bounded = bounded && std::abs(v) <= 1.0;
                    sum += v;
                    sumSq += v * v;
                    const int n = 1 + i % 6;
                    fbmBounded = fbmBounded && std::abs(cartographer::evaluate(f, n, p)) <= 2.0 * (1.0 - std::pow(0.5, n)) + 1e-6;
                    const glm::dvec3 step{small(rng), small(rng), g == KeyGrid::Cell ? small(rng) : 0.0};
                    const double d = glm::length(step) * lambda / 50.0;
                    if (d == 0.0) continue;
                    const double w = cartographer::evaluate(f, 1, p + step * (lambda / 50.0));
                    gNoiseSlope = std::max(gNoiseSlope, std::abs(w - v) * lambda / d);
                }
                CHECK(bounded && fbmBounded);
                CHECK(std::abs(sum / kN) < 0.03);
                CHECK(sumSq / kN > 0.02 && sumSq / kN < 0.5);
                // A batch: each point's bits as alone, and at every SIMD level.
                for (int octaves : {1, 5}) {
                    std::vector<float> best(kN), other(kN);
                    cartographer::evaluate(proto, octaves, pts, best);
                    bool alone = true;
                    for (int i = 0; i < kN; i += 97)
                        alone = alone && static_cast<double>(best[static_cast<std::size_t>(i)]) ==
                                             cartographer::evaluate(proto, octaves, pts[static_cast<std::size_t>(i)]);
                    CHECK(alone);
                    for (SimdLevel l : {SimdLevel::SSE2, SimdLevel::SSE41, SimdLevel::AVX2, SimdLevel::AVX512}) {
                        if (!cartographer::simdLevelAvailable(l)) continue;
                        cartographer::evaluate(proto, octaves, pts, other, l);
                        CHECK(std::memcmp(best.data(), other.data(), best.size() * sizeof(float)) == 0);
                    }
                }
                // Deterministic; another octave count differs; 2D ignores z.
                const glm::dvec3 p = proto.centre + glm::dvec3{1234.5, -987.25, 42.0};
                CHECK(cartographer::evaluate(proto, 3, p) == cartographer::evaluate(proto, 3, p));
                CHECK(cartographer::evaluate(proto, 3, p) != cartographer::evaluate(proto, 4, p));
                if (g == KeyGrid::Column)
                    CHECK(cartographer::evaluate(proto, 3, {p.x, p.y, 7.0}) == cartographer::evaluate(proto, 3, {p.x, p.y, -7000.0}));
            }
    std::printf("  noise: steepest change of one octave seen %.2f per wavelength (bounds assume %.2f)\n", gNoiseSlope,
                cartographer::kNoiseSlope);
    CHECK(gNoiseSlope <= cartographer::kNoiseSlope);
}

// Across key regions a sampled band stays continuous and bounded; a grid
// adds to each point exactly what a lone point's addBand does; keys are looked up only through the
// request's view.
void testFieldSampler() {
    for (Tier tier : {Tier::Near, Tier::Mid, Tier::Far}) {
        const terra::Band* band = nullptr;
        for (const terra::Band& b : terra::bands(Field::Landmass))
            if (b.tier == tier) band = &b;
        CHECK(band != nullptr);
        if (!band) continue;
        const int octaves = std::min(2, band->count);
        // Walk across the tier's boundary at its offset.
        const double o = static_cast<double>(cartographer::spec(tier).offset);
        const double w = cartographer::transitionWidth(tier);
        const double stepLen = w / 400.0;
        auto at = [&](int i) { return glm::dvec3{o - w + stepLen * i, 10.0, 0.0}; };
        cartographer::KeySet declared;
        for (int i = 0; i <= 800; ++i) {
            const auto bl = cartographer::blendAt(tier, KeyGrid::Column, at(i));
            for (int k = 0; k < bl.count; ++k) declared.keys.push_back(bl.terms[static_cast<std::size_t>(k)].region);
        }
        std::sort(declared.keys.begin(), declared.keys.end());
        declared.keys.erase(std::unique(declared.keys.begin(), declared.keys.end()), declared.keys.end());
        CHECK(declared.keys.size() == 2);
        cartographer::KeyCache cache;
        for (const KeyId& k : declared.keys) cache.give(k, testDeriver().derive(k));
        const cartographer::KeyView view(cache, declared);
        cartographer::FieldSampler s(view, Field::Landmass);
        // Each octave changes at most at the noise's steepest a wavelength
        // (testNoise's, with a margin), the weights at 1/band per unit.
        double slope = 0.0;
        const double bound = terra::bandAmplitude(*band, octaves);
        for (int k = 0; k < octaves; ++k)
            slope += band->amplitude * std::pow(static_cast<double>(band->gain), k) * 1.25 * gNoiseSlope / (band->top / std::pow(2.0, k));
        auto band1 = [&](const glm::dvec3& p) {
            double v = 0.0;
            s.addBand(*band, octaves, p, v);
            return v;
        };
        double prev = band1(at(0));
        bool continuous = true, bounded = true;
        for (int i = 1; i <= 800; ++i) {
            const double v = band1(at(i));
            bounded = bounded && std::abs(v) <= bound * (1.0 + 1e-6);
            continuous = continuous && std::abs(v - prev) <= stepLen * (slope + 2.0 * bound / w) + 1e-6 * bound;
            prev = v;
        }
        CHECK(bounded && continuous);
        // A grid across the boundary adds to each point exactly what a lone point's addBand does.
        std::array<std::vector<double>, 3> axes;
        for (int i = 0; i <= 800; i += 7) axes[0].push_back(at(i).x);
        for (int j = 0; j < 5; ++j) axes[1].push_back(10.0 + stepLen * 3.0 * j);
        axes[2] = {0.0};
        std::vector<double> sum(axes[0].size() * axes[1].size(), 0.5);
        s.addBand(*band, octaves, axes, sum);
        bool same = true;
        for (std::size_t j = 0; j < axes[1].size(); ++j)
            for (std::size_t i = 0; i < axes[0].size(); ++i)
                same = same && sum[i + axes[0].size() * j] == [&] {
                    double v = 0.5;
                    s.addBand(*band, octaves, {axes[0][i], axes[1][j], 0.0}, v);
                    return v;
                }();
        CHECK(same);
    }
}

// The octave table (v0.2.15 step f): each field's bands halve their
// wavelengths and meet without a gap; tiers by wavelength (near up to 32,
// mid to 256, far to 65,536, continental above); a grid samples the octaves
// of at least 4 samples a wavelength; the omitted amplitude falls to zero
// at full detail.
// Erosion's pure parts (v0.2.15 step h; owner, 2026-12-05: the defaults
// locked in): the defaults; the percentile within 5 × 10⁻⁴ of 2Φ(|v| / σ) − 1,
// rising, in [0, 1), never steeper than the bound's 2φ(0) / σ; each band's
// curve within [floor, max], its max up to the knee, its floor where its
// input is 1, the triangle wave's troughs and peaks where they belong, and
// never steeper than betweenSamples assumes.
void testErosion() {
    const terra::ErosionTuning& d = terra::kDefaultErosion;
    CHECK(d.knee == 0.1);
    CHECK(d.far.floor == 0.1 && d.far.max == 1.0);
    CHECK(d.mid.floor == 0.2 && d.mid.max == 2.0 && d.mid.rounds == 3.0);
    CHECK(d.near.floor == 0.3 && d.near.max == 3.0 && d.near.rounds == 5.0);
    const terra::ErosionTuning t = terra::defaultTuning().erosion;
    CHECK(t.knee == d.knee && t.far.floor == d.far.floor && t.near.rounds == d.near.rounds);
    CHECK(terra::erosionMax(Tier::Continental) == 1.0 && terra::erosionMax(Tier::Far) == 1.0 && terra::erosionMax(Tier::Mid) == 2.0 &&
          terra::erosionMax(Tier::Near) == 3.0);
    // The percentile, along one mix (n₁ = 0: s = n₀, r = −n₀ / 2).
    const double sigma = terra::kErosionSigma, bound = 2.0 / (sigma * std::sqrt(2.0 * std::numbers::pi));
    double worstError = 0.0, steepest = 0.0;
    bool rising = true, inRange = true;
    double prev = terra::erosionAt(0.0, 0.0).s;
    constexpr double kStep = 1e-4;
    for (int i = 1; i <= 30000; ++i) {
        const double v = i * kStep;  // to about 6.8 σ
        const double u = terra::erosionAt(v, 0.0).s, exact = std::erf(v / (sigma * std::numbers::sqrt2));
        worstError = std::max(worstError, std::abs(u - exact));
        rising = rising && u >= prev;
        inRange = inRange && u >= 0.0 && u < 1.0;
        steepest = std::max(steepest, (u - prev) / kStep);
        prev = u;
        // Symmetric in the sign, and r the other mix.
        rising = rising && terra::erosionAt(-v, 0.0).s == u && terra::erosionAt(0.0, v).r == u;
    }
    CHECK(worstError <= 5e-4 && rising && inRange && steepest <= bound);
    // The curves.
    struct Band {
        Tier tier;
        terra::ErosionBand b;
    };
    bool ranged = true, flat = true, floors = true, cycles = true, gentle = true, continental = true;
    for (const Band& band : {Band{Tier::Far, d.far}, Band{Tier::Mid, d.mid}, Band{Tier::Near, d.near}}) {
        const terra::ErosionCurve c = terra::erosionCurve(band.tier);
        const bool far = band.tier == Tier::Far;
        const double slopeBound = 1.5 * (band.b.max - band.b.floor) / (1.0 - d.knee) * (far ? 1.0 : 2.0 * band.b.rounds);
        auto at = [&](double u) { return terra::erosionGain(c, far ? terra::ErosionAt{u, 0.0} : terra::ErosionAt{0.0, u}); };
        double last = at(0.0);
        for (int i = 1; i <= 100000; ++i) {
            const double u = i / 100000.0 * 0.999999;
            const double g = at(u);
            ranged = ranged && g >= band.b.floor - 1e-12 && g <= band.b.max + 1e-12;
            gentle = gentle && std::abs(g - last) * 100000.0 / 0.999999 <= slopeBound * 1.0001;
            last = g;
        }
        // The input reaches the knee at u = knee (far), or where the
        // triangle wave's 2 · rounds · u does (just inside it, for rounding).
        flat = flat && at(0.0) == band.b.max && (far ? at(d.knee) == band.b.max : at(0.999 * d.knee / (2.0 * band.b.rounds)) == band.b.max);
        if (far) {
            floors = floors && std::abs(at(0.999999999) - band.b.floor) < 1e-6;
        } else {
            // Troughs (input 1) at (k + ½) / rounds, peaks (input 0) at k / rounds.
            for (int k = 0; k < static_cast<int>(band.b.rounds); ++k) {
                floors = floors && std::abs(at((k + 0.5) / band.b.rounds) - band.b.floor) < 1e-9;
                cycles = cycles && at(k / band.b.rounds) == band.b.max;
            }
        }
    }
    for (double u : {0.0, 0.3, 0.9}) continental = continental && terra::erosionGain(Tier::Continental, {u, u}) == 1.0;
    CHECK(ranged && flat && floors && cycles && gentle && continental);
    std::printf("  erosion: percentile within %.1e of the exact, steepest %.3f (bound %.3f); curves within range and slope\n", worstError,
                steepest, bound);
}

void testOctaves() {
    for (const Field f : terra::kFields) {
        const auto oct = terra::octaves(f);
        CHECK(!oct.empty());
        for (std::size_t i = 0; i < oct.size(); ++i) {
            CHECK(oct[i].index == i);
            if (i > 0) CHECK(oct[i].wavelength == oct[i - 1].wavelength / 2.0);
            const double l = oct[i].wavelength;
            const Tier t = l <= 32.0 ? Tier::Near : l <= 256.0 ? Tier::Mid : l <= 65536.0 ? Tier::Far : Tier::Continental;
            CHECK(oct[i].tier == t);
        }
        for (const terra::Band& b : terra::bands(f)) {
            CHECK(terra::octavesSampled(b, b.top) == 1 && terra::octavesSampled(b, b.top / 2.0) == std::min(2, b.count));
            CHECK(terra::octavesSampled(b, 1.0) == b.count && terra::octavesSampled(b, 2.0 * b.top) == 0);
            // Octaves count at erosion's max (landmass, v0.2.15 step h; per
            // octave, the larger of the curves it is interpolated between:
            // at least its band's).
            const double scale = f == Field::Landmass ? terra::erosionMax(b.tier) : 1.0;
            const double sum = [&] {
                double total = 0.0;
                for (const auto& o : oct)
                    if (o.index >= b.first && o.index < b.first + static_cast<std::uint32_t>(b.count)) total += o.amplitude;
                return total;
            }();
            if (f == Field::Landmass) CHECK(sum >= terra::bandAmplitude(b, b.count) * scale * (1.0 - 1e-12));
            else CHECK(near(terra::bandAmplitude(b, b.count) * scale, sum));
        }
        CHECK(terra::omittedAmplitude(f, 1) == 0.0);  // chunks sample every octave
        // (The erosion fields are sampled in full: nothing omitted.)
        // (landmass with the mountains, and landmass and the mountains with
        // the terraces: at least their own, the shaping's terms on top.)
        if ((f == Field::Landmass && terra::mountainsOn()) || ((f == Field::Landmass || f == Field::Mountains) && terra::terracesOn()))
            CHECK(terra::omittedAmplitude(f, std::int64_t{1} << 30) >= terra::totalAmplitude(f) * (1.0 - 1e-12));
        else CHECK(near(terra::omittedAmplitude(f, std::int64_t{1} << 30), terra::sampledInFull(f) ? 0.0 : terra::totalAmplitude(f)));
        for (std::int64_t sp = 1; sp < (std::int64_t{1} << 20); sp *= 2)
            CHECK(terra::omittedAmplitude(f, sp) <= terra::omittedAmplitude(f, 2 * sp));
    }
    // landmass: λ/32 an octave from 65,536 down to 4 (times its band's
    // erosion max, as bounds count it); above it the continental tier,
    // under that line, amplitudes falling within it; the one rise is into
    // the far tier (owner, 2026-12-05).
    // caves: 512 down to 4, amplitudes summing to 1.
    for (const auto& o : terra::octaves(Field::Landmass))
        if (o.wavelength <= 65536.0) CHECK(o.amplitude >= o.wavelength / 32.0 * terra::erosionMax(o.tier) * (1.0 - 1e-12));
        else CHECK(o.amplitude < o.wavelength / 32.0);
    CHECK(terra::octaves(Field::Landmass).back().wavelength == 4.0);
    for (std::size_t i = 1; i < terra::octaves(Field::Landmass).size(); ++i)
        if (terra::octaves(Field::Landmass)[i].tier == terra::octaves(Field::Landmass)[i - 1].tier)
            CHECK(terra::octaves(Field::Landmass)[i].amplitude < terra::octaves(Field::Landmass)[i - 1].amplitude);
    CHECK(terra::octaves(Field::Caves).front().wavelength == 512.0 && terra::octaves(Field::Caves).back().wavelength == 4.0);
    CHECK(std::abs(terra::totalAmplitude(Field::Caves) - 1.0) < 1e-5);
    // Every cave octave is sampled by some cube node: the coarsest at the
    // cube ceiling's spacing, the finest at a chunk's.
    const std::int64_t ceilingSpacing = (std::int64_t{1} << cartographer::kCubeCeilingLog2) / cartographer::kGridSamples;
    CHECK(terra::octaves(Field::Caves).front().wavelength >= terra::finestSampled(ceilingSpacing));
    CHECK(terra::omittedAmplitude(Field::Caves, 1) == 0.0);
}

void testSurfaceAndBias() {
    // The height is `landmass` itself, symmetric about sea level.
    CHECK(terra::surface(-123.5) == -123.5 && terra::surface(0.0) == terra::kSeaLevel);
    // (the mountains' trenches may go deeper than the base.)
    CHECK(terra::lowestSurface() <= terra::kSeaLevel - terra::totalAmplitude(Field::Landmass));

    // The caves only carve (v0.2.15 step g): nothing solid above the
    // surface whatever the field; below it the crust, falling to the floor.
    const double caves = terra::totalAmplitude(Field::Caves);
    const terra::BiasProfile& p = terra::biasProfile();
    CHECK(!terra::solidAt(0.0, caves) && !terra::solidAt(-0.01, caves) && !terra::solidAt(-100.0, caves));
    CHECK(terra::bias(0.01) == p.crust && terra::bias(p.crustDepth - 0.01) == p.crust);
    CHECK(terra::bias(p.fallDepth + 1.0) == p.deepFloor);
    CHECK(fires([] { (void)terra::bias(0.0); }));  // above the surface there is no bias
    // Continuous below the surface (the kinks are changes of slope).
    bool continuous = true;
    const double slope = (p.crust - p.deepFloor) / (p.fallDepth - p.crustDepth);
    for (double d = 0.01; d < p.fallDepth + 2.0; d += 0.01)
        continuous = continuous && std::abs(terra::bias(d + 0.01) - terra::bias(d)) <= 0.01 * slope + 1e-9;
    CHECK(continuous);
    // No holes through the crust for now (owner, 2026-12-05: briefly).
    CHECK(p.crust > caves);
    // Tuning is once, before the tables are used (they are by now).
    CHECK(fires([] { terra::tune(terra::defaultTuning()); }));
    // Deep down the caves cut where the field is under −floor.
    CHECK(terra::solidAt(p.fallDepth + 1.0, -p.deepFloor + 0.01) && !terra::solidAt(p.fallDepth + 1.0, -p.deepFloor - 0.01));
}

void testMaterials() {
    using terra::material;
    // Above sea level: grass, dirt, stone down from the top face.
    CHECK(material(99.5, true, 100.0, 8.0) == terra::kGrass);
    CHECK(material(97.5, true, 100.0, 8.0) == terra::kDirt);
    CHECK(material(90.5, true, 100.0, 8.0) == terra::kStone);
    // Under the sea: gravel, then stone; water above the sea floor.
    CHECK(material(-20.5, true, -20.0, 8.0) == terra::kGravel);
    CHECK(material(-30.5, true, -20.0, 8.0) == terra::kStone);
    CHECK(material(-10.5, false, -20.0, 8.0) == terra::kWater);
    CHECK(material(0.5, false, -20.0, 8.0) == cartographer::kWorldgenAir);    // above sea level
    // Under the sea floor (owner, 2026-12-05): water within the crust depth
    // (a cave's top leaking), dry below it.
    CHECK(material(-25.5, false, -20.0, 8.0) == terra::kWater);
    CHECK(material(-28.5, false, -20.0, 8.0) == cartographer::kWorldgenAir);
    CHECK(material(-1.5, false, 3.0, 8.0) == terra::kWater);  // under a beach just above sea level
    CHECK(material(150.5, false, 100.0, 8.0) == cartographer::kWorldgenAir);
    // The palette translates against the shipped blocks.
    const WorldgenTranslation t(terra::palette(), testStates());
    CHECK(t.state(terra::kGrass) == stateOf("grass"));
    CHECK(t.state(terra::kGravel) == stateOf("gravel"));
    CHECK(t.state(terra::kWater) == stateOf("static_water"));
    // Coarse water by depth band (v0.2.14 step f): shallowest first.
    CHECK(terra::waterBand(0.5) == terra::kWaterBands[0] && terra::waterBand(2.0) == terra::kWaterBands[1] &&
          terra::waterBand(13.9) == terra::kWaterBands[2] && terra::waterBand(29.0) == terra::kWaterBands[3] &&
          terra::waterBand(500.0) == terra::kWaterBands[4]);
    CHECK(t.state(terra::kWaterBands[0]) == stateOf("opaque_water_1") && t.state(terra::kWaterBands[4]) == stateOf("opaque_water_5"));
    CHECK(terra::isWater(terra::kWater) && terra::isWater(terra::kWaterBands[2]) && !terra::isWater(terra::kGravel));
}

// --- sampling (v0.2.15 step f) --------------------------------------------------

using cartographer::Grid;
using cartographer::NodeData;
using cartographer::Produce;

// A field's sample per point (the specification: each band's octaves its
// spacing samples, blended over key regions, summed coarsest first): an
// implementation independent of grids, aprons and block cutting, which
// sampling must match to the bit.
class Reference {
public:
    explicit Reference(const cartographer::KeyView& keys) : keys_(keys) {}

    float value(Field f, std::int64_t spacing, std::int64_t x, std::int64_t y, std::int64_t z = 0) {
        cartographer::FieldSampler s(keys_, f);
        const glm::dvec3 p{static_cast<double>(x), static_cast<double>(y), terra::is3D(f) ? static_cast<double>(z) : 0.0};
        // landmass: each term of its far, mid and near bands scaled by the
        // band's erosion factor, from the erosion fields at the point as a
        // grid stores them (v0.2.15 step h; in full at every spacing:
        // spacing 1).
        const terra::ErosionAt erosion = f == Field::Landmass ? terra::erosionAt(static_cast<double>(value(Field::Erosion, 1, x, y)),
                                                                                    static_cast<double>(value(Field::ErosionDetail, 1, x, y)))
                                                              : terra::ErosionAt{};
        double v = 0.0;
        if (f != Field::Landmass) {
            for (const terra::Band& b : terra::bands(f)) {
                const int n = terra::octavesSampled(b, terra::finestSampled(spacing));
                if (n == 0) continue;
                s.addBand(b, n, p, v);
            }
            return static_cast<float>(v);
        }
        // landmass: the per-octave engine, each octave blended first
        // (`mountains` and the terrace control with it).
        cartographer::FieldSampler mountains(keys_, Field::Mountains), control(keys_, Field::Terraces);
        terra::ShapeGrid state(1);
        state.setErosion(0, erosion);
        for (const terra::Step& step : terra::schedule()) {
            if (!terra::sampled(step, terra::finestSampled(spacing))) continue;
            double n = 0.0;
            (step.field == Field::Landmass ? s : step.field == Field::Mountains ? mountains : control).addOctave(step.band, step.octave, p, n);
            terra::shape(step, std::span<const double>(&n, 1), state);
        }
        v = state.f[0];
        // The mountain ranges (`ranges` and `massifs` in full).
        if (terra::mountainsOn())
            v = terra::withMountains(v, static_cast<double>(value(Field::Ranges, 1, x, y)), state.r[0], static_cast<double>(value(Field::Massifs, 1, x, y)));
        return static_cast<float>(v);
    }

private:
    const cartographer::KeyView& keys_;
};

bool sameBits(const Grid& a, const Grid& b) {
    return a.origin() == b.origin() && a.spacing() == b.spacing() && a.size() == b.size() &&
           std::memcmp(a.values().data(), b.values().data(), a.values().size() * sizeof(float)) == 0;
}
// The same node: grids to the bit, content alike. A certain child of a
// sibling set holds only its flag, so against a node made alone only the
// flags compare.
bool sameBits(const NodeData& a, const NodeData& b) {
    if (!(a.box() == b.box()) || a.certainty() != b.certainty()) return false;
    if (a.fields().empty() || b.fields().empty()) return a.certainty() != cartographer::Certainty::Mixed;
    if (a.fields().size() != b.fields().size()) return false;
    for (std::size_t i = 0; i < a.fields().size(); ++i)
        if (a.fields()[i].field != b.fields()[i].field || !sameBits(a.fields()[i].grid, b.fields()[i].grid)) return false;
    if (a.digest() != b.digest() || (a.brick() == nullptr) != (b.brick() == nullptr) || (a.top() == nullptr) != (b.top() == nullptr))
        return false;
    if (a.brick()) {
        const auto term = [](const WorldgenMaterial& m) { return cartographer::worldgenDigestTerm(m); };
        if (a.brick()->fullDigest(term) != b.brick()->fullDigest(term)) return false;
    }
    if (a.top() && !(sameBits(a.top()->top, b.top()->top) && a.top()->material == b.top()->material)) return false;
    return true;
}

// Erosion's fields sampled (v0.2.15 step h): over a 64 km square, the two
// mixes spread as kErosionSigma assumes and are uncorrelated, so the knee
// covers its share of the area; the fields read the same at every spacing
// (so the factors do); `landmass` at a spacing stays within its omitted
// amplitude of full detail (the factors' share included: the bound the
// fields sampled in full restored); and moves between samples within
// betweenSamples, the factors' change included.
void testErosionFields() {
    Cartographer c;
    std::mt19937_64 rng(2026120506);
    cartographer::KeySet all;
    auto keysAt = [&](double x, double y) {
        for (const Field f : {Field::Landmass, Field::Erosion, Field::ErosionDetail})
            for (const terra::Band& b : terra::bands(f)) {
                const auto bl = cartographer::blendAt(b.tier, KeyGrid::Column, {x, y, 0.0});
                for (int k = 0; k < bl.count; ++k) all.keys.push_back(bl.terms[static_cast<std::size_t>(k)].region);
            }
    };
    // The statistics' grid (400 apart), the bounds' random points and pairs.
    constexpr int kN = 160;
    constexpr double kStep = 400.0;
    for (int j = 0; j < kN; ++j)
        for (int i = 0; i < kN; ++i) keysAt(i * kStep, j * kStep);
    std::uniform_real_distribution<double> across(0.0, kN * kStep), turn(0.0, 6.283185307179586);
    struct Pair {
        std::int64_t spacing;
        std::array<std::int64_t, 2> a, b;
    };
    std::vector<Pair> pairs;
    for (std::int64_t spacing : {std::int64_t{1}, std::int64_t{4}, std::int64_t{16}, std::int64_t{64}, std::int64_t{256}, std::int64_t{1024}})
        for (int i = 0; i < 300; ++i) {
            const double reach = static_cast<double>(spacing) * (1.0 + 7.0 * (i % 8) / 7.0), t = turn(rng);
            const std::array<std::int64_t, 2> a{static_cast<std::int64_t>(across(rng)), static_cast<std::int64_t>(across(rng))};
            pairs.push_back({spacing, a,
                             {a[0] + static_cast<std::int64_t>(std::lround(reach * std::cos(t))),
                              a[1] + static_cast<std::int64_t>(std::lround(reach * std::sin(t)))}});
            keysAt(static_cast<double>(pairs.back().a[0]), static_cast<double>(pairs.back().a[1]));
            keysAt(static_cast<double>(pairs.back().b[0]), static_cast<double>(pairs.back().b[1]));
        }
    std::sort(all.keys.begin(), all.keys.end());
    all.keys.erase(std::unique(all.keys.begin(), all.keys.end()), all.keys.end());
    for (const KeyId& k : all.keys) c.giveKey(k, testDeriver().derive(k));
    const cartographer::KeyView view(c.keys(), all);
    Reference ref(view);
    // The mixes' statistics, and the knee's share.
    double ss = 0, s2 = 0, rs = 0, r2 = 0, sr = 0;
    int underKnee = 0, n = 0;
    const double knee = terra::kDefaultErosion.knee;
    for (int j = 0; j < kN; ++j)
        for (int i = 0; i < kN; ++i, ++n) {
            const auto x = static_cast<std::int64_t>(i * kStep), y = static_cast<std::int64_t>(j * kStep);
            const double n0 = ref.value(Field::Erosion, 1, x, y), n1 = ref.value(Field::ErosionDetail, 1, x, y);
            const double s = n0 + 0.5 * n1, r = n1 - 0.5 * n0;
            ss += s, s2 += s * s, rs += r, r2 += r * r, sr += s * r;
            underKnee += terra::erosionAt(n0, n1).s <= knee ? 1 : 0;
        }
    const double ms = ss / n, mr = rs / n;
    const double sdS = std::sqrt(s2 / n - ms * ms), sdR = std::sqrt(r2 / n - mr * mr);
    const double corr = (sr / n - ms * mr) / (sdS * sdR), share = static_cast<double>(underKnee) / n;
    // (One seed's 64 km square: 0.465 and 0.426, correlation 0.034, 8.1% under
    // the knee when written.)
    CHECK(std::abs(sdS - terra::kErosionSigma) < 0.05 && std::abs(sdR - terra::kErosionSigma) < 0.05);
    CHECK(std::abs(ms) < 0.08 && std::abs(mr) < 0.08 && std::abs(corr) < 0.1 && std::abs(share - knee) < 0.04);
    std::printf("  erosion fields: s mean %.3f sd %.3f, r mean %.3f sd %.3f (sigma %.2f), correlation %.3f; under the knee %.3f (knee %.2f)\n", ms,
                sdS, mr, sdR, terra::kErosionSigma, corr, share, knee);
    // In full at every spacing, and landmass within its omitted amplitude.
    bool same = true, lodWithin = true, pairWithin = true;
    double lodWorst = 0.0, pairWorst = 0.0;
    for (const Pair& p : pairs) {
        const auto [x, y] = p.a;
        for (const Field f : {Field::Erosion, Field::ErosionDetail}) same = same && ref.value(f, p.spacing, x, y) == ref.value(f, 1, x, y);
        const double full = ref.value(Field::Landmass, 1, x, y), coarse = ref.value(Field::Landmass, p.spacing, x, y);
        const double omitted = terra::omittedAmplitude(Field::Landmass, p.spacing) + 1e-3;
        lodWithin = lodWithin && std::abs(full - coarse) <= omitted;
        lodWorst = std::max(lodWorst, std::abs(full - coarse) / omitted);
        const double d = std::hypot(static_cast<double>(p.b[0] - p.a[0]), static_cast<double>(p.b[1] - p.a[1]));
        const double moved = std::abs(coarse - static_cast<double>(ref.value(Field::Landmass, p.spacing, p.b[0], p.b[1])));
        const double bound = terra::betweenSamples(Field::Landmass, p.spacing, d) + 1e-3;
        pairWithin = pairWithin && moved <= bound;
        pairWorst = std::max(pairWorst, moved / bound);
    }
    CHECK(same && lodWithin && pairWithin);
    std::printf("  erosion fields: the same at every spacing; %zu points within the omitted amplitude (closest %.0f%%), pairs within "
                "betweenSamples (closest %.0f%%)\n",
                pairs.size(), 100.0 * lodWorst, 100.0 * pairWorst);
}

constexpr std::uint32_t kLandmassId = terra::fieldId(Field::Landmass);
constexpr std::uint32_t kCavesId = terra::fieldId(Field::Caves);

// Every 2D sample of a node, and `samples3` of its 3D ones, against the
// reference.
void checkAgainstReference(const NodeData& n, Reference& ref, int samples3, std::mt19937_64& rng) {
    const Grid* g = n.field(kLandmassId);
    CHECK(g != nullptr);
    if (!g) return;
    bool same2 = true;
    for (int j = 0; j < g->size()[1]; ++j)
        for (int i = 0; i < g->size()[0]; ++i) {
            const auto p = g->position(i, j);
            const float want = ref.value(Field::Landmass, g->spacing(), p[0], p[1]);
            same2 = same2 && std::memcmp(&want, &g->values()[static_cast<std::size_t>(i + g->size()[0] * j)], sizeof(float)) == 0;
        }
    CHECK(same2);
    const Grid* g3 = n.field(kCavesId);
    CHECK((g3 != nullptr) == (n.box().kind == NodeKind::Cube));
    if (!g3) return;
    std::uniform_int_distribution<int> at(0, cartographer::kNodeGridSamples - 1);
    bool same3 = true;
    for (int s = 0; s < samples3; ++s) {
        // Corners and edges of the apron first, then random samples.
        const int last = cartographer::kNodeGridSamples - 1;
        const int i = s < 8 ? (s & 1) * last : at(rng), j = s < 8 ? ((s >> 1) & 1) * last : at(rng),
                  k = s < 8 ? ((s >> 2) & 1) * last : at(rng);
        const auto p = g3->position(i, j, k);
        // Sampled below the surface only (caves only carve); 0 above.
        const bool below = static_cast<double>(p[2]) < terra::surface(static_cast<double>(g->at(i, j)));
        const float want = below ? ref.value(Field::Caves, g3->spacing(), p[0], p[1], p[2]) : 0.0f;
        const float got = g3->at(i, j, k);
        same3 = same3 && std::memcmp(&want, &got, sizeof(float)) == 0;
    }
    CHECK(same3);
}

void testComposition() {
    std::mt19937_64 rng(2026112905);
    const EntryScope turn;
    // Every request below, its keys all given and declared for the reference.
    const NodeBox root0 = rootBox(0, 0), rootW = rootBox(-131072, 131072);
    const std::vector<Request> requests = {
        nodeRequest(root0),
        nodeRequest(rootW),
        nodeRequest({NodeKind::Column, {65536, 0, 0}, 16}),
        nodeRequest({NodeKind::Column, {4096, 8192, 0}, 12}),
        nodeRequest({NodeKind::Column, {-130560, 131584, 0}, 9}),  // in the other root
        nodeRequest({NodeKind::Column, {640, 1216, 0}, 6}),
        nodeRequest({NodeKind::Cube, {8192, 0, -8192}, 13}),
        nodeRequest({NodeKind::Cube, {512, 1024, -64}, 6}),
        nodeRequest({NodeKind::Cube, {-130944, 131136, 128}, 6}),  // in the other root
        // Children, and the same boxes one by one (below).
        {cartographer::Dimension::Terra, root0, Produce::Children},
        {cartographer::Dimension::Terra, {NodeKind::Column, {4096, 8192, 0}, 12}, Produce::Children},
        {cartographer::Dimension::Terra, {NodeKind::Cube, {512, 1024, -128}, 7}, Produce::Children},
        {cartographer::Dimension::Terra, {NodeKind::Cube, {1024, 0, -1024}, 10}, Produce::Children},
    };
    Cartographer c;
    cartographer::KeySet all;
    for (const Request& q : requests)
        for (const KeyId& k : cartographer::requiredKeys(q).keys) all.keys.push_back(k);
    std::sort(all.keys.begin(), all.keys.end());
    all.keys.erase(std::unique(all.keys.begin(), all.keys.end()), all.keys.end());
    for (const KeyId& k : all.keys) c.giveKey(k, testDeriver().derive(k));
    const cartographer::KeyView view(c.keys(), all);
    Reference ref(view);

    auto generate = [&](const Cartographer& cart, const Request& q) {
        auto out = cart.generate(q);
        CHECK(std::holds_alternative<cartographer::Result>(out));
        return std::get<cartographer::Result>(std::move(out));
    };
    const auto r0 = generate(c, requests[0]), rW = generate(c, requests[1]);
    const NodeData& d0 = r0.nodes()[0];
    const NodeData& dW = rW.nodes()[0];

    // The roots: every sample, on a 128² grid at 1,024 (plus the far edge and
    // the apron); one field.
    for (const NodeData* d : {&d0, &dW}) {
        const Grid* g = d->field(kLandmassId);
        CHECK(g && g->spacing() == cartographer::kRoot2DSpacing && g->size()[0] == 128 + 1 + 4 && d->fields().size() == 1);
        checkAgainstReference(*d, ref, 0, rng);
    }

    // Single nodes against the reference; a probe at a sample, at the
    // node's finest wavelength, is that sample.
    std::vector<cartographer::Result> singles;
    for (std::size_t i = 2; i <= 8; ++i) {
        singles.push_back(generate(c, requests[i]));
        const NodeData& n = singles.back().nodes()[0];
        CHECK(n.box() == requests[i].box);
        checkAgainstReference(n, ref, 300, rng);
        for (const auto& fg : n.fields())
            CHECK(fg.grid.size()[0] == cartographer::kNodeGridSamples && fg.grid.size()[1] == cartographer::kNodeGridSamples);
        if (n.box().kind == NodeKind::Column) {
            const Grid& g = *n.field(kLandmassId);
            const auto p = g.position(17, 40);
            const auto probe = c.estimateSurface(static_cast<double>(p[0]), static_cast<double>(p[1]), terra::finestSampled(g.spacing()));
            CHECK(std::holds_alternative<double>(probe) && std::get<double>(probe) == static_cast<double>(g.at(17, 40)));
        }
    }

    // Children from one shared grid against each child alone, and the reference.
    for (std::size_t i = 9; i < requests.size(); ++i) {
        const Request& q = requests[i];
        const auto kids = generate(c, q);
        const auto boxes = cartographer::outputBoxes(q);
        CHECK(kids.nodes().size() == boxes.size());
        CHECK(boxes.size() == (q.box.kind == NodeKind::Cube ? 8u : 4u));
        for (std::size_t k = 0; k < boxes.size() && k < kids.nodes().size(); ++k) {
            CHECK(kids.nodes()[k].box() == boxes[k]);
            for (const KeyId& key : cartographer::requiredKeys(nodeRequest(boxes[k])).keys) CHECK(all.contains(key));
            const auto alone = generate(c, nodeRequest(boxes[k]));
            CHECK(sameBits(kids.nodes()[k], alone.nodes()[0]));
            if (k % 3 == 0 && !kids.nodes()[k].fields().empty()) checkAgainstReference(kids.nodes()[k], ref, 60, rng);
        }
    }

    // A mask makes only some children, the same bits as unmasked (its grids
    // cover only their region); a mask past the boxes is invalid.
    {
        bool masked = false;
        for (const std::int64_t z : {-512, 0}) {
            const Request q = nodeRequest({NodeKind::Cube, {512, 1024, z}, 9});
            for (const KeyId& k : cartographer::requiredKeys(q).keys)
                if (!c.keys().find(k)) c.giveKey(k, testDeriver().derive(k));
            const auto made = generate(c, q);
            const NodeData& n = made.nodes()[0];
            if (n.certainty() != cartographer::Certainty::Mixed) continue;
            const Request whole{cartographer::Dimension::Terra, n.box(), Produce::Children};
            for (const KeyId& k : cartographer::requiredKeys(whole).keys)
                if (!c.keys().find(k)) c.giveKey(k, testDeriver().derive(k));
            Request some = whole;
            some.childMask = 0b10010110;
            const auto full = generate(c, whole), part = generate(c, some);
            CHECK(part.nodes().size() == 4);
            std::size_t k = 0;
            for (std::size_t i = 0; i < full.nodes().size(); ++i)
                if ((some.childMask >> i) & 1u) {
                    CHECK(k < part.nodes().size() && sameBits(part.nodes()[k], full.nodes()[i]));
                    ++k;
                }
            Request bad = whole;
            bad.childMask = 1u << 8;
            CHECK(cartographer::invalidRequest(bad) != nullptr);
            masked = true;
            break;
        }
        CHECK(masked);
    }

    // A cold Cartographer, keys given in reverse, requests in another order:
    // the same bits.
    Cartographer cold;
    for (auto it = all.keys.rbegin(); it != all.keys.rend(); ++it) cold.giveKey(*it, testDeriver().derive(*it));
    std::vector<std::size_t> order = {8, 5, 2, 7, 3, 6, 4};
    std::shuffle(order.begin(), order.end(), rng);
    const auto cW = generate(cold, requests[1]), c0 = generate(cold, requests[0]);
    CHECK(sameBits(cW.nodes()[0], dW) && sameBits(c0.nodes()[0], d0));
    for (std::size_t i : order) {
        const auto again = generate(cold, requests[i]);
        CHECK(sameBits(again.nodes()[0], singles[i - 2].nodes()[0]));
    }

    // Bad requests: children of a chunk; a cube above the ceiling.
    CHECK(fires([&] { (void)c.generate({cartographer::Dimension::Terra, {NodeKind::Cube, {0, 0, 0}, 6}, Produce::Children}); }));
    CHECK(fires([&] { (void)c.generate({cartographer::Dimension::Terra, {NodeKind::Cube, {0, 0, 0}, 14}, Produce::Children}); }));
}

// --- step e: bounds, heights and Bricks ----------------------------------------

using cartographer::Certainty;

struct TerrainFixture {
    Cartographer c;
    cartographer::Result root;
    const NodeData& rootData() const { return root.nodes()[0]; }
    cartographer::Result get(const Request& q) {
        giveKeys(c, q);
        auto out = c.generate(q);
        CHECK(std::holds_alternative<cartographer::Result>(out));
        return std::get<cartographer::Result>(std::move(out));
    }
};
void initFixture(TerrainFixture& f) {
    giveKeys(f.c, nodeRequest(rootBox(0, 0)));
    f.root = std::get<cartographer::Result>(f.c.generate(nodeRequest(rootBox(0, 0))));
}

bool isAirOrWater(WorldgenMaterial m) { return m == cartographer::kWorldgenAir || terra::isWater(m); }
std::uint32_t cell(int i, int j, int k) { return static_cast<std::uint32_t>(brickCellIndex(i, j, k)); }

// Acceptance 6 and 7 on stacked chunks under seeded columns: the topmost
// solid at full detail lies within the ramp and crust's reach of the column
// node's height; the crust has no hole where the surface doesn't overhang; each Brick's
// cells are its density's sign and its materials follow the top rule.
void testShapeAndBricks(TerrainFixture& f, std::mt19937_64& rng) {
    std::uniform_int_distribution<std::int64_t> chunk(0, (std::int64_t{1} << 11) - 1);
    int columnsChecked = 0, landColumns = 0, seaColumns = 0;
    for (int n = 0; n < 6; ++n) {
        const std::int64_t x = chunk(rng) * 64, y = chunk(rng) * 64;
        const auto col = f.get(nodeRequest({NodeKind::Column, {x, y, 0}, 6}));
        const NodeData& cn = col.nodes()[0];
        CHECK(cn.top() != nullptr && cn.brick() == nullptr);
        if (!cn.top()) continue;
        const Grid& heights = cn.top()->top;
        const cartographer::TerrainInputs cin{cn.box(), cn.fields()};
        // The ground's height at a sample, at the node's 1-unit spacing (the
        // top grid holds the water's top at sea: v0.2.14 step f).
        auto ground = [&](int i, int j) { return std::floor(cartographer::surfaceAt(cin, i, j) + 0.5); };
        double lo = 1e300, hi = -1e300;
        for (int j = 0; j < heights.size()[1]; ++j)
            for (int i = 0; i < heights.size()[0]; ++i) {
                lo = std::min(lo, ground(i, j));
                hi = std::max(hi, ground(i, j));
            }
        CHECK(cn.surface().low <= lo + 0.5 && cn.surface().high >= hi - 0.5);
        const std::int64_t z0 = static_cast<std::int64_t>(std::floor((lo - 24.0) / 64.0)) * 64;
        const std::int64_t z1 = static_cast<std::int64_t>(std::ceil((hi + 2.0) / 64.0)) * 64;
        CHECK((z1 - z0) / 64 <= 40);  // the toy's relief inside one chunk footprint stays modest
        std::vector<cartographer::Result> stack;
        for (std::int64_t z = z0; z < z1; z += 64) stack.push_back(f.get(nodeRequest({NodeKind::Cube, {x, y, z}, 6})));
        // Every chunk: the Brick is the density's sign, translated digests agree.
        for (const auto& r : stack) {
            const NodeData& d = r.nodes()[0];
            CHECK(d.brick() != nullptr && d.digest().has_value());
            if (!d.brick()) continue;
            const cartographer::TerrainInputs in{d.box(), d.fields()};
            bool roundTrip = true;
            for (int k = 0; k < 64; k += 3)
                for (int j = 0; j < 64; j += 5)
                    for (int i = 0; i < 64; ++i) {
                        const bool solid = cartographer::densityAt(in, i + 2, j + 2, k + 2) > 0.0;
                        roundTrip = roundTrip && solid == !isAirOrWater(d.brick()->at(cell(i, j, k)));
                    }
            CHECK(roundTrip);
            CHECK(*d.digest() == d.brick()->fullDigest([](const WorldgenMaterial& m) { return cartographer::worldgenDigestTerm(m); }));
        }
        // Columns: top, crust, materials.
        for (int j = 0; j < 64; j += 7)
            for (int i = 0; i < 64; i += 7) {
                const double h = ground(i + 2, j + 2);
                const cartographer::TerrainInputs& in = cin;
                // The full-detail column, top down.
                std::optional<double> top;
                WorldgenMaterial topMaterial{}, above{};
                bool crustWhole = true;
                for (std::size_t s = stack.size(); s-- > 0 && !top;) {
                    const NodeData& d = stack[s].nodes()[0];
                    for (int k = 63; k >= 0; --k) {
                        const WorldgenMaterial m = d.brick()->at(cell(i, j, k));
                        if (!isAirOrWater(m)) {
                            top = static_cast<double>(d.box().min.z + k + 1);
                            topMaterial = m;
                            break;
                        }
                        above = m;
                    }
                }
                for (const auto& r : stack) {
                    const NodeData& d = r.nodes()[0];
                    for (int k = 0; k < 64; ++k) {
                        const double z = static_cast<double>(d.box().min.z + k);
                        if (z >= h - 7.0 && z <= h - 2.0 && isAirOrWater(d.brick()->at(cell(i, j, k))))
                            crustWhole = false;
                    }
                }
                CHECK(top.has_value());
                if (!top) continue;
                ++columnsChecked;
                CHECK(*top >= h - 2.0 && *top <= h + 1.0);
                CHECK(crustWhole);  // no hole: nothing overhangs (v0.2.15 step f)
                const bool land = *top > terra::kSeaLevel;
                (land ? landColumns : seaColumns)++;
                // Grass or gravel follows the unrounded surface, as in
                // generation: a surface just above sea level rounds to a top
                // at sea level and still grows grass.
                const bool grassy = cartographer::surfaceAt(in, i + 2, j + 2) > terra::kSeaLevel;
                CHECK(topMaterial == (grassy ? terra::kGrass : terra::kGravel));
                if (!land) CHECK(above == terra::kWater || *top >= terra::kSeaLevel - 1.0);  // a chunk's water is plain
                // The column node's top follows the surface itself: grass on
                // land, water at sea level over the sea (v0.2.14 step f).
                const bool sea = cartographer::surfaceAt(in, i + 2, j + 2) < terra::kSeaLevel;
                const double depth = terra::kSeaLevel - cartographer::surfaceAt(in, i + 2, j + 2);
                CHECK(cn.top()->material[static_cast<std::size_t>(i + 2 + heights.size()[0] * (j + 2))] ==
                      (sea ? terra::waterBand(depth) : terra::kGrass));
                if (sea) CHECK(heights.at(i + 2, j + 2) == static_cast<float>(terra::kSeaLevel));
            }
    }
    CHECK(columnsChecked >= 500);
    std::printf("  shape: %d columns checked (%d land, %d sea)\n", columnsChecked, landColumns, seaColumns);
}

// Coarse Bricks: the top of each column holds its top material.
void testCoarseBricks(TerrainFixture& f) {
    for (int log2 : {7, 8}) {
        const std::int64_t size = std::int64_t{1} << log2;
        const auto col = f.get(nodeRequest({NodeKind::Column, {4096, 4096, 0}, log2}));
        // The surface itself (the top grid holds the water's top at sea).
        const double h = cartographer::surfaceAt({col.nodes()[0].box(), col.nodes()[0].fields()}, 34, 34);
        const std::int64_t z = static_cast<std::int64_t>(std::floor(h / static_cast<double>(size))) * size;
        Request coarse = nodeRequest({NodeKind::Cube, {4096, 4096, z}, log2});
        coarse.coarseBricks = true;
        const auto cube = f.get(coarse);
        const NodeData& d = cube.nodes()[0];
        CHECK(d.brick() != nullptr && !d.digest().has_value());  // digests are for chunk-sized leaves
        if (!d.brick()) continue;
        int tops = 0;
        bool ok = true;
        const cartographer::TerrainInputs in{d.box(), d.fields()};
        const double boxTop = static_cast<double>(d.box().min.z + size);
        for (int j = 0; j < 64; ++j)
            for (int i = 0; i < 64; ++i) {
                // Columns whose surface is in the box: above it, the box's
                // topmost solid is a cave's roof.
                if (cartographer::surfaceAt(in, i + 2, j + 2) >= boxTop) continue;
                for (int k = 62; k >= 0; --k) {
                    const WorldgenMaterial m = d.brick()->at(cell(i, j, k));
                    if (isAirOrWater(m)) continue;
                    if (isAirOrWater(d.brick()->at(cell(i, j, k + 1)))) {
                        const double topZ = static_cast<double>(d.box().min.z) + static_cast<double>((k + 1) * (size / 64));
                        ok = ok && m == (topZ > terra::kSeaLevel ? terra::kGrass : terra::kGravel);
                        ++tops;
                    }
                    break;
                }
            }
        CHECK(ok && tops > 1000);
    }
}

// Acceptance 5: what a level calls certain is so at full detail.
void testBounds(TerrainFixture& f) {
    int certain[4] = {0, 0, 0, 0};
    auto checkChild = [&](const NodeData& child) {
        ++certain[static_cast<int>(child.certainty())];
        if (child.certainty() == Certainty::Mixed) return;
        CHECK(child.fields().empty() && child.brick() == nullptr);
        // One of its chunk-sized leaves, at alternating corners.
        const std::int64_t size = std::int64_t{1} << child.box().log2Size;
        const int seen = certain[1] + certain[2] + certain[3];
        for (const std::int64_t off : {seen % 2 ? size - 64 : std::int64_t{0}}) {
            const auto leaf = f.get(nodeRequest({NodeKind::Cube, {child.box().min.x + off, child.box().min.y + off, child.box().min.z + off}, 6}));
            const NodeData& d = leaf.nodes()[0];
            bool agrees = true;
            for (std::uint32_t c = 0; c < kBrickCells; c += 7) {
                const WorldgenMaterial m = d.brick()->at(c);
                switch (child.certainty()) {
                    case Certainty::Air: agrees = agrees && m == cartographer::kWorldgenAir; break;
                    case Certainty::Water: agrees = agrees && terra::isWater(m); break;
                    case Certainty::Solid: agrees = agrees && !isAirOrWater(m); break;
                    case Certainty::Mixed: break;
                }
            }
            CHECK(agrees);
            CHECK(d.certainty() == child.certainty() || d.certainty() == Certainty::Mixed);
        }
    };
    // Over land and over sea: children of cubes from far above the surface to
    // well below it.
    struct Spot {
        std::int64_t x, y;
    };
    std::vector<Spot> spots;
    std::optional<Spot> sea;
    std::mt19937_64 rng(2026112906);
    std::uniform_int_distribution<std::int64_t> pick(0, 127);
    bool haveSea = false, haveLand = false;
    for (int tries = 0; tries < 400 && !(haveSea && haveLand && spots.size() >= 3); ++tries) {
        const Spot s{pick(rng) * 1024, pick(rng) * 1024};
        const auto col = f.get(nodeRequest({NodeKind::Column, {s.x, s.y, 0}, 10}));
        // The surface itself (the top grid holds the water's top at sea).
        const double h = cartographer::surfaceAt({col.nodes()[0].box(), col.nodes()[0].fields()}, 34, 34);
        // Deep everywhere in the node (its bounds), for the open-water check.
        if (h < -200.0 && col.nodes()[0].surface().high < -80.0 && !haveSea) {
            haveSea = true;
            sea = s;
            spots.push_back(s);
        } else if (h > 50.0 && (!haveLand || spots.size() < 2)) {
            haveLand = true;
            spots.push_back(s);
        }
    }
    CHECK(haveSea && haveLand);
    for (const Spot& s : spots) {
        const auto col = f.get(nodeRequest({NodeKind::Column, {s.x, s.y, 0}, 10}));
        const auto& b = col.nodes()[0].surface();
        for (const std::int64_t z : {std::int64_t{1024}, std::int64_t{0}, std::int64_t{-2048}}) {
            const std::int64_t zc = (static_cast<std::int64_t>(std::floor(b.high / 1024.0)) * 1024) + z;
            const std::int64_t za = zc & ~std::int64_t{1023};
            const auto kids = f.get({cartographer::Dimension::Terra, {NodeKind::Cube, {s.x, s.y, za}, 10}, Produce::Children});
            for (const NodeData& k : kids.nodes()) checkChild(k);
        }
    }
    // Over the sea floor (more than 80 units down across the column node):
    // the water's top 64 units are open water.
    if (sea) {
        const auto kids = f.get({cartographer::Dimension::Terra, {NodeKind::Cube, {sea->x, sea->y, -128}, 7}, Produce::Children});
        for (const NodeData& k : kids.nodes()) {
            checkChild(k);
            if (k.box().min.z == -64) CHECK(k.certainty() == Certainty::Water);
        }
    }
    // Far above everything: the cube ceiling's children are all air.
    const auto sky = f.get({cartographer::Dimension::Terra, {NodeKind::Cube, {0, 0, 16384}, 13}, Produce::Children});
    for (const NodeData& k : sky.nodes()) CHECK(k.certainty() == Certainty::Air);
    CHECK(certain[static_cast<int>(Certainty::Air)] > 0 && certain[static_cast<int>(Certainty::Water)] > 0);
    std::printf("  bounds: %d mixed, %d air, %d water, %d solid children\n", certain[0], certain[1], certain[2], certain[3]);
}

void testTerrain() {
    const EntryScope turn;
    std::mt19937_64 rng(2026112907);
    TerrainFixture f;
    initFixture(f);
    // The root and column nodes carry a top; cube nodes a Brick.
    CHECK(f.rootData().top() != nullptr && f.rootData().top()->top.spacing() == cartographer::kRoot2DSpacing);
    // At a root, blocks are 1,024 units: land lower than half a block rounds
    // to a top of 0, but stays land (grass) by its surface; the root holds
    // land and sea.
    {
        const NodeData& r = f.rootData();
        const cartographer::TerrainInputs in{r.box(), r.fields()};
        int land = 0, grass = 0, lowLand = 0;
        for (int j = 2; j < 130; ++j)
            for (int i = 2; i < 130; ++i) {
                const double s = cartographer::surfaceAt(in, i, j);
                const bool g = r.top()->material[static_cast<std::size_t>(i + 133 * j)] == terra::kGrass;
                land += s > terra::kSeaLevel ? 1 : 0;
                grass += g ? 1 : 0;
                CHECK(g == (s > terra::kSeaLevel));
                if (s > terra::kSeaLevel && r.top()->top.at(i, j) <= 0.0f) ++lowLand;
            }
        CHECK(land == grass && land > 0 && land < 128 * 128);
        CHECK(lowLand > 0);  // the case the rounding hid
    }
    testShapeAndBricks(f, rng);
    testCoarseBricks(f);
    testBounds(f);
    // A chunk's translated Brick has the same digest however it was reached
    // (at the surface, so the chunk is mixed and has a Brick).
    // On land (the first of a row of column nodes whose corner is), the
    // chunk holding the surface at the node's corner, and its parent.
    std::int64_t cx = 4096;
    double top = 0.0;
    for (int k = 0; k < 64; ++k, cx += 1024) {
        const auto col = f.get(nodeRequest({NodeKind::Column, {cx, 4096, 0}, 7}));
        top = static_cast<double>(col.nodes()[0].top()->top.at(2, 2));
        if (top > 5.0) break;
    }
    CHECK(top > 5.0);
    const std::int64_t zs = static_cast<std::int64_t>(std::floor(top / 64.0)) * 64;
    const auto alone = f.get(nodeRequest({NodeKind::Cube, {cx, 4096, zs}, 6}));
    const auto kids = f.get({cartographer::Dimension::Terra, {NodeKind::Cube, {cx, 4096, zs & ~std::int64_t{127}}, 7}, Produce::Children});
    const NodeData* sameBox = nullptr;
    for (const NodeData& k : kids.nodes())
        if (k.box() == alone.nodes()[0].box()) sameBox = &k;
    CHECK(sameBox && sameBox->brick());
    if (sameBox && sameBox->brick() && alone.nodes()[0].brick()) {
        const WorldgenTranslation tr(terra::palette(), testStates());
        auto a = tr.translate(alone.nodes()[0].brick()->clone());
        auto b = tr.translate(sameBox->brick()->clone());
        const auto term = [](const StateId& s) { return testStates().digestTerm(s); };
        CHECK(a->fullDigest(term) == b->fullDigest(term));
        CHECK(*sameBox->digest() == *alone.nodes()[0].digest());
    }
}

// --- step f: sampled regeneration ------------------------------------------------

void testSampledRegeneration() {
    const EntryScope turn;
    telemetry::Registry& reg = telemetry::registry();
    const auto checks = reg.find("worldgen.regeneration.checks"), mismatches = reg.find("worldgen.regeneration.mismatches");
    CHECK(checks && mismatches);
    if (!checks || !mismatches) return;
    auto total = [&](std::uint32_t i) {
        reg.mergeFrame();
        return reg.total(telemetry::CounterId{i});
    };
    Cartographer c;
#ifdef NDEBUG
    CHECK(c.regenerationInterval() == 0);  // off in release by default
#else
    CHECK(c.regenerationInterval() == cartographer::kDebugRegenerationInterval);
#endif
    c.setRegenerationInterval(1);  // every request
    const std::uint64_t checks0 = total(*checks), mismatches0 = total(*mismatches);
    (void)run(c, nodeRequest(rootBox(0, 0)));
    const std::vector<Request> requests = {
        nodeRequest({NodeKind::Column, {8192, 4096, 0}, 12}),
        nodeRequest({NodeKind::Column, {640, 1216, 0}, 6}),
        nodeRequest({NodeKind::Cube, {512, 1024, -64}, 6}),
        nodeRequest({NodeKind::Cube, {4096, 4096, 0}, 8}),
        {cartographer::Dimension::Terra, {NodeKind::Column, {4096, 8192, 0}, 12}, Produce::Children},
        {cartographer::Dimension::Terra, {NodeKind::Cube, {512, 1024, -128}, 7}, Produce::Children},
        {cartographer::Dimension::Terra, {NodeKind::Cube, {1024, 0, -512}, 9}, Produce::Children},
    };
    for (const Request& q : requests) (void)run(c, q);
    // Eight requests: one batch ran by itself, nothing left.
    CHECK(cartographer::CartographerTestAccess::pending(c) == 0);
    CHECK(total(*checks) == checks0 + 8);
    CHECK(total(*mismatches) == mismatches0);
    // A wrong fingerprint is found.
    (void)run(c, requests[1]);
    CHECK(cartographer::CartographerTestAccess::pending(c) == 1);
    cartographer::CartographerTestAccess::corruptPending(c);
#ifdef NDEBUG
    CHECK(c.checkPending() == 1);
    CHECK(total(*mismatches) == mismatches0 + 1);  // counted and logged in release
#else
    CHECK(fires([&] { (void)c.checkPending(); }));  // fatal in debug builds
#endif
    // Off: nothing recorded.
    c.setRegenerationInterval(0);
    (void)run(c, requests[0]);
    CHECK(cartographer::CartographerTestAccess::pending(c) == 0 && c.checkPending() == 0);
}

}  // namespace

void runCartographerCompositionTests() {
    testComposition();
    testErosionFields();
    testTerrain();
    testSampledRegeneration();
}

// beacon_tests --time-cartographer (Release): one request of each kind, timed
// (versions.md v0.2.11 measurements).
void timeCartographer() {
    const EntryScope turn;
    Cartographer c;
    auto timed = [&](const char* what, const Request& q) {
        giveKeys(c, q);
        const auto t0 = std::chrono::steady_clock::now();
        auto out = c.generate(q);
        const std::chrono::duration<double, std::milli> ms = std::chrono::steady_clock::now() - t0;
        auto r = std::get<cartographer::Result>(std::move(out));
        std::size_t bytes = 0;
        for (const auto& n : r.nodes()) bytes += n.bytes();
        std::printf("%-44s %9.2f ms  %8.1f KiB in %zu node(s)\n", what, ms.count(), static_cast<double>(bytes) / 1024.0,
                    r.nodes().size());
        return r;
    };
    (void)timed("root", nodeRequest(rootBox(0, 0)));
    (void)timed("column 2^16", nodeRequest({NodeKind::Column, {0, 0, 0}, 16}));
    (void)timed("column 2^10", nodeRequest({NodeKind::Column, {0, 0, 0}, 10}));
    const auto columnChunk = timed("column chunk 2^6", nodeRequest({NodeKind::Column, {0, 0, 0}, 6}));
    // The ground at the chunk's middle: cubes across it, where most of the
    // 3D is made (the caves sampled only below it, v0.2.15 step g).
    const double ground = cartographer::surfaceAt({columnChunk.nodes()[0].box(), columnChunk.nodes()[0].fields()}, 34, 34);
    auto across = [&](int log2) {  // the cube of that size holding the ground there
        return static_cast<std::int64_t>(std::floor(ground / static_cast<double>(std::int64_t{1} << log2))) << log2;
    };
    (void)timed("cube 2^13", nodeRequest({NodeKind::Cube, {0, 0, 0}, 13}));
    (void)timed("cube 2^9", nodeRequest({NodeKind::Cube, {0, 0, 0}, 9}));
    (void)timed("cube chunk 2^6", nodeRequest({NodeKind::Cube, {0, 0, 0}, 6}));
    (void)timed("children: 4 columns of 2^9", {cartographer::Dimension::Terra, {NodeKind::Column, {0, 0, 0}, 10}, Produce::Children});
    (void)timed("children: 8 cube chunks", {cartographer::Dimension::Terra, {NodeKind::Cube, {0, 0, 0}, 7}, Produce::Children});
    std::printf("across the ground at %.0f:\n", ground);
    (void)timed("cube chunk 2^6", nodeRequest({NodeKind::Cube, {0, 0, across(6)}, 6}));
    (void)timed("children: 8 cube chunks", {cartographer::Dimension::Terra, {NodeKind::Cube, {0, 0, across(7)}, 7}, Produce::Children});
}

void printTerrainBins() {
    std::printf("field      octave   wavelength   amplitude   coarsest spacing  tier\n");
    for (const Field f : terra::kFields)
        for (const auto& o : terra::octaves(f))
            std::printf("%-10s %6u %12.1f %11.4f %17.0f  %s\n", terra::fieldName(f), o.index, o.wavelength, o.amplitude,
                        o.wavelength / terra::kSamplesPerWavelength, cartographer::tierName(o.tier));
}

void runCartographerTests() {
    testBoxes();
    testEntryGuard();
    testMetrics();
    testTranslation();
    testSeedsAndKeys();
    testRegionsAndBlends();
    testRequiredKeys();
    testKeyCacheAndAudit();
    testNoise();
    testFieldSampler();
    testOctaves();
    testErosion();
    testSurfaceAndBias();
    testMaterials();
}
