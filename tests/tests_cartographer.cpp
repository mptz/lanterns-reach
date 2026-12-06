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

const cartographer::KeyDeriver& testDeriver() {
    static const cartographer::KeyDeriver d(*cartographer::WorldSeed::fromString("v0.2.11 tests"),
                                            cartographer::Dimension::Terra);
    return d;
}
// Gives the Cartographer every key the request declares, as a server would.
void giveKeys(Cartographer& c, const Request& r) {
    for (const KeyId& k : cartographer::requiredKeys(r).keys) c.giveKey(k, testDeriver().derive(k));
}
// A request that must succeed: its keys given, then generated (with the
// root's data below a root).
cartographer::Result run(Cartographer& c, const Request& r, const cartographer::NodeData* root = nullptr) {
    giveKeys(c, r);
    auto out = c.generate(r, root);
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
    const auto rootData = run(c, nodeRequest(rootBox(0, 0)));
    (void)run(c, {cartographer::Dimension::Terra, {NodeKind::Cube, {64, 0, 0}, 6}}, &rootData.nodes()[0]);
    (void)run(c, {cartographer::Dimension::Terra, {NodeKind::Column, {0, 0, 0}, 6}}, &rootData.nodes()[0]);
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

// Every point a request's chain samples, in any ancestor's grid with its
// overhang, blends only declared regions (acceptance 4's reach, checked on
// the key geometry ahead of generation).
void testRequiredKeys() {
    using cartographer::requiredKeys;
    std::mt19937_64 rng(2026112902);
    std::uniform_int_distribution<std::int64_t> where(-(std::int64_t{1} << 20), std::int64_t{1} << 20);
    std::uniform_real_distribution<double> unit01(0.0, 1.0);
    std::size_t maxColumns[3] = {0, 0, 0}, maxCells[3] = {0, 0, 0};
    for (int i = 0; i < 400; ++i) {
        const NodeKind kind = i % 2 ? NodeKind::Cube : NodeKind::Column;
        const int log2 = kind == NodeKind::Cube ? 6 + i % 8 : 6 + i % 12;
        const std::int64_t mask = ~((std::int64_t{1} << log2) - 1);
        const NodeBox box{kind, {where(rng) & mask, where(rng) & mask, kind == NodeKind::Cube ? where(rng) / 8 & mask : 0}, log2};
        CHECK(cartographer::invalidBox(box) == nullptr);
        const Request req{cartographer::Dimension::Terra, box};
        const auto set = requiredKeys(req);
        CHECK(std::is_sorted(set.keys.begin(), set.keys.end()));
        std::size_t columns[3] = {0, 0, 0}, cells[3] = {0, 0, 0};
        for (const KeyId& k : set.keys) (k.grid == KeyGrid::Column ? columns : cells)[static_cast<int>(k.tier)]++;
        for (int t = 0; t < 3; ++t) {
            maxColumns[t] = std::max(maxColumns[t], columns[t]);
            maxCells[t] = std::max(maxCells[t], cells[t]);
        }
        CHECK(columns[2] > 0 && cells[2] > 0);                      // the far tier: always (the root)
        CHECK((columns[1] > 0) == (log2 <= 13));                    // mid: once the chain reaches 2¹³
        CHECK((columns[0] > 0) == (log2 <= 10));                    // near: 2¹⁰
        CHECK((cells[0] > 0) == (log2 <= 10 && kind == NodeKind::Cube));  // 3D keys of the cube tiers
        // Points across each ancestor's grid with its overhang.
        for (int s = 0; s < 200; ++s) {
            const int alog2 = log2 + static_cast<int>(unit01(rng) * (17 - log2 + 1)) ;
            const int a = std::min(alog2, 17);
            const std::int64_t asize = std::int64_t{1} << a, amask = ~(asize - 1);
            const double over = cartographer::gridOverhang(a);
            const auto along = [&](std::int64_t lo) { return static_cast<double>(lo) - over + unit01(rng) * (static_cast<double>(asize) + 2 * over); };
            glm::dvec3 p{along(box.min.x & amask), along(box.min.y & amask), 0.0};
            for (Tier t : {Tier::Near, Tier::Mid, Tier::Far}) {
                if (a > cartographer::spec(t).topLog2 || log2 > cartographer::spec(t).topLog2) continue;
                const auto columnBlend = cartographer::blendAt(t, KeyGrid::Column, p);
                for (int k = 0; k < columnBlend.count; ++k) CHECK(set.contains(columnBlend.terms[static_cast<std::size_t>(k)].region));
                glm::dvec3 q = p;
                if (t == Tier::Far) {
                    const double h = static_cast<double>(cartographer::kRegionalHalfHeight);
                    q.z = -h - over + unit01(rng) * (2 * h + 2 * over);
                } else if (kind == NodeKind::Cube) {
                    q.z = along(box.min.z & amask);
                } else {
                    continue;  // column requests evaluate no near or mid 3D field
                }
                const auto cellBlend = cartographer::blendAt(t, KeyGrid::Cell, q);
                for (int k = 0; k < cellBlend.count; ++k) CHECK(set.contains(cellBlend.terms[static_cast<std::size_t>(k)].region));
            }
        }
    }
    // worldgen/seed-keys: at most 3×3 columns and 3×3×3 cells per tier.
    for (int t = 0; t < 3; ++t) CHECK(maxColumns[t] <= 9 && maxCells[t] <= 27);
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
        auto fourth = cart.generate(req, &r->nodes()[0]);
        CHECK(std::holds_alternative<cartographer::NeedsKeys>(fourth));
        if (auto* n = std::get_if<cartographer::NeedsKeys>(&fourth)) {
            CHECK(!n->keys.empty());
            for (const KeyId& k : n->keys) CHECK(!cart.keys().find(k) && cartographer::requiredKeys(req).contains(k));
        }
        for (const KeyId& k : cartographer::requiredKeys(req).keys) cart.giveKey(k, d.derive(k));
        CHECK(std::holds_alternative<cartographer::Result>(cart.generate(req, &r->nodes()[0])));
        // Root data is required below a root, and must be the right root's.
        CHECK(fires([&] { (void)cart.generate(req); }));
        CHECK(fires([&] { (void)cart.generate(rootReq, &r->nodes()[0]); }));
    }
}

