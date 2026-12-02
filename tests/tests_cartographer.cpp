// Tests: the Cartographer's boundary (versions.md v0.2.11 step a): node
// boxes, the entry guard, the request metrics, and the worldgen palette's
// translation into the World's states. Registered through beacon_tests.cpp.

#include <type_traits>

#include "cartographer/cartographer.h"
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
    const Cartographer c;
    const Request chunk{cartographer::Dimension::Terra, {NodeKind::Cube, {0, 0, 0}, 6}};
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
    const Cartographer c;
    const EntryScope turn;
    r.mergeFrame();
    const auto cube = r.find("worldgen.request.cube"), column = r.find("worldgen.request.column");
    const auto size64 = r.find("worldgen.request.size64"), root = r.find("worldgen.request.size131072");
    const auto cubeTime = r.find("worldgen.request.cube_us");
    CHECK(cube && column && size64 && root && cubeTime);
    if (!(cube && column && size64 && root && cubeTime)) return;
    auto total = [&](std::uint32_t i) { return r.total(telemetry::CounterId{i}); };
    const std::uint64_t cube0 = total(*cube), column0 = total(*column), size0 = total(*size64), root0 = total(*root);
    (void)c.generate({cartographer::Dimension::Terra, {NodeKind::Cube, {64, 0, 0}, 6}});
    (void)c.generate({cartographer::Dimension::Terra, {NodeKind::Column, {0, 0, 0}, 6}});
    (void)c.generate({cartographer::Dimension::Terra, {NodeKind::Column, {0, 0, 0}, 17}});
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

}  // namespace

void runCartographerTests() {
    testBoxes();
    testEntryGuard();
    testMetrics();
    testTranslation();
}
