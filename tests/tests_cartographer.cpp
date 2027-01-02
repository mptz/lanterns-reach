// Tests: the Cartographer (versions.md v0.2.11): its boundary (step a: node
// boxes, the entry guard, the request metrics, the worldgen palette's
// translation into the World's states) and its keys (step b: the world seed,
// stub keys, regions and octave seeds, requiredKeys, the key cache and the
// audit).
// Registered through beacon_tests.cpp.

#include <optional>
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <map>
#include <numeric>
#include <tuple>
#include <cstdio>
#include <numbers>
#include <random>
#include <set>
#include <type_traits>
#include <variant>

#include "cartographer/cartographer.h"
#include "terrain_source.h"
#include "worker_marker.h"
#include "cartographer/compose.h"
#include "cartographer/terrain.h"
#include "cartographer/terra.h"
#include "cartographer/key_cache.h"
#include "noise/lattice.h"
#include "telemetry.h"
#include "test_support.h"
#include "sub_cubes.h"
#include "worldgen_translation.h"

namespace {

using cartographer::Cartographer;
using EntryScope = worker::TestTurn;  // a test stands in for a worker's turn (v0.2.23 d)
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
    // The worker marker (v0.2.23 d): generate only in a turn; a height
    // estimate in a turn too (or TerrainSource's, tested there); nothing
    // outside one.
    Cartographer c;
    const Request chunk = nodeRequest(rootBox(0, 0));  // a root: needs no other data
    giveKeys(c, chunk);
    CHECK(!worker::inTurn() && !worker::mayEstimateHeight());
    CHECK(fires([&] { (void)c.generate(chunk); }));  // outside any turn
    CHECK(fires([&] { (void)c.estimateSurface(0.0, 0.0, 1024.0); }));
    {
        const worker::TestTurn turn;
        CHECK(worker::inTurn() && worker::mayEstimateHeight());
        CHECK(!fires([&] { (void)c.generate(chunk); }));
        {
            const worker::TestTurn nested;
            CHECK(!fires([&] { (void)c.generate(chunk); }));
        }
        CHECK(worker::inTurn());  // still in the outer one
        // An invalid request is fatal too.
        CHECK(fires([&] { (void)c.generate({cartographer::Dimension::Terra, {NodeKind::Cube, {0, 0, 0}, 14}}); }));
    }
    CHECK(!worker::inTurn());
    CHECK(fires([&] { (void)c.generate(chunk); }));  // after the turn
    static_assert(!std::is_copy_constructible_v<cartographer::Result>, "results are owned, move-only values");
}

// TerrainSource's height estimate, the frame thread's one synchronous call
// (v0.2.23 d): admitted outside a turn, and only to estimateSurface; its
// generate is not (it must run in a turn).
void testHeightEstimate() {
    TerrainSource src("height estimate test");
    CHECK(!worker::inTurn());
    double h = 0.0;
    CHECK(!fires([&] { h = src.heightAt(0.0, 0.0); }) && std::isfinite(h));
    CHECK(!worker::mayEstimateHeight());  // its permission ended with the call
    CHECK(fires([&] { (void)src.generate(nodeRequest(rootBox(0, 0))); }));
    {
        const worker::TestTurn turn;
        CHECK(!fires([&] { (void)src.generate(nodeRequest(rootBox(0, 0))); }));
    }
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
    CHECK(r.kind(*cubeTime) == telemetry::Kind::Stat);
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
    CHECK(t.state(WorldgenMaterial{1}) == stateOf("grass_meadow"));
    CHECK(t.state(WorldgenMaterial{3}) == stateOf("stone_grey"));
    CHECK(t.state(WorldgenMaterial{5}) == stateOf("glass_blue"));
    CHECK(fires([&] { (void)t.state(WorldgenMaterial{4}); }));  // not in the palette
    CHECK(fires([&] { (void)t.state(WorldgenMaterial{9}); }));

    // A uniform Brick.
    auto u = t.translate(std::make_unique<UniformBrick<WorldgenMaterial>>(WorldgenMaterial{3}));
    CHECK(u->width() == 0 && u->at(0) == stateOf("stone_grey"));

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
    const KeyId k{Tier::Near, KeyGrid::Cell, -3, 7, 1};
    CHECK(a.derive(k) == a.derive(k));
    CHECK(a.derive(k) != b.derive(k));
    std::set<std::array<std::uint8_t, 32>> distinct;
    for (Tier t : cartographer::kAllTiers)
        for (KeyGrid g : {KeyGrid::Column, KeyGrid::Cell})
            for (std::int64_t x : {-1, 0, 1})
                for (std::int64_t z : {0, 1}) distinct.insert(a.derive({t, g, x, 0, z}).bytes);
    CHECK(distinct.size() == 2 * 2 * 3 * 2);
}

void testRegionsAndSeeds() {
    using cartographer::regionAt;
    using cartographer::spacing;
    using cartographer::spec;
    // Region boundaries sit at offset + i·spacing; floor below zero.
    for (Tier t : cartographer::kAllTiers) {
        const double o = static_cast<double>(spec(t).offset), s = static_cast<double>(spacing(t));
        CHECK(regionAt(t, KeyGrid::Column, {o, o, 0}).x == 0);
        CHECK(regionAt(t, KeyGrid::Column, {o - 0.5, o, 0}).x == -1);
        CHECK(regionAt(t, KeyGrid::Cell, {o + s, o, o - s}).x == 1);
        CHECK(regionAt(t, KeyGrid::Cell, {o + s, o, o - s}).z == -1);
        CHECK(regionAt(t, KeyGrid::Column, {o, o, 1e9}).z == 0);  // columns ignore height
        // As the noise finds them (src/noise: a corner's region).
        const noise::Regions r{spacing(t), spec(t).offset};
        for (const double c : {o, o - 0.5, o + s, o - s, o + 0.25, -1e9 + 0.5, 1e9})
            CHECK(r.at(c) == regionAt(t, KeyGrid::Column, {c, 0.0, 0.0}).x);
    }
    // The tiers' boundaries never coincide, and none lies on a node
    // boundary: the offsets differ modulo the near spacing, and are odd.
    CHECK(spec(Tier::Far).offset % spacing(Tier::Near) != spec(Tier::Near).offset % spacing(Tier::Near));
    for (Tier t : cartographer::kAllTiers) CHECK(spec(t).offset % 2 == 1);

    // Octave seeds (v0.2.16 step d): deterministic, and different for every
    // field, grid, octave and region (one-way from the region's key).
    using cartographer::octaveSeed;
    const auto key = testDeriver().derive({Tier::Far, KeyGrid::Column, 0, 0, 0});
    const auto other = testDeriver().derive({Tier::Far, KeyGrid::Column, 1, 0, 0});
    CHECK(octaveSeed(key, 0, KeyGrid::Column, 3) == octaveSeed(key, 0, KeyGrid::Column, 3));
    std::set<std::int32_t> seen;
    for (const auto& k : {key, other})
        for (std::uint32_t field = 0; field < 9; ++field)
            for (KeyGrid g : {KeyGrid::Column, KeyGrid::Cell})
                for (std::uint32_t o = 0; o < 17; ++o) seen.insert(octaveSeed(k, field, g, o));
    CHECK(seen.size() == 2 * 9 * 2 * 17);  // no collisions among these (2⁻³² each)
}

