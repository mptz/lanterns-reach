// Tests: mesh staging (staging.h; versions.md v0.2.6 step b, criterion 3 and
// the built-in checks): the block lifecycle, illegal transitions, shortage,
// a mesh staged across blocks, descriptors, the spot check. CPU only: blocks
// are plain memory. Registered through sandbox_tests.cpp.

#include <memory>

#include "staging.h"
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
    CHECK(d.item == 4 && d.version == 9 && d.chain.size() == 2 && d.quads() == StagingPool::kQuadsPerBlock + 20);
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

}  // namespace

void runStagingTests() {
    testLifecycle();
    testIllegalTransitions();
    testShortage();
    testStageMesh();
}