// --- step c: the toy generator ----------------------------------------------

namespace terra = cartographer::terra;
using terra::Field;

constexpr Field kFields[] = {Field::Landmass, Field::Uplift, Field::Erosion, Field::Detail, Field::Weirdness, Field::Caves, Field::Overhang};

// FastNoise2's octaves (noise.h; v0.2.15 step e2): within [−1, 1], about
// zero mean, deterministic, a 2D octave blind to height, a point alone the
// same bits as in a batch, and every SIMD level this CPU has the same bits
// (FASTNOISE2_STRICT_FP). Their steepest change, for the sampler's check.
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
                const auto proto = cartographer::prepareOctave(params, id, 2, 64.0, kind);
                constexpr int kN = 20000;
                std::vector<glm::dvec3> pts(kN);
                for (auto& p : pts) p = proto.centre + glm::dvec3(within(rng), within(rng), g == KeyGrid::Cell ? within(rng) : 0.0);
                double sum = 0.0, sumSq = 0.0;
                bool bounded = true;
                for (int i = 0; i < kN; ++i) {
                    // Wavelengths to a sixteenth of the region (many features, for the mean).
                    const double lambda = 4.0 * std::pow(2.0, static_cast<double>(i % (tier == Tier::Near ? 4 : 12)));
                    const auto o = cartographer::prepareOctave(params, id, static_cast<std::uint32_t>(i % 5), lambda, kind);
                    const double v = cartographer::evaluate(o, pts[static_cast<std::size_t>(i)]);
                    bounded = bounded && std::abs(v) <= 1.0;
                    sum += v;
                    sumSq += v * v;
                    const glm::dvec3 step{small(rng), small(rng), g == KeyGrid::Cell ? small(rng) : 0.0};
                    const double d = glm::length(step) * lambda / 50.0;
                    if (d == 0.0) continue;
                    const double w = cartographer::evaluate(o, pts[static_cast<std::size_t>(i)] + step * (lambda / 50.0));
                    gNoiseSlope = std::max(gNoiseSlope, std::abs(w - v) * lambda / d);
                }
                CHECK(bounded);
                CHECK(std::abs(sum / kN) < 0.03);
                CHECK(sumSq / kN > 0.02 && sumSq / kN < 0.5);
                // A batch: each point's bits as alone, and at every SIMD level.
                std::vector<float> best(kN), other(kN);
                cartographer::evaluate(proto, pts, best);
                bool alone = true;
                for (int i = 0; i < kN; i += 97)
                    alone = alone && static_cast<double>(best[static_cast<std::size_t>(i)]) == cartographer::evaluate(proto, pts[static_cast<std::size_t>(i)]);
                CHECK(alone);
                for (SimdLevel l : {SimdLevel::SSE2, SimdLevel::SSE41, SimdLevel::AVX2, SimdLevel::AVX512}) {
                    if (!cartographer::simdLevelAvailable(l)) continue;
                    cartographer::evaluate(proto, pts, other, l);
                    CHECK(std::memcmp(best.data(), other.data(), best.size() * sizeof(float)) == 0);
                }
                // Deterministic; another octave differs.
                const glm::dvec3 p = proto.centre + glm::dvec3{1234.5, -987.25, 42.0};
                const auto o3 = cartographer::prepareOctave(params, id, 3, 64.0, kind);
                CHECK(cartographer::evaluate(proto, p) == cartographer::evaluate(proto, p));
                CHECK(cartographer::evaluate(proto, p) != cartographer::evaluate(o3, p));
                if (g == KeyGrid::Column)
                    CHECK(cartographer::evaluate(proto, {p.x, p.y, 7.0}) == cartographer::evaluate(proto, {p.x, p.y, -7000.0}));
            }
    std::printf("  noise: steepest change seen %.2f per wavelength\n", gNoiseSlope);
}

