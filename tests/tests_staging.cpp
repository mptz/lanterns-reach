// Tests: mesh staging (staging.h; versions.md v0.2.6 step b, criterion 3 and
// the built-in checks): the block lifecycle, illegal transitions, shortage,
// a mesh staged across blocks, descriptors, the spot check. CPU only: blocks
// are plain memory. Registered through beacon_tests.cpp.

#include <memory>

#include "packed_quad.h"
#include "staging.h"
#include "surface_mesh.h"
#include "test_support.h"

struct StagingTestAccess {
    static void corruptCount(StagingPool& p) { ++p.counts_[static_cast<std::size_t>(BlockState::Free)]; }
};

namespace {

// A pool over heap memory, as the renderer's is over mapped buffers.
struct HeapPool {
    std::vector<std::unique_ptr<std::byte[]>> memory;
    StagingPool pool;
    explicit HeapPool(std::size_t cap)
        : pool(cap, [this](std::uint32_t) {
              memory.push_back(std::make_unique<std::byte[]>(StagingPool::kBlockBytes));
              return memory.back().get();
          }) {}
};

template <class F>
bool fires(F&& f) {
    try {
        f();
    } catch (const FatalError&) {
        return true;
    }
    return false;
}

// One block through every state, the counts following; both ways back to free.
void testLifecycle() {
    HeapPool h(4);
    StagingPool& p = h.pool;
    CHECK(p.grow(2) == 2 && p.total() == 2 && p.count(BlockState::Free) == 2);
    std::vector<std::uint32_t> chain;
    CHECK(p.take(1, chain) && chain.size() == 1 && p.count(BlockState::Filling) == 1);
    p.handOff(chain);
    CHECK(p.count(BlockState::Handed) == 1);
    p.inFlight(chain);
    CHECK(p.count(BlockState::Flight) == 1);
    std::vector<std::uint32_t> back = chain;
    CHECK(p.giveBack(back, BlockState::Flight) && back.empty() && p.count(BlockState::Free) == 2);
    CHECK(p.take(2, chain));
    p.handOff(chain);
    back = chain;
    CHECK(p.giveBack(back, BlockState::Handed) && p.count(BlockState::Free) == 2);  // superseded
    CHECK(p.take(1, chain));
    p.abandon(chain);
    CHECK(p.count(BlockState::Free) == 2);
    p.spotCheck();
    CHECK(p.grow(5) == 2 && p.total() == 4);  // up to the cap only
}

// Every illegal transition is fatal; so is a mesh larger than the cap, and
// a spot check over corrupted counts.
void testIllegalTransitions() {
    const FatalHandler saved = fatalHandler();
    fatalHandler() = throwingFatalHandler;
    auto fresh = [] {
        auto h = std::make_unique<HeapPool>(4);
        h->pool.grow(4);
        return h;
    };
    CHECK(fires([&] {  // hand off a free block
        auto h = fresh();
        const std::uint32_t b[] = {0};
        h->pool.handOff(b);
    }));
    CHECK(fires([&] {  // in flight without being handed off
        auto h = fresh();
        std::vector<std::uint32_t> c;
        h->pool.take(1, c);
        h->pool.inFlight(c);
    }));
    CHECK(fires([&] {  // returned twice
        auto h = fresh();
        std::vector<std::uint32_t> c;
        h->pool.take(1, c);
        h->pool.handOff(c);
        h->pool.inFlight(c);
        std::vector<std::uint32_t> a = c, b = c;
        h->pool.giveBack(a, BlockState::Flight);
        h->pool.giveBack(b, BlockState::Flight);
    }));
    CHECK(fires([&] {  // given back from the wrong state
        auto h = fresh();
        std::vector<std::uint32_t> c;
        h->pool.take(1, c);
        h->pool.handOff(c);
        h->pool.giveBack(c, BlockState::Flight);
    }));
    CHECK(fires([&] {  // abandoned after hand-off
        auto h = fresh();
        std::vector<std::uint32_t> c;
        h->pool.take(1, c);
        h->pool.handOff(c);
        h->pool.abandon(c);
    }));
    CHECK(fires([&] {  // no such block
        auto h = fresh();
        const std::uint32_t b[] = {9};
        h->pool.inFlight(b);
    }));
    CHECK(fires([&] {  // a mesh no staging could ever hold
        auto h = fresh();
        std::vector<std::uint32_t> c;
        h->pool.take(5, c);
    }));
    CHECK(fires([&] {  // the spot check
        auto h = fresh();
        StagingTestAccess::corruptCount(h->pool);
        h->pool.spotCheck();
    }));
    fatalHandler() = saved;
}

// A shortage takes nothing and says how much was missing; nothing waits.
void testShortage() {
    HeapPool h(8);
    h.pool.grow(2);
    std::vector<std::uint32_t> chain;
    CHECK(!h.pool.take(3, chain) && chain.empty() && h.pool.count(BlockState::Free) == 2);
    CHECK(h.pool.takeShortfall() == 1 && h.pool.takeShortfall() == 0);
    h.pool.grow(1);
    CHECK(h.pool.take(3, chain) && chain.size() == 3);
}

// A mesh staged across blocks: its three arrays one after another, every quad
// where the copy regions expect it; a short pool stages nothing.
void testStageMesh() {
    HeapPool h(8);
    h.pool.grow(2);
    DescriptorQueue q;
    WorldMesh m;
    for (std::uint64_t i = 0; i < StagingPool::kQuadsPerBlock + 10; ++i) m.quads.push_back(i);
    for (std::uint64_t i = 0; i < 7; ++i) m.translucentQuads.push_back(1000000 + i);
    for (std::uint64_t i = 0; i < 3; ++i) m.cutoutQuads.push_back(2000000 + i);
    CHECK(stageMesh(h.pool, q, 4, 9, m) && q.size() == 1);
    std::vector<MeshDescriptor> taken;
    CHECK(q.takeAll(taken) && taken.size() == 1 && q.size() == 0);
    const MeshDescriptor& d = taken[0];
    CHECK(d.item == 4 && d.version == 9 && d.chain.size() == 2 && d.words() == StagingPool::kQuadsPerBlock + 20);
    CHECK(h.pool.count(BlockState::Handed) == 2);
    auto at = [&](std::uint64_t i) {
        std::uint64_t v;
        std::memcpy(&v, h.pool.data(d.chain[static_cast<std::size_t>(i / StagingPool::kQuadsPerBlock)]) +
                            (i % StagingPool::kQuadsPerBlock) * sizeof(std::uint64_t), sizeof v);
        return v;
    };
    bool same = true;
    for (std::uint64_t i = 0; i < m.quads.size(); ++i) same = same && at(i) == m.quads[i];
    for (std::uint64_t i = 0; i < 7; ++i) same = same && at(m.quads.size() + i) == 1000000 + i;
    for (std::uint64_t i = 0; i < 3; ++i) same = same && at(m.quads.size() + 7 + i) == 2000000 + i;
    CHECK(same);
    CHECK(!stageMesh(h.pool, q, 4, 10, m) && q.size() == 0);  // no free blocks left
    h.pool.spotCheck();
}

// A far surface staged (versions.md v0.2.15 step c): after the quads, its
// appearances two a word, vertices one, indices four, each array from its
// own word, the gaps zero.
// A mesh's bounds (meshBounds; v0.2.16): each quad's
// corners as quadCorner places them (a positive face on its cell's far
// side), scaled by the mesh's cells; a surface's vertices in cells and
// height steps; nothing for an empty mesh.
void testMeshBounds() {
    CHECK(meshBounds(WorldMesh{}).empty());
    WorldMesh m;
    m.cellLog2 = 1;  // 2-unit cells
    m.quads = {quad::pack({.cell = {3, 4, 5}, .w = 2, .h = 3, .face = orient::PosX})};      // x = 4, y 4–6, z 5–8
    m.cutoutQuads = {quad::pack({.cell = {1, 1, 0}, .w = 1, .h = 1, .face = orient::NegZ})};  // z = 0, x 1–2, y 1–2
    CHECK(meshBounds(m) == (MeshBounds{glm::vec3(1, 1, 0) * 2.0f, glm::vec3(4, 6, 8) * 2.0f}));
    WorldMesh s;
    s.cellLog2 = 4;
    s.surfaceVertices = {surface::pack({.x = 0, .y = 64, .height = 16}), surface::pack({.x = 64, .y = 2, .height = 3})};
    CHECK(meshBounds(s) == (MeshBounds{glm::vec3(0.0f, 32.0f, 3.0f / 8.0f), glm::vec3(1024.0f, 1024.0f, 2.0f)}));
}

void testStageSurface() {
    HeapPool h(2);
    h.pool.grow(1);
    DescriptorQueue q;
    WorldMesh m;
    m.quads = {11, 12};
    m.surfaceAppearances = {0xA1, 0xA2, 0xA3};
    m.surfaceVertices = {0x1111222233334444ull, 0x5555666677778888ull};
    m.surfaceIndices = {1, 0, 1, 1, 1, 0};
    CHECK(stageMesh(h.pool, q, 1, 1, m));
    std::vector<MeshDescriptor> taken;
    CHECK(q.takeAll(taken) && taken.size() == 1);
    const MeshDescriptor& d = taken[0];
    const std::array<std::uint64_t, kMeshArrays + 1> at = meshWordOffsets(d.counts);
    CHECK(d.counts == (std::array<std::uint32_t, kMeshArrays>{2, 0, 0, 3, 2, 6, 0})  && d.bounds == meshBounds(m));
    CHECK(at[3] == 2 && at[4] == 4 && at[5] == 6 && at[6] == 8 && d.words() == 8);
    std::uint64_t w[8];
    std::memcpy(w, h.pool.data(d.chain[0]), sizeof w);
    CHECK(w[0] == 11 && w[1] == 12 && w[2] == (0xA2ull << 32 | 0xA1) && w[3] == 0xA3);
    CHECK(w[4] == m.surfaceVertices[0] && w[5] == m.surfaceVertices[1]);
    CHECK(w[6] == (1ull << 48 | 1ull << 32 | 0ull << 16 | 1) && w[7] == 1);
}

}  // namespace

void runStagingTests() {
    testLifecycle();
    testIllegalTransitions();
    testShortage();
    testStageMesh();
    testMeshBounds();
    testStageSurface();
}
