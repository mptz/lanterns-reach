// Tests: the Cartographer (versions.md v0.2.11): its boundary (step a: node
// boxes, the entry guard, the request metrics, the worldgen palette's
// translation into the World's states) and its keys (step b: the world seed,
// stub keys, regions and blends, requiredKeys, the key cache and the audit).
// Registered through beacon_tests.cpp.

#include <cmath>
#include <cstdio>
#include <numbers>
#include <random>
#include <set>
#include <type_traits>
#include <variant>

#include "cartographer/cartographer.h"
#include "cartographer/terra_toy.h"
#include "cartographer/toy_noise.h"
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
// A request that must succeed: its keys given, then generated.
cartographer::Result run(Cartographer& c, const Request& r) {
    giveKeys(c, r);
    auto out = c.generate(r);
    CHECK(std::holds_alternative<cartographer::Result>(out));
    return std::get<cartographer::Result>(std::move(out));
}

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
    const Request chunk{cartographer::Dimension::Terra, {NodeKind::Cube, {0, 0, 0}, 6}};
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
    (void)run(c, {cartographer::Dimension::Terra, {NodeKind::Cube, {64, 0, 0}, 6}});
    (void)run(c, {cartographer::Dimension::Terra, {NodeKind::Column, {0, 0, 0}, 6}});
    (void)run(c, {cartographer::Dimension::Terra, {NodeKind::Column, {0, 0, 0}, 17}});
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
    // BLAKE3 of the empty string (the reference test vector).
    const WorldSeed empty = *WorldSeed::fromString("");
    static constexpr std::uint8_t kEmpty[4] = {0xaf, 0x13, 0x49, 0xb9};
    CHECK(std::equal(kEmpty, kEmpty + 4, empty.bytes.begin()));
    CHECK(WorldSeed::fromString("lantern")->bytes == WorldSeed::fromString("lantern")->bytes);
    CHECK(WorldSeed::fromString("lantern")->bytes != WorldSeed::fromString("Lantern")->bytes);
    CHECK(!WorldSeed::fromString("caf\xc3\xa9"));  // not ASCII: rejected until normalisation is decided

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
            const double over = cartographer::kGridOverhangSamples * static_cast<double>(asize) / cartographer::kGridSamples;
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
    const Request req{cartographer::Dimension::Terra, {NodeKind::Cube, {-128, 64, -64}, 6}};
    const auto need = cartographer::requiredKeys(req);
    auto first = cart.generate(req);
    CHECK(std::holds_alternative<cartographer::NeedsKeys>(first));
    if (auto* n = std::get_if<cartographer::NeedsKeys>(&first)) CHECK(n->keys == need.keys);
    for (std::size_t i = 0; i < need.keys.size(); i += 2) cart.giveKey(need.keys[i], d.derive(need.keys[i]));
    auto second = cart.generate(req);
    CHECK(std::holds_alternative<cartographer::NeedsKeys>(second));
    if (auto* n = std::get_if<cartographer::NeedsKeys>(&second)) {
        CHECK(n->keys.size() == need.keys.size() / 2);
        for (const KeyId& k : n->keys) CHECK(!cart.keys().find(k));
    }
    for (const KeyId& k : need.keys) cart.giveKey(k, d.derive(k));
    auto third = cart.generate(req);
    CHECK(std::holds_alternative<cartographer::Result>(third));
    if (auto* r = std::get_if<cartographer::Result>(&third)) CHECK(r->request == req);
}

// --- step c: the toy generator ----------------------------------------------

namespace terra = cartographer::terra;
using terra::Field;

constexpr Field kFields[] = {Field::Landmass, Field::Uplift, Field::Erosion, Field::Detail, Field::Weirdness, Field::Caves};