// Across key regions the sampled octave stays continuous and bounded, and it
// looks keys up only through the request's view.
void testFieldSampler() {
    const Request req{cartographer::Dimension::Terra, {NodeKind::Cube, {0, 0, 0}, 6}};
    cartographer::KeyCache cache;
    const auto declared = cartographer::requiredKeys(req);
    for (const KeyId& k : declared.keys) cache.give(k, testDeriver().derive(k));
    const cartographer::KeyView view(cache, declared);
    for (Tier tier : {Tier::Near, Tier::Mid, Tier::Far}) {
        const KeyGrid g = KeyGrid::Column;
        cartographer::FieldSampler s(view, 3, g);
        // Walk across the tier's first boundary inside the chunk's top ancestor.
        const double o = static_cast<double>(cartographer::spec(tier).offset);
        const double lambda = std::max(8.0, transitionWidth(tier) / 4.0);
        double prev = s.octave(tier, 0, lambda, {o - transitionWidth(tier), 10.0, 0.0});
        bool continuous = true, bounded = true;
        const double stepLen = transitionWidth(tier) / 400.0;
        for (int i = 1; i <= 800; ++i) {
            const double x = o - transitionWidth(tier) + stepLen * i;
            const double v = s.octave(tier, 0, lambda, {x, 10.0, 0.0});
            bounded = bounded && std::abs(v) <= 1.0 + 1e-12;
            // A blend of two octaves, each changing at most at the noise's
            // steepest (testNoise's, with a margin) a wavelength, with
            // weights changing at 1/band per unit.
            continuous = continuous && std::abs(v - prev) <= stepLen * (1.25 * gNoiseSlope / lambda + 2.0 / transitionWidth(tier)) + 1e-6;
            prev = v;
        }
        CHECK(bounded && continuous);
        // A grid across the boundary adds each point's octave() exactly.
        std::array<std::vector<double>, 3> axes;
        for (int i = 0; i <= 800; i += 7) axes[0].push_back(o - transitionWidth(tier) + stepLen * i);
        for (int j = 0; j < 5; ++j) axes[1].push_back(o - transitionWidth(tier) + stepLen * 190.0 * j);
        axes[2] = {0.0};
        std::vector<double> sum(axes[0].size() * axes[1].size(), 0.5);
        s.addOctave(tier, 0, lambda, 3.0, axes, sum);
        bool same = true;
        for (std::size_t j = 0; j < axes[1].size(); ++j)
            for (std::size_t i = 0; i < axes[0].size(); ++i)
                same = same && sum[i + axes[0].size() * j] == 0.5 + 3.0 * s.octave(tier, 0, lambda, {axes[0][i], axes[1][j], 0.0});
        CHECK(same);
    }
}

void testBinning() {
    // The binning on made-up wavelengths (real noise's lacunarity isn't
    // exactly 2, worldgen/noise-fields): two octaves can share a bin, and a
    // level can get none.
    CHECK(terra::binLog2For(300.0) == 13 && terra::binLog2For(260.0) == 13);  // two in 2¹³
    CHECK(terra::binLog2For(130.0) == 12 && terra::binLog2For(130.0 / 2.1) == 10);  // a 2.1 step: 2¹¹ gets none
    CHECK(terra::binLog2For(2.0) == 6 && terra::binLog2For(3.99) == 6 && terra::binLog2For(4.0) == 7);
    CHECK(terra::binLog2For(2047.0) == 15 && terra::binLog2For(2048.0) == cartographer::kRootLog2);
    CHECK(fires([] { (void)terra::binLog2For(1.9); }));
    // The toy halves its wavelengths: one octave per field per level below
    // the roots, from its coarsest bin to its finest.
    for (Field f : kFields) {
        int prevBin = -1;
        for (const auto& o : terra::octaves(f)) {
            if (o.binLog2 == cartographer::kRootLog2) continue;
            if (prevBin >= 0) CHECK(o.binLog2 == prevBin - 1);
            prevBin = o.binLog2;
        }
    }
    for (Field f : kFields) {
        const auto oct = terra::octaves(f);
        CHECK(!oct.empty());
        double prev = 1e300;
        for (const auto& o : oct) {
            CHECK(o.wavelength < prev);
            prev = o.wavelength;
            if (o.binLog2 == cartographer::kRootLog2) {
                CHECK(o.wavelength * 32.0 >= std::pow(2.0, terra::kRootFoldLog2));  // folded into the roots
            } else {
                const double spacing = std::pow(2.0, o.binLog2) / cartographer::kGridSamples;
                CHECK(spacing <= o.wavelength / 2.0);            // at least two samples per wavelength
                CHECK(2.0 * spacing > o.wavelength / 2.0);       // and the coarsest node that does
                CHECK(o.binLog2 >= cartographer::kChunkLog2);
            }
            // Its tier's keys are the ones requiredKeys gives a chain through its bin.
            CHECK(o.tier == terra::tierFor(o.binLog2));
            CHECK(o.binLog2 <= cartographer::spec(o.tier).topLog2);
            if (o.tier != Tier::Near) CHECK(o.binLog2 > cartographer::spec(static_cast<Tier>(static_cast<int>(o.tier) - 1)).topLog2);
        }
        // Remaining amplitude: the total above every bin, zero below full detail.
        CHECK(near(terra::remainingAmplitude(f, cartographer::kRootLog2 + 1), terra::totalAmplitude(f)));
        CHECK(terra::remainingAmplitude(f, cartographer::kChunkLog2) == 0.0);
        for (int b = cartographer::kChunkLog2; b <= cartographer::kRootLog2; ++b)
            CHECK(terra::remainingAmplitude(f, b) <= terra::remainingAmplitude(f, b + 1));
        if (f != Field::Detail) CHECK(near(terra::totalAmplitude(f), 1.0));
    }
    // 3D noise ends below the cube ceiling; the regional field folds into the roots.
    for (const auto& o : terra::octaves(Field::Caves)) CHECK(o.binLog2 <= cartographer::kCubeCeilingLog2);
    for (const auto& o : terra::octaves(Field::Weirdness)) CHECK(o.binLog2 == cartographer::kRootLog2);
    // `overhang` folds into the roots too: exact below them by interpolation.
    for (const auto& o : terra::octaves(Field::Overhang)) CHECK(o.binLog2 == cartographer::kRootLog2);
    CHECK(terra::octaves(Field::Overhang).back().wavelength == 2048.0);
    CHECK(terra::remainingAmplitude(Field::Overhang, cartographer::kRootLog2 - 1) == 0.0);
    // `surface` reaches block scale: its finest octave is binned to chunks.
    CHECK(terra::octaves(Field::Detail).back().binLog2 == cartographer::kChunkLog2);
    CHECK(terra::octaves(Field::Detail).back().wavelength == 2.0);
    CHECK(terra::octaves(Field::Caves).back().wavelength == 4.0);
    // Amplitudes are surface-like for the detail octaves (A = λ/8).
    for (const auto& o : terra::octaves(Field::Detail)) CHECK(near(o.amplitude, o.wavelength / 8.0));
}