// Every region the noise may take a seed from at a request's grid points is
// declared (acceptance 4's reach, checked on the key geometry ahead of
// generation: the regions within the noise's margin of each point, at each
// band's coarsest octave),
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
        // landmass: far always; near once 512 is sampled (spacing 128: 2¹³).
        // caves: near cells for every cube node (512 is sampled at the
        // ceiling's spacing, 128); far cells for every node (v0.2.43: the
        // geology's lattice, column nodes' too).
        const bool cube = kind == NodeKind::Cube;
        CHECK(columns[1] > 0 && (columns[0] > 0) == (log2 <= 13));
        CHECK((cells[0] > 0) == cube && cells[1] > 0);
        // Points across the box's grid: the apron below, the far edge and the
        // apron above (in x and y the 2D grids', the wider; in z the 3D's).
        const std::int64_t size = std::int64_t{1} << log2;
        const std::int64_t sp = log2 == cartographer::kRootLog2 ? cartographer::kRoot2DSpacing : size / cartographer::kGridSamples;
        const auto along = [&](std::int64_t lo, int apron) {
            const double below = static_cast<double>(apron * sp), across = static_cast<double>(size + (1 + 2 * apron) * sp);
            return static_cast<double>(lo) - below + unit01(rng) * across;
        };
        for (int s = 0; s < 200; ++s) {
            const glm::dvec3 p{along(box.min.x, cartographer::kApron2D), along(box.min.y, cartographer::kApron2D),
                               cube ? along(box.min.z, cartographer::kApronSamples) : 0.0};
            for (const Field f : terra::kFields) {
                if (terra::is3D(f) && !cube) continue;
                if (terra::onLattice(f)) continue;  // below
                for (const terra::Band& b : terra::bands(f)) {
                    if (terra::octavesSampled(b, terra::finestSampled(sp)) == 0) continue;
                    const double pad = noise::regionPad(terra::noiseKind(f), 1.0 / b.top);
                    bool declared = true;
                    for (const double dx : {-pad, pad})
                        for (const double dy : {-pad, pad})
                            for (const double dz : {-pad, pad})
                                declared = declared && set.contains(cartographer::regionAt(b.tier, terra::grid(f),
                                                                                           p + glm::dvec3(dx, dy, cube ? dz : 0.0)));
                    CHECK(declared);
                }
            }
        }
    }
    // The geology's lattice (v0.2.43): every point within three lattice
    // spacings of a box (in a column node, at any height a surface may
    // have) has its keys declared.
    {
        std::mt19937_64 rngL(2026123101);
        for (int i = 0; i < 200; ++i) {
            const NodeKind kind = i % 2 ? NodeKind::Cube : NodeKind::Column;
            const int log2 = kind == NodeKind::Cube ? 6 + i % 8 : 6 + i % 12;
            const std::int64_t mask = ~((std::int64_t{1} << log2) - 1);
            const NodeBox box{kind, {where(rngL) & mask, where(rngL) & mask, kind == NodeKind::Cube ? where(rngL) / 8 & mask : 0}, log2};
            const auto set = requiredKeys(Request{cartographer::Dimension::Terra, box});
            const std::int64_t size = std::int64_t{1} << log2;
            const std::int64_t sp = log2 == cartographer::kRootLog2 ? cartographer::kRoot2DSpacing : size / cartographer::kGridSamples;
            const double l = static_cast<double>(terra::latticeSpacing(sp));
            auto across = [&](double lo, double hi) { return lo + unit01(rngL) * (hi - lo); };
            for (int s = 0; s < 100; ++s) {
                const double z = kind == NodeKind::Cube ? across(static_cast<double>(box.min.z) - 2 * l, static_cast<double>(box.min.z + size) + 2 * l)
                                                        : across(terra::kSurfaceFloor - 2 * l, terra::kSurfaceCeiling + 2 * l);
                const glm::dvec3 p{across(static_cast<double>(box.min.x) - 2 * l, static_cast<double>(box.min.x + size) + 2 * l),
                                   across(static_cast<double>(box.min.y) - 2 * l, static_cast<double>(box.min.y + size) + 2 * l), z};
                for (const Field f : {Field::GeoSetting, Field::GeoComposition})
                    for (const terra::Band& b : terra::bands(f)) {
                        const double pad = noise::regionPad(terra::noiseKind(f), 1.0 / b.top);
                        bool declared = true;
                        for (const double dx : {-pad, pad})
                            for (const double dy : {-pad, pad})
                                for (const double dz : {-pad, pad})
                                    declared = declared && set.contains(cartographer::regionAt(b.tier, terra::grid(f), p + glm::dvec3(dx, dy, dz)));
                        CHECK(declared);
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
    // (A root within the far octaves' reach of the far boundary at 2¹⁹ + 1
    // on both axes, so it needs several keys.)
    const Request rootReq = nodeRequest(rootBox(393216, 393216));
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

// --- step c: Terra's generator (the toy generator until 2026-12-31) ----------------------------------------------


// Across key regions a sampled band stays continuous and bounded (one
// field, no blending: v0.2.16 step d); a grid adds to each point exactly what
// a lone point's addBand and addOctave do; keys are looked up only through
// the request's view.
void testFieldSampler() {
    constexpr double kSlope = 12.0;  // the noise's steepest change a cell (tests_lattice_noise.cpp)
    for (Tier tier : cartographer::kAllTiers) {
        const terra::Band* band = nullptr;
        for (const terra::Band& b : terra::bands(Field::Landmass))
            if (b.tier == tier) band = &b;
        CHECK(band != nullptr);
        if (!band) continue;
        const int octaves = std::min(2, band->count);
        // Walk across the tier's boundary at its offset, two top wavelengths
        // either side (y mid-region).
        const double o = static_cast<double>(cartographer::spec(tier).offset);
        const double w = 2.0 * band->top, stepLen = w / 400.0;
        const double y = o + 0.5 * static_cast<double>(cartographer::spacing(tier));
        auto at = [&](int i) { return glm::dvec3{o - w + stepLen * i, y, 0.0}; };
        const double pad = noise::regionPad(terra::noiseKind(Field::Landmass), 1.0 / band->top);
        cartographer::KeySet declared;
        for (const double x : {o - w - pad, o + w + pad})
            for (const double dy : {-pad, pad}) declared.keys.push_back(cartographer::regionAt(tier, KeyGrid::Column, {x, y + dy, 0.0}));
        std::sort(declared.keys.begin(), declared.keys.end());
        declared.keys.erase(std::unique(declared.keys.begin(), declared.keys.end()), declared.keys.end());
        CHECK(declared.keys.size() == 2);
        cartographer::KeyCache cache;
        for (const KeyId& k : declared.keys) cache.give(k, testDeriver().derive(k));
        const cartographer::KeyView view(cache, declared);
        cartographer::FieldSampler s(view, Field::Landmass);
        double slope = 0.0;
        const double bound = terra::bandAmplitude(*band, octaves);
        for (int k = 0; k < octaves; ++k)
            slope += band->amplitude * std::pow(static_cast<double>(band->gain), k) * kSlope / (band->top / std::pow(2.0, k));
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
            continuous = continuous && std::abs(v - prev) <= stepLen * slope + 1e-6 * bound;
            prev = v;
        }
        CHECK(bounded && continuous);
        // A grid across the boundary adds to each point exactly what a lone
        // point's addBand (and addOctave) does.
        std::array<std::vector<double>, 3> axes;
        for (int i = 0; i <= 800; i += 7) axes[0].push_back(at(i).x);
        for (int j = 0; j < 5; ++j) axes[1].push_back(y + stepLen * 3.0 * j);
        axes[2] = {0.0};
        std::vector<double> sum(axes[0].size() * axes[1].size(), 0.5), one(sum.size(), 0.0);
        s.addBand(*band, octaves, axes, sum);
        s.addOctave(*band, 1, axes, one);
        bool same = true;
        for (std::size_t j = 0; j < axes[1].size(); ++j)
            for (std::size_t i = 0; i < axes[0].size(); ++i) {
                double v = 0.5, n = 0.0;
                s.addBand(*band, octaves, {axes[0][i], axes[1][j], 0.0}, v);
                s.addOctave(*band, 1, {axes[0][i], axes[1][j], 0.0}, n);
                same = same && sum[i + axes[0].size() * j] == v && one[i + axes[0].size() * j] == n;
            }
        CHECK(same);
    }
}

// The octave table (v0.2.15 step f): each field's bands halve their
// wavelengths and meet without a gap; tiers by wavelength (near up to 512,
// far above); a grid samples the octaves
// of at least 4 samples a wavelength; the omitted amplitude falls to zero
// at full detail.
// Erosion's pure parts (v0.2.15 step h: a per-octave
// field, its sum decaying): the defaults; each landmass octave's factor
// range 1 ∓ its contrast (a table by octave), so its
// mean is 1 with `at` 0; E's and C's σ the decaying sums' (0.42 √(Σ
// decay²ʲ)), C and E before F, F before R, at each wavelength.
void testErosion() {
    const terra::ErosionTuning& d = terra::kDefaultErosion;
    CHECK(d.decay == 0.6 && d.at == 0.0 && d.spread == 2.5);
    for (const double c : d.contrast) CHECK(c >= 0.0 && c < 1.0);
    bool ranged = true, ordered = true, sigmas = true;
    std::size_t landmassOctave = 0;
    double varE = 0.0, varC = 0.0, lastWavelength = 1e300;
    int lastOrder = -1;
    const auto order = [](Field f) {
        return f == Field::Terraces     ? 0
               : f == Field::LandStyle  ? 1
               : f == Field::RidgeStyle ? 2
               : f == Field::Erosion    ? 3
               : f == Field::Landmass   ? 4
                                        : 5;
    };
    for (const terra::Step& s : terra::schedule()) {
        ordered = ordered && (s.wavelength < lastWavelength || (s.wavelength == lastWavelength && order(s.field) > lastOrder));
        lastWavelength = s.wavelength;
        lastOrder = order(s.field);
        if (s.field == Field::Erosion) varE = d.decay * d.decay * varE + 1.0;
        if (s.field == Field::Terraces) varC = terra::kDefaultTerraces.decay * terra::kDefaultTerraces.decay * varC + 1.0;
        sigmas = sigmas && std::abs(s.sigmaE - terra::kNoiseSd * std::sqrt(varE)) < 1e-12 && std::abs(s.sigma - terra::kNoiseSd * std::sqrt(varC)) < 1e-12;
        if (s.field != Field::Landmass) continue;
        const double c = d.contrast[landmassOctave++];
        ranged = ranged && s.floor == 1.0 - c && s.max == 1.0 + c;
    }
    CHECK(ranged && ordered && sigmas && landmassOctave == d.contrast.size());
    std::printf("  erosion: per octave, factors 1 ∓ the octave's contrast; the decaying sums' sds\n");
}

void testOctaves() {
    for (const Field f : terra::kFields) {
        const auto oct = terra::octaves(f);
        CHECK(!oct.empty());
        for (std::size_t i = 0; i < oct.size(); ++i) {
            CHECK(oct[i].index == i);
            if (i > 0) CHECK(oct[i].wavelength == oct[i - 1].wavelength / 2.0);
            const double l = oct[i].wavelength;
            const Tier t = l <= 512.0 ? Tier::Near : Tier::Far;
            CHECK(oct[i].tier == t);
        }
        for (const terra::Band& b : terra::bands(f)) {
            CHECK(terra::octavesSampled(b, b.top) == 1 && terra::octavesSampled(b, b.top / 2.0) == std::min(2, b.count));
            CHECK(terra::octavesSampled(b, 1.0) == b.count && terra::octavesSampled(b, 2.0 * b.top) == 0);
            const double sum = [&] {
                double total = 0.0;
                for (const auto& o : oct)
                    if (o.index >= b.first && o.index < b.first + static_cast<std::uint32_t>(b.count)) total += o.amplitude;
                return total;
            }();
            CHECK(near(terra::bandAmplitude(b, b.count), sum));
        }
    }
    // landmass: 262,144 down to 4, the far octaves' amplitude a fixed
    // fraction of their wavelength, the near band
    // starting on that line at 512 and falling by its own gain (rougher fine
    // octaves). caves: 512 down to 4, amplitudes summing to 1.
    const auto& top = terra::octaves(Field::Landmass).front();
    CHECK(top.wavelength == 262144.0);
    for (const auto& o : terra::octaves(Field::Landmass))
        if (o.tier == Tier::Far || o.wavelength == 512.0) CHECK(near(o.amplitude / o.wavelength, top.amplitude / top.wavelength));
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
    CHECK(terra::octaves(Field::Caves).back().wavelength >= terra::finestSampled(1));  // chunks sample every octave
}

void testSurfaceAndBias() {
    // The height is `landmass` itself, within the declared range (v0.2.15
    // step i: −8,192 to 8,192, clamped).
    CHECK(terra::surface(-123.5) == -123.5 && terra::surface(0.0) == terra::kSeaLevel);
    CHECK(terra::kSurfaceFloor == -8192.0 && terra::kSurfaceCeiling == 8192.0);
    CHECK(terra::surface(1e6) == terra::kSurfaceCeiling && terra::surface(-1e6) == terra::kSurfaceFloor);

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
    // No holes through the crust for now (briefly).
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
    // Under the sea floor: water within the crust depth
    // (a cave's top leaking), dry below it.
    CHECK(material(-25.5, false, -20.0, 8.0) == terra::kWater);
    CHECK(material(-28.5, false, -20.0, 8.0) == cartographer::kWorldgenAir);
    CHECK(material(-1.5, false, 3.0, 8.0) == terra::kWater);  // under a beach just above sea level
    CHECK(material(150.5, false, 100.0, 8.0) == cartographer::kWorldgenAir);
    // The palette translates against the shipped blocks.
    const WorldgenTranslation t(terra::palette(), testStates());
    CHECK(t.state(terra::kGrass) == stateOf("grass_meadow"));
    CHECK(t.state(terra::kGravel) == stateOf("gravel_grey"));  // v0.2.42 g1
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
        // (`mountains`, the terrace control and erosion with it).
        cartographer::FieldSampler mountains(keys_, Field::Mountains), control(keys_, Field::Terraces), erosion(keys_, Field::Erosion);
        cartographer::FieldSampler landStyle(keys_, Field::LandStyle), ridgeStyle(keys_, Field::RidgeStyle);
        terra::ShapeGrid state(1);
        for (const terra::Step& step : terra::schedule()) {
            if (!terra::sampled(step, terra::finestSampled(spacing))) continue;
            double n = 0.0;
            cartographer::FieldSampler& from = step.field == Field::Landmass    ? s
                                               : step.field == Field::Mountains ? mountains
                                               : step.field == Field::Erosion   ? erosion
                                               : step.field == Field::LandStyle ? landStyle
                                               : step.field == Field::RidgeStyle ? ridgeStyle
                                                                                : control;
            from.addOctave(step.band, step.octave, p, n);
            terra::shape(step, std::span<const double>(&n, 1), state);
        }
        terra::finish(state);
        v = state.f[0];
        // The mountain ranges (`ranges` and `trigger` in full).
        if (terra::mountainsOn())
            v = terra::withMountains(v, state.r[0], static_cast<double>(value(Field::Trigger, 1, x, y)), state.l[0]);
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
    if (!(a.box() == b.box()) || a.content() != b.content()) return false;
    if (a.fields().empty() || b.fields().empty()) return a.content() != cartographer::Content::Mixed;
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

constexpr std::uint32_t kLandmassId = terra::fieldId(Field::Landmass);
constexpr std::uint32_t kCavesId = terra::fieldId(Field::Caves);

// Every 2D sample of a node, and `samples3` of its 3D ones, against the
// reference.
// A node's grid spacing (its landmass grid's).
std::int64_t g3spacing(const NodeData& n) { return n.field(kLandmassId)->spacing(); }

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
        // Sampled only where the caves can cut (caves only carve, and not
        // within the safe band under the surface, along the normal, v0.2.42
        // a and c); 0 elsewhere.
        // The column's 2D samples: the 2D grids' apron the wider (v0.2.42).
        const int ti = i + cartographer::kApronOffset, tj = j + cartographer::kApronOffset;
        const double top = terra::surface(static_cast<double>(g->at(ti, tj)));
        const double cos = terra::columnSoil(top, static_cast<double>(n.field(cartographer::kSurfaceSlopeX)->at(ti, tj)),
                                             static_cast<double>(n.field(cartographer::kSurfaceSlopeY)->at(ti, tj)), 0.0).cos;
        // v0.2.42 g3: the safe band per column (the crust's least factor there).
        const double band = terra::safeDepth() * (1.0 - terra::crustOpening(static_cast<double>(n.field(cartographer::kOpenness)->at(ti, tj)), top));
        const bool below = static_cast<double>(p[2]) < top && (top - static_cast<double>(p[2])) * cos >= band;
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
    // the apron); one sampled field, the surface fields (v0.2.42 b) and the
    // stone line's (c), and the geology's (v0.2.43; the volcanic tier's two
    // from v0.2.44 a).
    for (const NodeData* d : {&d0, &dW}) {
        const Grid* g = d->field(kLandmassId);
        CHECK(g && g->spacing() == cartographer::kRoot2DSpacing && g->size()[0] == 128 + 1 + 2 * cartographer::kApron2D && d->fields().size() == 11 &&
              d->field(cartographer::kSurfaceSlopeX) && d->field(cartographer::kSurfaceSlopeY));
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
        for (const auto& fg : n.fields()) {
            const bool latticeField = (fg.field < terra::kFieldIdCount && terra::onLattice(static_cast<Field>(fg.field))) ||
                                      fg.field == cartographer::kGeoBelt || fg.field == cartographer::kGeoBase ||
                                      fg.field == cartographer::kGeoVolcanic || fg.field == cartographer::kGeoRift;
            if (latticeField) {
                // A lattice field (v0.2.43): its own spacing, aligned to the
                // world, covering the box and its apron.
                const std::int64_t l = terra::latticeSpacing(g3spacing(n));
                bool aligned = fg.grid.spacing() == l;
                for (int a = 0; a < 3; ++a) aligned = aligned && fg.grid.origin()[static_cast<std::size_t>(a)] % l == 0;
                CHECK(aligned && fg.grid.position(0, 0, 0)[0] <= n.box().min.x - 2 * l &&
                      fg.grid.position(fg.grid.size()[0] - 1, 0, 0)[0] >= n.box().min.x + (std::int64_t{1} << n.box().log2Size) + 2 * l);
                continue;
            }
            const int want = fg.field == kCavesId ? cartographer::kNodeGridSamples : cartographer::kNodeGrid2DSamples;
            CHECK(fg.grid.size()[0] == want && fg.grid.size()[1] == want);
        }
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
            if (n.content() != cartographer::Content::Mixed) continue;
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

using cartographer::Content;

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
        // The surface's range over the footprint (its own cells' columns),
        // exact at spacing 1 (v0.2.15 step i).
        double flo = 1e300, fhi = -1e300;
        for (int j = 0; j < 64; ++j)
            for (int i = 0; i < 64; ++i) {
                flo = std::min(flo, cartographer::surfaceAt(cin, i + cartographer::kApron2D, j + cartographer::kApron2D));
                fhi = std::max(fhi, cartographer::surfaceAt(cin, i + cartographer::kApron2D, j + cartographer::kApron2D));
            }
        CHECK(cn.surface().exact && cn.surface().low == flo && cn.surface().high == fhi);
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
                        const bool solid = cartographer::densityAt(in, i + cartographer::kApronSamples, j + cartographer::kApronSamples, k + cartographer::kApronSamples) > 0.0;
                        roundTrip = roundTrip && solid == !isAirOrWater(d.brick()->at(cell(i, j, k)));
                    }
            CHECK(roundTrip);
            CHECK(*d.digest() == d.brick()->fullDigest([](const WorldgenMaterial& m) { return cartographer::worldgenDigestTerm(m); }));
        }
        // Columns: top, crust, materials.
        for (int j = 0; j < 64; j += 7)
            for (int i = 0; i < 64; i += 7) {
                const double h = ground(i + cartographer::kApron2D, j + cartographer::kApron2D);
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
                const bool grassy = cartographer::surfaceAt(in, i + cartographer::kApron2D, j + cartographer::kApron2D) > terra::kSeaLevel;
                CHECK(topMaterial == (grassy ? terra::kGrass : terra::kGravelMixed));  // v0.2.43: the sea's gravel mixed
                if (!land) CHECK(above == terra::kWater || *top >= terra::kSeaLevel - 1.0);  // a chunk's water is plain
                // The column node's top follows the surface itself: grass on
                // land, water at sea level over the sea (v0.2.14 step f).
                const bool sea = cartographer::surfaceAt(in, i + cartographer::kApron2D, j + cartographer::kApron2D) < terra::kSeaLevel;
                const double depth = terra::kSeaLevel - cartographer::surfaceAt(in, i + cartographer::kApron2D, j + cartographer::kApron2D);
                CHECK(cn.top()->material[static_cast<std::size_t>(i + cartographer::kApron2D + heights.size()[0] * (j + cartographer::kApron2D))] ==
                      (sea ? terra::waterBand(depth) : terra::kGrass));
                if (sea) CHECK(heights.at(i + cartographer::kApron2D, j + cartographer::kApron2D) == static_cast<float>(terra::kSeaLevel));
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
        const double h = cartographer::surfaceAt({col.nodes()[0].box(), col.nodes()[0].fields()}, 32 + cartographer::kApron2D, 32 + cartographer::kApron2D);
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
                if (cartographer::surfaceAt(in, i + cartographer::kApron2D, j + cartographer::kApron2D) >= boxTop) continue;
                for (int k = 62; k >= 0; --k) {
                    const WorldgenMaterial m = d.brick()->at(cell(i, j, k));
                    if (isAirOrWater(m)) continue;
                    if (isAirOrWater(d.brick()->at(cell(i, j, k + 1)))) {
                        const double topZ = static_cast<double>(d.box().min.z) + static_cast<double>((k + 1) * (size / 64));
                        ok = ok && m == (topZ > terra::kSeaLevel ? terra::kGrass : terra::kGravelMixed);
                        ++tops;
                    }
                    break;
                }
            }
        CHECK(ok && tops > 1000);
    }
}

// The octree's downsample against the Cartographer (octree step 5b: point
// sampling): each child's Brick downsampled, against its parent's Brick made
// at twice the spacing, cell by cell, at the surface (parents of 128 to 1,024
// units, several places). They read slightly different fields (a coarser
// grid's octaves), so they match only nearly: under 3% of the cells not air
// differ in kind (air, water, solid), with little bias (solid in each alone
// within 65:35; the old any-solid rule's were 98% solid in the downsample
// alone, the visible step up), and few of the tops both share differ in
// material. Since v0.2.42 c each level reads its own resolved slope (the
// surface fields' decision A): a finer level sees steeper ground, so more of
// its tops are bare stone (the pop on approach, accepted: about 13% of tops
// at parents of 128, falling to 0.1% at 1,024, bounded below at 20%, 6%, 1%
// and 0.3%; since g1, with three layers stripping over bands from 25° to
// 47°, more transitions: about 39%, 14%, 3% and 1.4% of surface tops,
// bounded at 45%, 18%, 4% and 2%, judged by eye; caves' floors, where the
// layers counted in cells reach at coarser levels, reported, not bounded),
// and its crust, measured along the normal (C2), reaches deeper
// under slopes, so fewer cave cells (60:40 before, about 63:37 at 128).
void testDownsampleMatchesNative(TerrainFixture& f) {
    const std::int64_t places[][2] = {{4096, 4096}, {-9216, 3072}, {20480, -14336}, {1024, 61440}};
    for (int log2 = 7; log2 <= 10; ++log2) {
        const std::int64_t size = std::int64_t{1} << log2;
        long cells = 0, surfaceCells = 0, kindDiffer = 0, oursSolid = 0, nativeSolid = 0, tops = 0, topMaterialDiffer = 0;
        long floors = 0, floorMaterialDiffer = 0;  // tops that are caves' floors, not the surface's
        for (const auto& p : places) {
            const auto col = f.get(nodeRequest({NodeKind::Column, {p[0], p[1], 0}, log2}));
            const double h = cartographer::surfaceAt({col.nodes()[0].box(), col.nodes()[0].fields()}, 32 + cartographer::kApron2D, 32 + cartographer::kApron2D);
            const NodeBox box{NodeKind::Cube, {p[0], p[1], static_cast<std::int64_t>(std::floor(h / static_cast<double>(size))) * size}, log2};
            Request parentQ = nodeRequest(box);
            parentQ.coarseBricks = true;
            Request childQ{cartographer::Dimension::Terra, box, Produce::Children};
            childQ.coarseBricks = true;
            const auto parent = f.get(parentQ);
            const auto children = f.get(childQ);
            const auto* pb = parent.nodes()[0].brick();
            const cartographer::TerrainInputs pin{parent.nodes()[0].box(), parent.nodes()[0].fields()};
            const double cellSize = static_cast<double>(size / 64);
            CHECK(pb != nullptr && children.nodes().size() == 8);
            if (!pb || children.nodes().size() != 8) continue;
            auto kind = [](WorldgenMaterial m) { return m == cartographer::kWorldgenAir ? 0 : terra::isWater(m) ? 1 : 2; };
            for (int o = 0; o < 8; ++o) {
                // A uniform child carries no Brick, only its content: its
                // kind compared alone.
                const NodeData& child = children.nodes()[static_cast<std::size_t>(o)];
                const auto* cb = child.brick();
                std::vector<WorldgenMaterial> ds;
                if (cb) ds = sub_cubes::downsample(*cb);
                const int uniformKind = child.content() == cartographer::Content::Water ? 1 : child.content() == cartographer::Content::Solid ? 2 : 0;
                for (int z = 0; z < 32; ++z)
                    for (int y = 0; y < 32; ++y)
                        for (int x = 0; x < 32; ++x) {
                            const WorldgenMaterial b = pb->at(cell(x + 32 * (o & 1), y + 16 * (o & 2), z + 8 * (o & 4)));
                            const int ka = cb ? kind(ds[brickCellIndex(x, y, z)]) : uniformKind;
                            ++cells;
                            surfaceCells += ka != 0 || kind(b) != 0 ? 1 : 0;
                            if (ka != kind(b)) {
                                ++kindDiffer;
                                oursSolid += ka == 2 ? 1 : 0, nativeSolid += kind(b) == 2 ? 1 : 0;
                            } else if (cb && ka == 2 && z < 31 && kind(ds[brickCellIndex(x, y, z + 1)]) == 0 &&
                                       kind(pb->at(cell(x + 32 * (o & 1), y + 16 * (o & 2), z + 1 + 8 * (o & 4)))) == 0) {
                                // A top both ways: its material shows. The
                                // surface's own top cell, or a cave's floor
                                // (the layers, counted in cells, reach deeper
                                // at coarser levels: their floors differ by
                                // level, deferred while not seen; v0.2.42 g1).
                                const int px = x + 32 * (o & 1), py = y + 16 * (o & 2), pz = z + 8 * (o & 4);
                                const double surface =
                                    cartographer::surfaceAt(pin, px + cartographer::kApron2D, py + cartographer::kApron2D);
                                const double zLow = static_cast<double>(box.min.z) + pz * cellSize;
                                const bool atSurface = surface > zLow && surface <= zLow + cellSize;
                                // By superclass (v0.2.44 c): 1× and 2× show specific rocks, coarser levels the superclasses.
                                const bool differ = terra::superclassStone(ds[brickCellIndex(x, y, z)]) != terra::superclassStone(b);
                                if (atSurface) ++tops, topMaterialDiffer += differ ? 1 : 0;
                                else ++floors, floorMaterialDiffer += differ ? 1 : 0;
                            }
                        }
            }
        }
        CHECK(surfaceCells > 0 && tops > 0);
        // The bound on surface tops differing, per 1,000 (v0.2.42 g1: measured
        // 394, 138, 29, 14 with the layers' bands from 25° to 47°).
        const long topsPerMille = log2 == 7 ? 450 : log2 == 8 ? 180 : log2 == 9 ? 40 : 20;
        CHECK(kindDiffer * 100 < surfaceCells * 3 && std::max(oursSolid, nativeSolid) * 100 <= kindDiffer * 65 + 10 &&
              topMaterialDiffer * 1000 < tops * topsPerMille);
        std::printf("  downsample vs native, parents of %lld: %ld cells (%ld not air), %ld differ in kind (%.3f%%; solid in the downsample alone %ld, "
                    "in the native alone %ld); of %ld surface tops, %ld differ in material; of %ld cave floors, %ld\n",
                    static_cast<long long>(size), cells, surfaceCells, kindDiffer,
                    100.0 * static_cast<double>(kindDiffer) / static_cast<double>(std::max(surfaceCells, 1L)), oursSolid, nativeSolid, tops,
                    topMaterialDiffer, floors, floorMaterialDiffer);
    }
}

// Classification (v0.2.15 step i; world/octave-pyramid's decision: no
// bounds from the generator's formulas), checked against the generated data
// alone, whatever the tuning: a node's uniform classification is its own
// cells' (a coarse node's, made alone with its coarse Brick); a chunk's is
// its Brick's, and proven; nothing coarser is proven but air above the
// declared ceiling, which is air at full detail; and the surface's range is
// the footprint's own as sampled. How often a level's guess is wrong at full
// detail is reported, not checked (it is a guess).
void testClassification(TerrainFixture& f) {
    using cartographer::Content;
    int counts[4] = {0, 0, 0, 0}, guessed = 0, wrongGuesses = 0;
    const auto kindOf = [](const Brick<WorldgenMaterial>& b, Content c) {
        bool all = true;
        for (std::uint32_t cell = 0; cell < kBrickCells && all; ++cell) {
            const WorldgenMaterial m = b.at(cell);
            all = c == Content::Air ? m == cartographer::kWorldgenAir : c == Content::Water ? terra::isWater(m) : !isAirOrWater(m);
        }
        return all;
    };
    // A node made alone: its classification is its cells', and it is proven
    // only where exact (chunks; air above the ceiling).
    const auto checkAlone = [&](const NodeBox& box) {
        Request q = nodeRequest(box);
        q.coarseBricks = true;
        const auto r = f.get(q);
        const NodeData& d = r.nodes()[0];
        ++counts[static_cast<int>(d.content())];
        CHECK(d.brick() != nullptr);
        if (!d.brick()) return d.content();
        for (const Content c : {Content::Air, Content::Water})
            CHECK((d.content() == c) == kindOf(*d.brick(), c));
        const bool chunk = box.log2Size == cartographer::kChunkLog2;
        if (chunk) CHECK((d.content() == Content::Solid) == kindOf(*d.brick(), Content::Solid));
        const bool aboveAll = static_cast<double>(box.min.z) >= terra::kSurfaceCeiling;
        CHECK(d.certain() == (d.content() != Content::Mixed && (chunk || (aboveAll && d.content() == Content::Air))));
        return d.content();
    };
    // Spots over about 2 million units (land and sea areas are tens of miles
    // across), cubes from above the surface to below it.
    std::mt19937_64 rng(2026112906);
    std::uniform_int_distribution<std::int64_t> pick(0, 127);
    int spots = 0;
    for (int tries = 0; tries < 6; ++tries) {
        const std::int64_t x = pick(rng) * 16384, y = pick(rng) * 16384;
        const auto col = f.get(nodeRequest({NodeKind::Column, {x, y, 0}, 10}));
        const auto& b = col.nodes()[0].surface();
        CHECK(!b.exact && b.low <= b.high);
        ++spots;
        for (const std::int64_t dz : {std::int64_t{1024}, std::int64_t{0}, std::int64_t{-2048}}) {
            const std::int64_t za = (static_cast<std::int64_t>(std::floor(b.high / 1024.0)) * 1024 + dz) & ~std::int64_t{1023};
            const auto kids = f.get({cartographer::Dimension::Terra, {NodeKind::Cube, {x, y, za}, 10}, Produce::Children});
            for (const NodeData& k : kids.nodes()) {
                // The flag a parent's request gives is the node's own.
                CHECK(checkAlone(k.box()) == k.content());
                if (k.content() == Content::Mixed) continue;
                // A level's guess against one chunk of it at full detail.
                const std::int64_t off = guessed % 2 ? (std::int64_t{1} << k.box().log2Size) - 64 : 0;
                const NodeBox chunk{NodeKind::Cube, {k.box().min.x + off, k.box().min.y + off, k.box().min.z + off}, cartographer::kChunkLog2};
                ++guessed;
                if (checkAlone(chunk) != k.content()) ++wrongGuesses;
            }
        }
    }
    CHECK(spots > 0);
    // Above the declared ceiling: the cube ceiling's children proven air,
    // and air at full detail.
    const auto sky = f.get({cartographer::Dimension::Terra, {NodeKind::Cube, {0, 0, 16384}, 13}, Produce::Children});
    for (const NodeData& k : sky.nodes()) CHECK(k.content() == Content::Air && k.certain());
    CHECK(checkAlone({NodeKind::Cube, {0, 0, 16384}, cartographer::kChunkLog2}) == Content::Air);
    std::printf("  classification: %d mixed, %d air, %d water, %d solid made alone; level guesses wrong at full detail %d of %d\n",
                counts[0], counts[1], counts[2], counts[3], wrongGuesses, guessed);
}

void testTerrain() {
    const EntryScope turn;
    std::mt19937_64 rng(2026112907);
    TerrainFixture f;
    initFixture(f);
    // The root and column nodes carry a top; cube nodes a Brick.
    CHECK(f.rootData().top() != nullptr && f.rootData().top()->top.spacing() == cartographer::kRoot2DSpacing);
    // At a root, blocks are 1,024 units: land lower than half a block rounds
    // to a top of 0, but stays land (grass or bare stone, v0.2.42 c) by its
    // surface; the root holds land and sea.
    {
        const NodeData& r = f.rootData();
        const cartographer::TerrainInputs in{r.box(), r.fields()};
        int land = 0, grass = 0, lowLand = 0;
        for (int j = cartographer::kApron2D; j < 128 + cartographer::kApron2D; ++j)
            for (int i = cartographer::kApron2D; i < 128 + cartographer::kApron2D; ++i) {
                const double s = cartographer::surfaceAt(in, i, j);
                const cartographer::WorldgenMaterial m = r.top()->material[static_cast<std::size_t>(i + (129 + 2 * cartographer::kApron2D) * j)];
                // Land: a layer's material or bare stone (v0.2.42 g1).
                const bool g = m == terra::kGrass || m == terra::kDirt || m == terra::kSubsoil || terra::isGravel(m) || terra::isStone(m);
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
    testDownsampleMatchesNative(f);
    testClassification(f);
    // A chunk's translated Brick has the same digest however it was reached
    // (at the surface, so the chunk is mixed and has a Brick).
    // On land (the first of a row of column nodes whose corner is), the
    // chunk holding the surface at the node's corner, and its parent.
    // (Rows 64 apart in 1,024s, then rows 65,536 apart, until land.)
    std::int64_t cx = 4096, cy = 4096;
    double top = 0.0;
    for (int row = 0; row < 16 && top <= 5.0; ++row) {
        cy = 4096 + row * 65536;
        cx = 4096;
        for (int k = 0; k < 64; ++k, cx += 1024) {
            const auto col = f.get(nodeRequest({NodeKind::Column, {cx, cy, 0}, 7}));
            top = static_cast<double>(col.nodes()[0].top()->top.at(2, 2));
            if (top > 5.0) break;
        }
    }
    CHECK(top > 5.0);
    const std::int64_t zs = static_cast<std::int64_t>(std::floor(top / 64.0)) * 64;
    const auto alone = f.get(nodeRequest({NodeKind::Cube, {cx, cy, zs}, 6}));
    const auto kids = f.get({cartographer::Dimension::Terra, {NodeKind::Cube, {cx, cy, zs & ~std::int64_t{127}}, 7}, Produce::Children});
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

// The rock (v0.2.43; design/geology.md, geology/rock-selection): nodes
// sharing a lattice agree on it at every point they share (a column node of
// 2^10 and the chunks in it, both on the 64-unit lattice), a coarser node at
// its own lattice's points; all eight superclasses appear. Reported: their
// shares at the surface (land) and in the deep, the mean run of one rock
// along the surface, and how often a node with over 1,000 units of relief
// has its highest and lowest points in different rocks.
void testRock() {
    const EntryScope turn;
    TerrainFixture f;
    initFixture(f);
    namespace terra = cartographer::terra;
    using cartographer::rockAt;
    // Agreement.
    bool agree = true;
    int compared = 0;
    for (const auto& at : {std::array<std::int64_t, 2>{8192, 4096}, std::array<std::int64_t, 2>{-20480, 61440}}) {
        const auto big = f.get(nodeRequest({NodeKind::Column, {at[0], at[1], 0}, 10}));
        const cartographer::TerrainInputs bin{big.nodes()[0].box(), big.nodes()[0].fields()};
        const auto coarse = f.get(nodeRequest({NodeKind::Column, {at[0] & ~((std::int64_t{1} << 14) - 1), at[1] & ~((std::int64_t{1} << 14) - 1), 0}, 14}));
        const cartographer::TerrainInputs cin{coarse.nodes()[0].box(), coarse.nodes()[0].fields()};
        for (const auto& off : {std::array<std::int64_t, 2>{0, 0}, std::array<std::int64_t, 2>{896, 640}}) {
            const auto chunk = f.get(nodeRequest({NodeKind::Column, {at[0] + off[0], at[1] + off[1], 0}, 6}));
            const cartographer::TerrainInputs in{chunk.nodes()[0].box(), chunk.nodes()[0].fields()};
            for (int j = 0; j < 64; j += 7)
                for (int i = 0; i < 64; i += 5) {
                    const double x = static_cast<double>(at[0] + off[0] + i), y = static_cast<double>(at[1] + off[1] + j);
                    const double z = cartographer::surfaceAt(in, i + cartographer::kApron2D, j + cartographer::kApron2D) - 0.5;
                    agree = agree && rockAt(in, x, y, z) == rockAt(bin, x, y, z);
                    ++compared;
                }
        }
        // The coarse node (spacing 256, a lattice of 1,024) at its lattice's
        // points, against the 64-unit lattice there.
        const cartographer::Grid& lat = *big.nodes()[0].field(terra::fieldId(terra::Field::GeoSetting));
        for (int k = 2; k < lat.size()[2] - 2; ++k)
            for (int j = 2; j < lat.size()[1] - 2; j += 4)
                for (int i = 2; i < lat.size()[0] - 2; i += 4) {
                    const auto p = lat.position(i, j, k);
                    if (p[0] % 1024 || p[1] % 1024 || p[2] % 1024) continue;
                    const cartographer::Grid& clat = *coarse.nodes()[0].field(terra::fieldId(terra::Field::GeoSetting));
                    if (p[2] < clat.origin()[2] || p[2] > clat.position(0, 0, clat.size()[2] - 1)[2]) continue;
                    agree = agree && rockAt(cin, static_cast<double>(p[0]), static_cast<double>(p[1]), static_cast<double>(p[2])) ==
                                         rockAt(bin, static_cast<double>(p[0]), static_cast<double>(p[1]), static_cast<double>(p[2]));
                    ++compared;
                }
    }
    CHECK(agree && compared > 500);
    // Shares and sizes, over column nodes of 2^12 across ±2^17.
    std::array<long, terra::kRockCount> surface{}, deep{}, volcanic{};
    std::array<long, 3> tiers{};  // at the surface (land): basement, cover, volcanic
    long runs = 0, steps = 0, tall = 0, tallContact = 0;
    long highSteps = 0, highTierContacts = 0, highRockContacts = 0;  // along the surface above 1,000 units
    for (std::int64_t y = -(std::int64_t{1} << 17); y <= (std::int64_t{1} << 17); y += std::int64_t{1} << 14)
        for (std::int64_t x = -(std::int64_t{1} << 17); x <= (std::int64_t{1} << 17); x += std::int64_t{1} << 14) {
            const auto r = f.get(nodeRequest({NodeKind::Column, {x, y, 0}, 12}));
            const cartographer::TerrainInputs in{r.nodes()[0].box(), r.nodes()[0].fields()};
            const cartographer::Grid& g = *r.nodes()[0].field(terra::fieldId(terra::Field::Landmass));
            double lo = 1e300, hi = -1e300;
            std::array<double, 3> low{}, high{};
            for (int j = 0; j < 64; j += 4) {
                int previous = -1, previousTier = -1;
                for (int i = 0; i < 64; i += 2) {
                    const int si = i + cartographer::kApron2D, sj = j + cartographer::kApron2D;
                    const double h = cartographer::surfaceAt(in, si, sj);
                    const auto p = g.position(si, sj);
                    const double px = static_cast<double>(p[0]), py = static_cast<double>(p[1]);
                    for (const double d : {200.0, 1000.0, 3000.0}) ++deep[static_cast<std::size_t>(rockAt(in, px, py, h - d))];
                    if (h <= terra::kSeaLevel) {
                        previous = -1;
                        continue;
                    }
                    const terra::TieredRock tr = cartographer::tieredRockAt(in, px, py, h - 0.5);
                    const int rock = static_cast<int>(tr.rock);
                    ++surface[static_cast<std::size_t>(rock)];
                    ++tiers[static_cast<std::size_t>(tr.tier)];
                    if (tr.tier == terra::RockTier::Volcanic) ++volcanic[static_cast<std::size_t>(rock)];
                    if (previous >= 0) ++steps, runs += rock != previous;
                    if (previous >= 0 && h > 1000.0) {
                        ++highSteps;
                        if (rock != previous) ++(static_cast<int>(tr.tier) != previousTier ? highTierContacts : highRockContacts);
                    }
                    previous = rock;
                    previousTier = static_cast<int>(tr.tier);
                    if (h < lo) lo = h, low = {px, py, h - 0.5};
                    if (h > hi) hi = h, high = {px, py, h - 0.5};
                }
            }
            if (hi - lo > 1000.0) {
                ++tall;
                tallContact += rockAt(in, low[0], low[1], low[2]) != rockAt(in, high[0], high[1], high[2]);
            }
        }
    const long sTotal = std::accumulate(surface.begin(), surface.end(), 0L), dTotal = std::accumulate(deep.begin(), deep.end(), 0L);
    bool all = true;
    for (int k = 0; k < terra::kRockCount; ++k) all = all && surface[static_cast<std::size_t>(k)] + deep[static_cast<std::size_t>(k)] > 0;
    CHECK(all && sTotal > 0);
    static constexpr const char* kNames[] = {"grey", "white", "cream", "tan", "red", "charcoal", "olive", "rose"};
    std::printf("  rock: %d points agree across nodes and levels: %s; shares at the surface (land) and in the deep:", compared, agree ? "yes" : "no");
    for (int k = 0; k < terra::kRockCount; ++k)
        std::printf(" %s %.1f%%/%.1f%%", kNames[k], 100.0 * static_cast<double>(surface[static_cast<std::size_t>(k)]) / static_cast<double>(std::max(sTotal, 1L)),
                    100.0 * static_cast<double>(deep[static_cast<std::size_t>(k)]) / static_cast<double>(std::max(dTotal, 1L)));
    std::printf("; the land surface's tiers: basement %.1f%%, cover %.1f%%, volcanic %.1f%% (",
                100.0 * static_cast<double>(tiers[0]) / static_cast<double>(std::max(sTotal, 1L)),
                100.0 * static_cast<double>(tiers[1]) / static_cast<double>(std::max(sTotal, 1L)),
                100.0 * static_cast<double>(tiers[2]) / static_cast<double>(std::max(sTotal, 1L)));
    for (int k = 0; k < terra::kRockCount; ++k)
        if (volcanic[static_cast<std::size_t>(k)] > 0)
            std::printf(" %s %.1f%%", kNames[k], 100.0 * static_cast<double>(volcanic[static_cast<std::size_t>(k)]) / static_cast<double>(std::max(tiers[2], 1L)));
    std::printf(" )");
    std::printf("; above 1,000 units a run of one rock %.0f units (contacts: %ld between tiers, %ld within one)",
                128.0 * static_cast<double>(highSteps) / static_cast<double>(std::max(highTierContacts + highRockContacts, 1L)), highTierContacts,
                highRockContacts);
    std::printf("; a run of one rock along the surface %.0f units on average; %ld of %ld nodes with over 1,000 of relief have a contact\n",
                128.0 * static_cast<double>(steps) / static_cast<double>(std::max(runs, 1L)), tallContact, tall);
}

// The specific rocks (v0.2.44 c; proposals/chunk-variety.md, "Rocks"):
// two chunks sharing a face choose alike on it (1× and 2×); a 1× chunk's
// set lies within its 2× parent's and each corner's list within the set;
// the rocks a chunk emits are its set's or a fallback (its group's base
// member). Reported: each rock's share within its superclass among the
// points sampled, the rocks per chunk, how often a chunk falls back, and
// how many chunks' Bricks need more than 8 bits.
void testMembers() {
    const EntryScope turn;
    TerrainFixture f;
    initFixture(f);
    namespace terra = cartographer::terra;
    using cartographer::memberAt;
    using cartographer::memberSets;
    auto inputs = [](const cartographer::Result& r) { return cartographer::TerrainInputs{r.nodes()[0].box(), r.nodes()[0].fields()}; };
    // Faces, within parents, corners.
    bool faces = true, within = true, corners = true;
    int facePoints = 0;
    for (const auto& at : {std::array<std::int64_t, 2>{8192, 4096}, std::array<std::int64_t, 2>{-20480, 61440}, std::array<std::int64_t, 2>{40960, -12288}}) {
        const auto col = f.get(nodeRequest({NodeKind::Column, {at[0], at[1], 0}, 6}));
        const double h = cartographer::surfaceAt(inputs(col), cartographer::kApron2D + 32, cartographer::kApron2D + 32);
        for (const int log2 : {6, 7}) {
            const std::int64_t size = std::int64_t{1} << log2;
            const std::int64_t z = static_cast<std::int64_t>(std::floor((h - 300.0) / static_cast<double>(size))) * size;
            const std::int64_t x = at[0] & ~(size - 1), y = at[1] & ~(size - 1);
            const auto a = f.get(nodeRequest({NodeKind::Cube, {x, y, z}, log2}));
            const auto ia = inputs(a);
            CHECK(memberSets(ia).members);
            for (int axis = 0; axis < 3; ++axis) {
                std::array<std::int64_t, 3> bmin{x, y, z};
                bmin[static_cast<std::size_t>(axis)] += size;
                const auto b = f.get(nodeRequest({NodeKind::Cube, {bmin[0], bmin[1], bmin[2]}, log2}));
                const auto ib = inputs(b);
                for (int u = 0; u <= 16; ++u)
                    for (int v = 0; v <= 16; ++v) {
                        std::array<double, 3> p{};
                        p[static_cast<std::size_t>(axis)] = static_cast<double>(bmin[static_cast<std::size_t>(axis)]);
                        p[static_cast<std::size_t>((axis + 1) % 3)] =
                            static_cast<double>(std::array<std::int64_t, 3>{x, y, z}[static_cast<std::size_t>((axis + 1) % 3)]) + u * static_cast<double>(size) / 16.0;
                        p[static_cast<std::size_t>((axis + 2) % 3)] =
                            static_cast<double>(std::array<std::int64_t, 3>{x, y, z}[static_cast<std::size_t>((axis + 2) % 3)]) + v * static_cast<double>(size) / 16.0 + 0.25;
                        faces = faces && memberAt(ia, p[0], p[1], p[2]) == memberAt(ib, p[0], p[1], p[2]);
                        ++facePoints;
                    }
            }
            const cartographer::MemberSets sa = memberSets(ia);
            for (const std::uint64_t c : sa.corners) corners = corners && (c & ~sa.set) == 0;
            if (log2 == 6) {
                const auto parent = f.get(nodeRequest({NodeKind::Cube, {x & ~127, y & ~127, z & ~std::int64_t{127}}, 7}));
                within = within && (sa.set & ~memberSets(inputs(parent)).set) == 0;
            }
        }
    }
    CHECK(faces && within && corners && facePoints > 1000);
    // Shares, rocks per chunk, fallbacks, wide Bricks: 1× chunks at the
    // surface and 300 units below it, over ±2^17.
    std::array<long, terra::kMemberCount> count{};
    std::array<long, terra::kRockCount> bySuperclass{};
    long chunks = 0, fallbacks = 0, wide = 0, rocks = 0;
    std::array<long, 6> perChunk{};  // chunks with 0..4, 5 or more rocks
    for (std::int64_t gy = -(std::int64_t{1} << 17); gy <= (std::int64_t{1} << 17); gy += std::int64_t{1} << 14)
        for (std::int64_t gx = -(std::int64_t{1} << 17); gx <= (std::int64_t{1} << 17); gx += std::int64_t{1} << 14) {
            const auto col = f.get(nodeRequest({NodeKind::Column, {gx, gy, 0}, 6}));
            const double h = cartographer::surfaceAt(inputs(col), cartographer::kApron2D + 32, cartographer::kApron2D + 32);
            for (const double depth : {40.0, 300.0}) {
                const std::int64_t z = static_cast<std::int64_t>(std::floor((h - depth) / 64.0)) * 64;
                const auto r = f.get(nodeRequest({NodeKind::Cube, {gx, gy, z}, 6}));
                const auto in = inputs(r);
                const cartographer::MemberSets sets = memberSets(in);
                std::uint64_t seen = 0;
                bool fellBack = false;
                for (int k = 0; k < 64; k += 4)
                    for (int j = 0; j < 64; j += 4)
                        for (int i = 0; i < 64; i += 4) {
                            const double px = static_cast<double>(gx + i), py = static_cast<double>(gy + j), pz = static_cast<double>(z + k) + 0.5;
                            const int m = memberAt(in, px, py, pz);
                            if (m < 0) continue;
                            ++count[static_cast<std::size_t>(m)];
                            ++bySuperclass[static_cast<std::size_t>(cartographer::rockAt(in, px, py, pz))];
                            seen |= std::uint64_t{1} << m;
                            if ((sets.set & (std::uint64_t{1} << m)) == 0) {
                                fellBack = true;
                                const terra::TieredRock t = cartographer::tieredRockAt(in, px, py, pz);
                                CHECK(terra::candidates(t.tier, t.rock).front() == static_cast<terra::Member>(m));
                            }
                        }
                ++chunks;
                fallbacks += fellBack;
                const int n = std::popcount(seen);
                rocks += n;
                ++perChunk[static_cast<std::size_t>(std::min(n, 5))];
                if (r.nodes()[0].brick() && r.nodes()[0].brick()->width() > 8) ++wide;
            }
        }
    // In the belts' cores (v0.2.44 d): where the belts' weight is highest in
    // each column node of 2^12 over ±2^17, if at least 0.9, 1× chunks 40,
    // 300, 1,000 and 2,000 units below the surface; the basement's rocks there.
    std::array<long, terra::kMemberCount> inBelts{};
    int beltSites = 0;
    for (std::int64_t gy = -(std::int64_t{1} << 17); gy <= (std::int64_t{1} << 17); gy += std::int64_t{1} << 14)
        for (std::int64_t gx = -(std::int64_t{1} << 17); gx <= (std::int64_t{1} << 17); gx += std::int64_t{1} << 14) {
            const auto big = f.get(nodeRequest({NodeKind::Column, {gx, gy, 0}, 12}));
            const cartographer::Grid& belt = *big.nodes()[0].field(cartographer::kGeoBelt);
            double best = -1.0;
            std::array<std::int64_t, 2> site{};
            for (int j = 0; j < belt.size()[1]; ++j)
                for (int i = 0; i < belt.size()[0]; ++i) {
                    const auto p = belt.position(i, j);
                    if (p[0] < gx || p[1] < gy || p[0] >= gx + 4096 || p[1] >= gy + 4096) continue;
                    if (static_cast<double>(belt.at(i, j)) > best) best = static_cast<double>(belt.at(i, j)), site = {p[0], p[1]};
                }
            if (best < 0.9) continue;
            ++beltSites;
            const auto col = f.get(nodeRequest({NodeKind::Column, {site[0], site[1], 0}, 6}));
            const double h = cartographer::surfaceAt(inputs(col), cartographer::kApron2D, cartographer::kApron2D);
            for (const double depth : {40.0, 300.0, 1000.0, 2000.0}) {
                const std::int64_t z = static_cast<std::int64_t>(std::floor((h - depth) / 64.0)) * 64;
                const auto r = f.get(nodeRequest({NodeKind::Cube, {site[0], site[1], z}, 6}));
                const auto in = inputs(r);
                for (int k = 0; k < 64; k += 8)
                    for (int j = 0; j < 64; j += 8)
                        for (int i = 0; i < 64; i += 8) {
                            const double px = static_cast<double>(site[0] + i), py = static_cast<double>(site[1] + j), pz = static_cast<double>(z + k) + 0.5;
                            const int m = memberAt(in, px, py, pz);
                            if (m >= 0 && cartographer::tieredRockAt(in, px, py, pz).tier == terra::RockTier::Basement) ++inBelts[static_cast<std::size_t>(m)];
                        }
            }
        }
    std::printf("  rocks: in the belts' cores (%d sites), the basement's:", beltSites);
    for (int k = 0; k < terra::kMemberCount; ++k)
        if (inBelts[static_cast<std::size_t>(k)] > 0) std::printf(" %s %ld", terra::memberName(static_cast<terra::Member>(k)), inBelts[static_cast<std::size_t>(k)]);
    std::printf("\n");
    std::printf("  rocks: %d face points agree: %s; sets within parents: %s; corners within sets: %s\n", facePoints, faces ? "yes" : "no",
                within ? "yes" : "no", corners ? "yes" : "no");
    std::printf("  rocks: %ld chunks, %.2f rocks each on average (", chunks, static_cast<double>(rocks) / static_cast<double>(std::max(chunks, 1L)));
    for (int n = 0; n < 6; ++n) std::printf("%s%s %ld", n ? ", " : "", n == 5 ? "5+" : std::to_string(n).c_str(), perChunk[static_cast<std::size_t>(n)]);
    std::printf("); %ld fall back, %ld wider than 8 bits; within superclass:", fallbacks, wide);
    for (int g = 0; g < 3; ++g)
        for (int rk = 0; rk < terra::kRockCount; ++rk) {
            const auto c = terra::candidates(static_cast<terra::RockTier>(g), static_cast<terra::Rock>(rk));
            if (c.size() < 2) continue;
            long total = 0;
            for (const terra::Member m : c) total += count[static_cast<std::size_t>(m)];
            std::printf(" | (%ld)", total);
            for (const terra::Member m : c)
                std::printf(" %s %.0f%%", terra::memberName(m), 100.0 * static_cast<double>(count[static_cast<std::size_t>(m)]) / static_cast<double>(std::max(total, 1L)));
        }
    std::printf("\n");
    (void)bySuperclass;
}

// Voxel AO's shell (render/voxel-ao; v0.2.45): a cube node's shell of
// cells across its faces, edges and corners (cartographer::shellSolidity)
// equals the solidity of the neighbours' own cells there, at 1× and 2×, at
// the surface and underground, so AO agrees across node borders with no
// neighbour's data.
void testShell() {
    const EntryScope turn;
    TerrainFixture f;
    initFixture(f);
    auto inputs = [](const cartographer::Result& r) { return cartographer::TerrainInputs{r.nodes()[0].box(), r.nodes()[0].fields()}; };
    int compared = 0, differ = 0, solid = 0;
    for (const auto& at : {std::array<std::int64_t, 2>{8192, 4096}, std::array<std::int64_t, 2>{-20480, 61440}, std::array<std::int64_t, 2>{40960, -12288}})
        for (const int log2 : {6, 7}) {
            const auto col = f.get(nodeRequest({NodeKind::Column, {at[0], at[1], 0}, 6}));
            const double h = cartographer::surfaceAt(inputs(col), cartographer::kApron2D + 32, cartographer::kApron2D + 32);
            const std::int64_t size = std::int64_t{1} << log2, cell = size / 64;
            for (const double depth : {10.0, 200.0}) {
                const std::int64_t x = at[0] & ~(size - 1), y = at[1] & ~(size - 1);
                const std::int64_t z = static_cast<std::int64_t>(std::floor((h - depth) / static_cast<double>(size))) * size;
                const auto a = f.get(nodeRequest({NodeKind::Cube, {x, y, z}, log2}));
                const std::vector<std::uint8_t> shell = cartographer::shellSolidity(inputs(a));
                for (int o = 0; o < 27; ++o) {
                    const int dx = o % 3 - 1, dy = o / 3 % 3 - 1, dz = o / 9 - 1;
                    if (dx == 0 && dy == 0 && dz == 0) continue;
                    const auto b = f.get(nodeRequest({NodeKind::Cube, {x + dx * size, y + dy * size, z + dz * size}, log2}));
                    const std::vector<WorldgenMaterial> cells = cartographer::cellMaterials(inputs(b));
                    for (int k = -1; k <= 64; ++k)
                        for (int j = -1; j <= 64; ++j)
                            for (int i = -1; i <= 64; ++i) {
                                // A's shell cell (i, j, k) inside B?
                                const int bi = i - 64 * dx, bj = j - 64 * dy, bk = k - 64 * dz;
                                if (bi < 0 || bj < 0 || bk < 0 || bi >= 64 || bj >= 64 || bk >= 64) continue;
                                const bool inA = i >= 0 && j >= 0 && k >= 0 && i < 64 && j < 64 && k < 64;
                                if (inA) continue;
                                const WorldgenMaterial m = cells[brickCellIndex(bi, bj, bk)];
                                const bool want = m != cartographer::kWorldgenAir && !terra::isWater(m);
                                const bool got = shell[static_cast<std::size_t>((i + 1) + 66 * ((j + 1) + 66 * (k + 1)))] != 0;
                                ++compared;
                                differ += want != got;
                                solid += want;
                            }
                    (void)cell;
                }
            }
        }
    CHECK(compared > 100000 && differ == 0 && solid > 1000);
    std::printf("  voxel AO's shell: %d cells across node faces, edges and corners agree with the neighbours' own (%d solid)\n", compared, solid);
}

}  // namespace

void runCartographerCompositionTests() {
    testShell();
    testComposition();
    testRock();
    testMembers();
    testTerrain();
    testSampledRegeneration();
}

// beacon_tests --classification-tuning=N (v0.2.15 step i): the
// classification checks under a tuning drawn at random from seed N, so they
// hold whatever the tuning (world/octave-pyramid's decision). One a process:
// the tuning is set once, before anything is generated.
void runClassificationTuned(std::uint64_t seed) {
    std::mt19937_64 rng(seed);
    const auto u = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(rng); };
    terra::Tuning t = terra::defaultTuning();
    for (float& g : t.landmassGain) g = static_cast<float>(u(0.35, 0.65));
    t.caveAbundance = u(-0.2, 0.5);
    t.mountains.height = u(0.0, 9000.0);  // past the declared ceiling at times: the clamp holds
    t.mountains.strength = u(0.0, 1.0);
    t.mountains.triggerHeight = u(0.0, 6000.0);
    t.mountains.triggerLevel = u(0.0, 1.0);
    t.mountains.continentGain = u(0.0, 4.0);
    t.mountains.continentLevel = u(-1000.0, 3000.0);
    t.terraces.k = u(0.0, 1.0);
    t.terraces.riser = u(0.05, 1.0);
    t.terraces.decay = u(0.0, 0.9);
    t.erosion.decay = u(0.0, 0.9);
    t.erosion.at = u(-1.0, 1.0);
    t.erosion.spread = u(0.5, 4.0);
    for (double& c : t.erosion.contrast) c = u(0.0, 0.95);
    terra::tune(t);
    std::printf("  tuning %llu: gains %.2f %.2f, mountains %.0f (strength %.2f, trigger %.0f), terraces k %.2f riser %.2f\n",
                static_cast<unsigned long long>(seed), static_cast<double>(t.landmassGain[0]), static_cast<double>(t.landmassGain[1]),
                t.mountains.height, t.mountains.strength, t.mountains.triggerHeight, t.terraces.k, t.terraces.riser);
    const EntryScope turn;
    TerrainFixture f;
    initFixture(f);
    testClassification(f);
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
    const double ground = cartographer::surfaceAt({columnChunk.nodes()[0].box(), columnChunk.nodes()[0].fields()}, 32 + cartographer::kApron2D, 32 + cartographer::kApron2D);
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
    testHeightEstimate();
    testMetrics();
    testTranslation();
    testSeedsAndKeys();
    testRegionsAndSeeds();
    testRequiredKeys();
    testKeyCacheAndAudit();
    testFieldSampler();
    testOctaves();
    testErosion();
    testSurfaceAndBias();
    testMaterials();
}