void testToyNoise() {
    const auto key = testDeriver().derive({Tier::Far, KeyGrid::Column, 0, 0, 0});
    std::mt19937_64 rng(2026112903);
    std::uniform_real_distribution<double> coord(-1e6, 1e6), small(-1.0, 1.0);
    for (KeyGrid g : {KeyGrid::Column, KeyGrid::Cell}) {
        const auto params = cartographer::fieldParams(key, 7, g);
        double sum = 0.0, sumSq = 0.0;
        bool bounded = true, lipschitz = true;
        constexpr int kN = 20000;
        for (int i = 0; i < kN; ++i) {
            const double lambda = 4.0 * std::pow(2.0, static_cast<double>(i % 12));
            const glm::dvec3 p{coord(rng), coord(rng), coord(rng)};
            const double v = cartographer::toyOctave(params, static_cast<std::uint32_t>(i % 5), lambda, g, p);
            bounded = bounded && std::abs(v) <= 1.0 + 1e-12;
            sum += v;
            sumSq += v * v;
            // Changes no faster than its wavelength allows.
            const glm::dvec3 step{small(rng), small(rng), g == KeyGrid::Cell ? small(rng) : 0.0};
            const double d = glm::length(step) * lambda / 50.0;
            const glm::dvec3 q = p + step * (lambda / 50.0);
            const double w = cartographer::toyOctave(params, static_cast<std::uint32_t>(i % 5), lambda, g, q);
            lipschitz = lipschitz && std::abs(w - v) <= 2.0 * std::numbers::pi * d / lambda + 1e-9;
        }
        CHECK(bounded && lipschitz);
        CHECK(std::abs(sum / kN) < 0.03);                // about zero mean
        CHECK(sumSq / kN > 0.1 && sumSq / kN < 0.25);  // variance 1/6 for three independent sinusoids
        // Deterministic; another octave or seed differs.
        const glm::dvec3 p{1234.5, -987.25, 42.0};
        CHECK(cartographer::toyOctave(params, 2, 64.0, g, p) == cartographer::toyOctave(params, 2, 64.0, g, p));
        CHECK(cartographer::toyOctave(params, 2, 64.0, g, p) != cartographer::toyOctave(params, 3, 64.0, g, p));
    }
    // A 2D octave ignores height.
    const auto p2 = cartographer::fieldParams(key, 1, KeyGrid::Column);
    CHECK(cartographer::toyOctave(p2, 0, 100.0, KeyGrid::Column, {5, 6, 7}) ==
          cartographer::toyOctave(p2, 0, 100.0, KeyGrid::Column, {5, 6, -7000}));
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
            // A blend of two octaves, each Lipschitz, with weights changing at
            // 1/band per unit: at most (2π/λ + 2/band) per unit.
            continuous = continuous && std::abs(v - prev) <= stepLen * (2.0 * std::numbers::pi / lambda + 2.0 / transitionWidth(tier)) + 1e-9;
            prev = v;
        }
        CHECK(bounded && continuous);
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
    // No holes through the crust outside weird regions; cave mouths possible
    // where fully weird.
    CHECK(terra::biasProfile(0.0).crust > caves);
    CHECK(terra::biasProfile(1.0).crust < caves);
    CHECK(terra::biasProfile(1.0).ramp > 10.0 * terra::biasProfile(0.0).ramp);
    CHECK(terra::weirdShare(0.0, 0.0) == 0.0 && terra::weirdShare(1.0, 0.0) == 1.0);
    CHECK(terra::weirdShare(0.4, 60000.0) > terra::weirdShare(0.4, 0.0));  // rises with height
}

void testMaterials() {
    using terra::material;
    // Above sea level: grass, dirt, stone down from the top face.
    CHECK(material(99.5, true, 100.0) == terra::kGrass);
    CHECK(material(97.5, true, 100.0) == terra::kDirt);
    CHECK(material(90.5, true, 100.0) == terra::kStone);
    // Under the sea: gravel, then stone; water above the sea floor.
    CHECK(material(-20.5, true, -20.0) == terra::kGravel);
    CHECK(material(-30.5, true, -20.0) == terra::kStone);
    CHECK(material(-10.5, false, -20.0) == terra::kWater);
    CHECK(material(0.5, false, -20.0) == cartographer::kWorldgenAir);    // above sea level
    CHECK(material(-25.5, false, -20.0) == cartographer::kWorldgenAir);  // a cave under the sea floor
    CHECK(material(150.5, false, 100.0) == cartographer::kWorldgenAir);
    // The palette translates against the shipped blocks.
    const WorldgenTranslation t(terra::palette(), testStates());
    CHECK(t.state(terra::kGrass) == stateOf("grass"));
    CHECK(t.state(terra::kGravel) == stateOf("gravel"));
    CHECK(t.state(terra::kWater) == stateOf("glass_blue"));
}

}  // namespace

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
    testToyNoise();
    testFieldSampler();
    testBinning();
    testSurfaceAndBias();
    testMaterials();
}