void testSurfaceAndBias() {
    // The coast: sea level near landmass 0, rising with landmass.
    CHECK(std::abs(terra::surfaceBase(0.0, 1.0, 0.0)) < 5.0);
    double prev = -1e9;
    bool rising = true;
    for (double l = -1.0; l <= 1.0; l += 0.01) {
        const double h = terra::surfaceBase(l, 1.0, 0.0);  // no mountains (|uplift| = 1)
        rising = rising && h >= prev;
        prev = h;
    }
    CHECK(rising);
    CHECK(terra::surfaceBase(-0.8, 0.0, -1.0) < -300.0);                       // no mountains at sea
    CHECK(terra::surfaceBase(0.6, 0.0, -1.0) > 1500.0);                        // a full ridge
    CHECK(terra::surfaceBase(0.6, 0.0, 1.0) < terra::surfaceBase(0.6, 0.0, -1.0));  // erosion damps it
    // The slope bounds hold (sampled).
    std::mt19937_64 rng(2026112904);
    std::uniform_real_distribution<double> u(-1.2, 1.2);
    bool slopes = true;
    for (int i = 0; i < 20000; ++i) {
        const double l = u(rng), up = u(rng), e = u(rng), dl = u(rng) * 1e-3, du = u(rng) * 1e-3, de = u(rng) * 1e-3;
        const double change = std::abs(terra::surfaceBase(l + dl, up + du, e + de) - terra::surfaceBase(l, up, e));
        slopes = slopes && change <= terra::kBaseSlopeLandmass * std::abs(dl) + terra::kBaseSlopeUplift * std::abs(du) +
                                          terra::kBaseSlopeErosion * std::abs(de) + 1e-9;
    }
    CHECK(slopes);

    // The bias: zero at the surface, the cap above the ramp, the crust below.
    const double caves = terra::totalAmplitude(Field::Caves);
    for (double s : {0.0, 0.5, 1.0}) {
        const auto p = terra::biasProfile(s);
        CHECK(terra::bias(0.0, p) == 0.0);
        CHECK(terra::bias(-p.ramp - 0.01, p) == p.cap);
        CHECK(terra::bias(1.0, p) == p.crust && terra::bias(p.crustDepth - 0.01, p) == p.crust);
        CHECK(terra::bias(p.fallDepth + 1.0, p) == p.deepFloor);
        CHECK(p.cap < -caves);  // no solid above the ramp, anywhere
        // Continuous: no jump anywhere (the kink is a change of slope).
        bool continuous = true;
        for (double d = -p.ramp - 2.0; d < p.fallDepth + 2.0; d += 0.01)
            continuous = continuous && std::abs(terra::bias(d + 0.01, p) - terra::bias(d, p)) <= 0.01 * std::max(p.crust, -p.cap / p.ramp) + 1e-9;
        CHECK(continuous);
    }
    // No holes through the crust where the surface doesn't overhang; cave
    // mouths possible where it fully does.
    CHECK(terra::biasProfile(0.0).crust > caves);
    CHECK(terra::biasProfile(1.0).crust < caves);
    CHECK(terra::biasProfile(1.0).ramp > 10.0 * terra::biasProfile(0.0).ramp);
    CHECK(terra::overhangShare(0.0) == 0.0 && terra::overhangShare(1.0) == 1.0 && terra::overhangShare(0.5) > 0.0);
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

// --- step d: composition -------------------------------------------------------

using cartographer::Grid;
using cartographer::NodeData;
using cartographer::Produce;

// The recursion evaluated per point from the root (world/octave-pyramid's
// definition), memoized: an implementation independent of grids, aprons
// and block cutting, which composition must match to the bit.
class Reference {
public:
    explicit Reference(const cartographer::KeyView& keys) : keys_(keys) {}

    // A 2D field at level 2^log2 (17: the root's own grid, spacing 1,024).
    float value2(std::uint32_t f, int log2, std::int64_t x, std::int64_t y) {
        const auto key = std::make_tuple(f, log2, x, y, std::int64_t{0});
        if (auto it = memo_.find(key); it != memo_.end()) return it->second;
        double v = 0.0;
        if (log2 < cartographer::kRootLog2) {
            const std::int64_t s = spacing(log2), ps = spacing(log2 + 1);
            const auto tx = terms(x, s, ps), ty = terms(y, s, ps);
            double sy = 0.0;
            for (const auto& [py, wy] : ty) {
                double sx = 0.0;
                for (const auto& [px, wx] : tx) sx += wx * static_cast<double>(value2(f, log2 + 1, px, py));
                sy += wy * sx;
            }
            v = 0.0;
            v += 1.0 * sy;  // the z pass of a 2D grid: one term
        }
        v = addOctaves(f, log2, v, {static_cast<double>(x), static_cast<double>(y), 0.0});
        return memo_[key] = static_cast<float>(v);
    }

    // The 3D noise at level 2^log2, from the cube ceiling down.
    float value3(std::uint32_t f, int log2, std::int64_t x, std::int64_t y, std::int64_t z) {
        const auto key = std::make_tuple(f, log2, x, y, z);
        if (auto it = memo_.find(key); it != memo_.end()) return it->second;
        double v = 0.0;
        if (log2 < cartographer::k3DChainTopLog2) {
            const std::int64_t s = spacing(log2), ps = spacing(log2 + 1);
            const auto tx = terms(x, s, ps), ty = terms(y, s, ps), tz = terms(z, s, ps);
            double sz = 0.0;
            for (const auto& [pz, wz] : tz) {
                double sy = 0.0;
                for (const auto& [py, wy] : ty) {
                    double sx = 0.0;
                    for (const auto& [px, wx] : tx) sx += wx * static_cast<double>(value3(f, log2 + 1, px, py, pz));
                    sy += wy * sx;
                }
                sz += wz * sy;
            }
            v = sz;
        }
        v = addOctaves(f, log2, v, {static_cast<double>(x), static_cast<double>(y), static_cast<double>(z)});
        return memo_[key] = static_cast<float>(v);
    }

private:
    static std::int64_t spacing(int log2) {
        if (log2 == cartographer::kRootLog2) return cartographer::kRoot2DSpacing;
        return (std::int64_t{1} << log2) / cartographer::kGridSamples;
    }
    // A coordinate's parent samples: itself, or the four around a midpoint.
    static std::vector<std::pair<std::int64_t, double>> terms(std::int64_t x, std::int64_t s, std::int64_t ps) {
        if (x % ps == 0) return {{x, 1.0}};
        CHECK(ps == 2 * s);
        const std::int64_t base = x - s;  // the parent sample below
        return {{base - ps, -1.0 / 16.0}, {base, 9.0 / 16.0}, {base + ps, 9.0 / 16.0}, {base + 2 * ps, -1.0 / 16.0}};
    }
    double addOctaves(std::uint32_t f, int log2, double v, const glm::dvec3& p) {
        const auto field = static_cast<Field>(f);
        cartographer::FieldSampler s(keys_, f, terra::grid(field));
        for (const auto& o : terra::octaves(field))
            if (o.binLog2 == log2) v += o.amplitude * s.octave(o.tier, o.index, o.wavelength, p);
        return v;
    }

    const cartographer::KeyView& keys_;
    std::map<std::tuple<std::uint32_t, int, std::int64_t, std::int64_t, std::int64_t>, float> memo_;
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

constexpr std::uint32_t k2D[] = {terra::fieldId(Field::Landmass), terra::fieldId(Field::Uplift),
                                 terra::fieldId(Field::Erosion), terra::fieldId(Field::Detail),
                                 terra::fieldId(Field::Overhang)};
constexpr std::uint32_t kCavesId = terra::fieldId(Field::Caves);

// Every 2D sample of a node, and `samples3` of its 3D ones (all if negative),
// against the reference.
void checkAgainstReference(const NodeData& n, Reference& ref, int samples3, std::mt19937_64& rng) {
    const int log2 = n.box().log2Size;
    bool same2 = true;
    int checked2 = 0;
    for (std::uint32_t f : k2D) {
        const Grid* g = n.field(f);
        CHECK(g != nullptr);
        if (!g) continue;
        for (int j = 0; j < g->size()[1]; ++j)
            for (int i = 0; i < g->size()[0]; ++i) {
                const auto p = g->position(i, j);
                const float want = ref.value2(f, log2, p[0], p[1]);
                same2 = same2 && std::memcmp(&want, &g->values()[static_cast<std::size_t>(i + g->size()[0] * j)], sizeof(float)) == 0;
                ++checked2;
            }
    }
    CHECK(same2 && checked2 > 0);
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
        const float want = ref.value3(kCavesId, log2, p[0], p[1], p[2]);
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

    auto generate = [&](const Cartographer& cart, const Request& q, const NodeData* root) {
        auto out = cart.generate(q, root);
        CHECK(std::holds_alternative<cartographer::Result>(out));
        return std::get<cartographer::Result>(std::move(out));
    };
    const auto r0 = generate(c, requests[0], nullptr), rW = generate(c, requests[1], nullptr);
    const NodeData& d0 = r0.nodes()[0];
    const NodeData& dW = rW.nodes()[0];
    auto rootFor = [&](const NodeBox& b) -> const NodeData& { return b.min.x < 0 ? dW : d0; };

    // The roots: every 2D sample; the regional 3D field's grid shape.
    for (const NodeData* d : {&d0, &dW}) {
        for (std::uint32_t f : k2D) {
            const Grid* g = d->field(f);
            CHECK(g && g->spacing() == cartographer::kRoot2DSpacing && g->size()[0] == 128 + 1 + 4);
            bool same = true;
            for (int j = 0; g && j < g->size()[1]; ++j)
                for (int i = 0; i < g->size()[0]; ++i) {
                    const auto p = g->position(i, j);
                    const float want = ref.value2(f, cartographer::kRootLog2, p[0], p[1]);
                    same = same && std::memcmp(&want, &g->values()[static_cast<std::size_t>(i + g->size()[0] * j)], 4) == 0;
                }
            CHECK(same);
        }
        const Grid* w = d->field(terra::fieldId(Field::Weirdness));
        CHECK(w && w->spacing() == cartographer::kRootRegionalSpacing && w->size() == (std::array<int, 3>{37, 37, 37}));
        CHECK(w && w->origin()[2] == -cartographer::kRegionalHalfHeight - 2 * cartographer::kRootRegionalSpacing);
    }

    // Single nodes against the reference.
    std::vector<cartographer::Result> singles;
    for (std::size_t i = 2; i <= 8; ++i) {
        singles.push_back(generate(c, requests[i], &rootFor(requests[i].box)));
        const NodeData& n = singles.back().nodes()[0];
        CHECK(n.box() == requests[i].box);
        checkAgainstReference(n, ref, 300, rng);
        for (const auto& fg : n.fields())
            CHECK(fg.grid.size()[0] == cartographer::kNodeGridSamples && fg.grid.size()[1] == cartographer::kNodeGridSamples);
    }

    // Children from one shared grid against each child alone, and the reference.
    for (std::size_t i = 9; i < requests.size(); ++i) {
        const Request& q = requests[i];
        const NodeData& root = rootFor(q.box);
        const auto kids = generate(c, q, &root);
        const auto boxes = cartographer::outputBoxes(q);
        CHECK(kids.nodes().size() == boxes.size());
        CHECK(boxes.size() == (q.box.kind == NodeKind::Cube ? 8u : 4u));
        for (std::size_t k = 0; k < boxes.size() && k < kids.nodes().size(); ++k) {
            CHECK(kids.nodes()[k].box() == boxes[k]);
            for (const KeyId& key : cartographer::requiredKeys(nodeRequest(boxes[k])).keys) CHECK(all.contains(key));
            const auto alone = generate(c, nodeRequest(boxes[k]), &root);
            CHECK(sameBits(kids.nodes()[k], alone.nodes()[0]));
            if (k % 3 == 0 && !kids.nodes()[k].fields().empty()) checkAgainstReference(kids.nodes()[k], ref, 60, rng);
        }
    }

    // Children made from the node's own data (reused, not recomputed from
    // the root): the same bits.
    {
        const NodeBox parent{NodeKind::Column, {4096, 8192, 0}, 12};
        const auto self = generate(c, nodeRequest(parent), &d0);
        const Request kidsReq{cartographer::Dimension::Terra, parent, Produce::Children};
        const auto fromRoot = generate(c, kidsReq, &d0);
        auto out = c.generate(kidsReq, &d0, &self.nodes()[0]);
        CHECK(std::holds_alternative<cartographer::Result>(out));
        if (auto* fromSelf = std::get_if<cartographer::Result>(&out)) {
            CHECK(fromSelf->nodes().size() == fromRoot.nodes().size());
            for (std::size_t k = 0; k < fromRoot.nodes().size() && k < fromSelf->nodes().size(); ++k)
                CHECK(sameBits(fromSelf->nodes()[k], fromRoot.nodes()[k]));
        }
        // Another node's data, or a Node request with it, is fatal.
        CHECK(fires([&] { (void)c.generate({cartographer::Dimension::Terra, {NodeKind::Column, {0, 8192, 0}, 12}, Produce::Children}, &d0, &self.nodes()[0]); }));
        CHECK(fires([&] { (void)c.generate(nodeRequest(parent), &d0, &self.nodes()[0]); }));
    }

    // Two cubes stacked where the ground passes.
    {
        std::vector<cartographer::Result> made;
        for (const std::int64_t z : {-512, 0}) {
            const Request q = nodeRequest({NodeKind::Cube, {512, 1024, z}, 9});
            for (const KeyId& k : cartographer::requiredKeys(q).keys)
                if (!c.keys().find(k)) c.giveKey(k, testDeriver().derive(k));
            made.push_back(generate(c, q, &d0));
        }
        const std::array<const NodeData*, 2> stackNodes{&made[0].nodes()[0], &made[1].nodes()[0]};
        // A cube node's children from its own data (its density grid
        // reused, not the chain from the cube ceiling), two levels down: the
        // same bits as from the root.
        int reused = 0;
        for (const NodeData* np : stackNodes) {
            const NodeData& n = *np;
            if (n.fields().empty()) continue;  // certain: no data, never split
            const NodeData* self = &n;
            std::optional<cartographer::Result> held;
            for (int depth = 0; depth < 2 && self; ++depth) {
                const Request kidsReq{cartographer::Dimension::Terra, self->box(), Produce::Children};
                for (const KeyId& k : cartographer::requiredKeys(kidsReq).keys)
                    if (!c.keys().find(k)) c.giveKey(k, testDeriver().derive(k));
                const auto fromRoot = generate(c, kidsReq, &d0);
                auto out = c.generate(kidsReq, &d0, self);
                CHECK(std::holds_alternative<cartographer::Result>(out));
                auto* fromSelf = std::get_if<cartographer::Result>(&out);
                if (!fromSelf) break;
                CHECK(fromSelf->nodes().size() == fromRoot.nodes().size());
                for (std::size_t k = 0; k < fromRoot.nodes().size() && k < fromSelf->nodes().size(); ++k)
                    CHECK(sameBits(fromSelf->nodes()[k], fromRoot.nodes()[k]));
                ++reused;
                held.emplace(std::move(*fromSelf));
                self = nullptr;
                for (const NodeData& kid : held->nodes())
                    if (!kid.fields().empty()) {
                        self = &kid;
                        break;
                    }
            }
        }
        CHECK(reused >= 2);
        // A mask makes only some children, the same bits as unmasked (its
        // grids cover only their region); a mask past the boxes is invalid.
        for (const NodeData* np : stackNodes) {
            const NodeData& n = *np;
            if (n.fields().empty()) continue;
            const Request whole{cartographer::Dimension::Terra, n.box(), Produce::Children};
            Request some = whole;
            some.childMask = 0b10010110;
            const auto full = generate(c, whole, &d0), part = generate(c, some, &d0);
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
            break;
        }
    }

    // A cold Cartographer, keys given in reverse, requests in another order:
    // the same bits.
    Cartographer cold;
    for (auto it = all.keys.rbegin(); it != all.keys.rend(); ++it) cold.giveKey(*it, testDeriver().derive(*it));
    std::vector<std::size_t> order = {8, 5, 2, 7, 3, 6, 4};
    std::shuffle(order.begin(), order.end(), rng);
    const auto cW = generate(cold, requests[1], nullptr), c0 = generate(cold, requests[0], nullptr);
    CHECK(sameBits(cW.nodes()[0], dW) && sameBits(c0.nodes()[0], d0));
    for (std::size_t i : order) {
        const auto again = generate(cold, requests[i], requests[i].box.min.x < 0 ? &cW.nodes()[0] : &c0.nodes()[0]);
        CHECK(sameBits(again.nodes()[0], singles[i - 2].nodes()[0]));
    }

    // Bad requests: another root's data; children of a chunk; a cube above
    // the ceiling.
    CHECK(fires([&] { (void)c.generate(requests[2], &dW); }));
    CHECK(fires([&] { (void)c.generate({cartographer::Dimension::Terra, {NodeKind::Cube, {0, 0, 0}, 6}, Produce::Children}, &d0); }));
    CHECK(fires([&] { (void)c.generate({cartographer::Dimension::Terra, {NodeKind::Cube, {0, 0, 0}, 14}, Produce::Children}, &d0); }));
}

// --- step e: bounds, heights and Bricks ----------------------------------------

using cartographer::Certainty;

struct TerrainFixture {
    Cartographer c;
    cartographer::Result root;
    const NodeData& rootData() const { return root.nodes()[0]; }
    cartographer::Result get(const Request& q) {
        giveKeys(c, q);
        auto out = c.generate(q, &rootData());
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
    int columnsChecked = 0, overhangColumns = 0, landColumns = 0, seaColumns = 0;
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
        const double ramp = cn.surface().ramp;
        CHECK(cn.surface().low <= lo + 0.5 && cn.surface().high >= hi - 0.5);
        const std::int64_t z0 = static_cast<std::int64_t>(std::floor((lo - 24.0) / 64.0)) * 64;
        const std::int64_t z1 = static_cast<std::int64_t>(std::ceil((hi + ramp + 2.0) / 64.0)) * 64;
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
                const bool overhangs = cartographer::overhangShareAt(in, i + 2, j + 2) > 0.0;
                overhangColumns += overhangs ? 1 : 0;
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
                CHECK(*top >= h - 2.0 && *top <= h + ramp + 1.0);
                if (!overhangs) CHECK(crustWhole);  // no hole where the surface doesn't overhang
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
    std::printf("  shape: %d columns checked (%d land, %d sea, %d overhanging)\n", columnsChecked, landColumns, seaColumns,
                overhangColumns);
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
    // to a top of 0, but stays land (grass) by its surface, and about half
    // the root is land (landmass above the coast's 0.025).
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
        CHECK(land == grass && land > 128 * 128 * 3 / 10 && land < 128 * 128 * 7 / 10);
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
    const auto root = run(c, nodeRequest(rootBox(0, 0)));
    const NodeData* rd = &root.nodes()[0];
    const std::vector<Request> requests = {
        nodeRequest({NodeKind::Column, {8192, 4096, 0}, 12}),
        nodeRequest({NodeKind::Column, {640, 1216, 0}, 6}),
        nodeRequest({NodeKind::Cube, {512, 1024, -64}, 6}),
        nodeRequest({NodeKind::Cube, {4096, 4096, 0}, 8}),
        {cartographer::Dimension::Terra, {NodeKind::Column, {4096, 8192, 0}, 12}, Produce::Children},
        {cartographer::Dimension::Terra, {NodeKind::Cube, {512, 1024, -128}, 7}, Produce::Children},
        {cartographer::Dimension::Terra, {NodeKind::Cube, {1024, 0, -512}, 9}, Produce::Children},
    };
    for (const Request& q : requests) (void)run(c, q, rd);
    // Eight requests: one batch ran by itself, nothing left.
    CHECK(cartographer::CartographerTestAccess::pending(c) == 0);
    CHECK(total(*checks) == checks0 + 8);
    CHECK(total(*mismatches) == mismatches0);
    // A wrong fingerprint is found.
    (void)run(c, requests[1], rd);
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
    (void)run(c, requests[0], rd);
    CHECK(cartographer::CartographerTestAccess::pending(c) == 0 && c.checkPending() == 0);
}

}  // namespace

void runCartographerCompositionTests() {
    testComposition();
    testTerrain();
    testSampledRegeneration();
}

// beacon_tests --time-cartographer (Release): one request of each kind, timed
// (versions.md v0.2.11 measurements).
void timeCartographer() {
    const EntryScope turn;
    Cartographer c;
    auto timed = [&](const char* what, const Request& q, const NodeData* root) {
        giveKeys(c, q);
        const auto t0 = std::chrono::steady_clock::now();
        auto out = c.generate(q, root);
        const std::chrono::duration<double, std::milli> ms = std::chrono::steady_clock::now() - t0;
        auto r = std::get<cartographer::Result>(std::move(out));
        std::size_t bytes = 0;
        for (const auto& n : r.nodes()) bytes += n.bytes();
        std::printf("%-44s %9.2f ms  %8.1f KiB in %zu node(s)\n", what, ms.count(), static_cast<double>(bytes) / 1024.0,
                    r.nodes().size());
        return r;
    };
    const auto root = timed("root (2D fields, regional 3D)", nodeRequest(rootBox(0, 0)), nullptr);
    const NodeData* rd = &root.nodes()[0];
    (void)timed("column 2^16 (chain of 1)", nodeRequest({NodeKind::Column, {0, 0, 0}, 16}), rd);
    (void)timed("column 2^10 (chain of 7)", nodeRequest({NodeKind::Column, {0, 0, 0}, 10}), rd);
    (void)timed("column chunk 2^6 (chain of 11)", nodeRequest({NodeKind::Column, {0, 0, 0}, 6}), rd);
    (void)timed("cube 2^13 (3D chain of 1)", nodeRequest({NodeKind::Cube, {0, 0, 0}, 13}), rd);
    (void)timed("cube 2^9 (3D chain of 5)", nodeRequest({NodeKind::Cube, {0, 0, 0}, 9}), rd);
    (void)timed("cube chunk 2^6 (3D chain of 8)", nodeRequest({NodeKind::Cube, {0, 0, 0}, 6}), rd);
    (void)timed("children: 4 columns of 2^9", {cartographer::Dimension::Terra, {NodeKind::Column, {0, 0, 0}, 10}, Produce::Children}, rd);
    (void)timed("children: 8 cube chunks", {cartographer::Dimension::Terra, {NodeKind::Cube, {0, 0, 0}, 7}, Produce::Children}, rd);
}

void printTerrainBins() {
    std::printf("field      octave   wavelength   amplitude   bin (node size)  tier\n");
    for (Field f : kFields)
        for (const auto& o : terra::octaves(f))
            std::printf("%-10s %6u %12.1f %11.4f %16lld  %s\n", terra::fieldName(f), o.index, o.wavelength, o.amplitude,
                        static_cast<long long>(std::int64_t{1} << o.binLog2), cartographer::tierName(o.tier));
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
    testBinning();
    testSurfaceAndBias();
    testMaterials();
}
