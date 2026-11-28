// Tests: the mesh pool's range bookkeeping (mesh_pool.h; versions.md v0.2.6
// step c, criteria 4 and 7): allocation and free, a new buffer when one is
// full, the cap, stale handles, bounds, the health metric on constructed
// layouts, the spot check. CPU only (VMA's virtual blocks need no device).
// Registered through sandbox_tests.cpp.

#include "mesh_pool.h"
#include "test_support.h"

struct MeshPoolTestAccess {
    static void corruptLiveBytes(MeshPool& p) { p.liveBytes_ += MeshPool::kAlignment; }
};

namespace {

template <class F>
bool fires(F&& f) {
    try {
        f();
    } catch (const FatalError&) {
        return true;
    }
    return false;
}

constexpr std::uint64_t kKiB = 1024;

void testAllocateAndFree() {
    std::vector<std::uint32_t> created;
    MeshPool p(64 * kKiB, 2, [&](std::uint32_t i, std::uint64_t bytes) {
        CHECK(bytes == 64 * kKiB);
        created.push_back(i);
    });
    CHECK(p.buffers() == 0 && created.empty());  // buffers come on demand
    const auto a = p.allocate(40 * kKiB), b = p.allocate(20 * kKiB);
    CHECK(a && b && p.buffers() == 1 && created == std::vector<std::uint32_t>{0});
    CHECK(p.info(*a).buffer == 0 && p.info(*b).buffer == 0 && p.info(*a).size == 40 * kKiB);
    CHECK(p.info(*a).offset % MeshPool::kAlignment == 0 && p.info(*b).offset % MeshPool::kAlignment == 0);
    const auto c = p.allocate(30 * kKiB);  // doesn't fit beside a and b: a second buffer
    CHECK(c && p.info(*c).buffer == 1 && created.size() == 2);
    CHECK(!p.allocate(50 * kKiB));  // both full and the cap reached: wait
    p.free(*a);
    CHECK(!p.live(*a) && p.live(*b));
    const auto d = p.allocate(35 * kKiB);  // into a's space
    CHECK(d && p.info(*d).buffer == 0 && d->slot == a->slot && d->generation == a->generation + 1);
    p.spotCheck();
    const MeshPool::Health h = p.health();
    CHECK(h.buffers == 2 && h.ranges == 3 && h.capacity == 128 * kKiB && h.used == (35 + 20 + 30) * kKiB);
}

// The health metric: one free run is 1; free space in scraps is low.
void testHealth() {
    MeshPool p(64 * kKiB, 1, [](std::uint32_t, std::uint64_t) {});
    CHECK(p.health().contiguity() == 1.0 && p.health().occupancy() == 0.0);
    std::vector<PoolRange> r;
    for (int i = 0; i < 8; ++i) r.push_back(*p.allocate(8 * kKiB));  // full
    MeshPool::Health h = p.health();
    CHECK(h.free == 0 && h.contiguity() == 1.0 && h.occupancy() == 1.0);
    for (int i = 0; i < 8; i += 2) p.free(r[static_cast<std::size_t>(i)]);  // every other: four 8 KiB holes
    h = p.health();
    CHECK(h.free == 32 * kKiB && h.largestFree == 8 * kKiB && near(h.contiguity(), 0.25) && near(h.occupancy(), 0.5));
    for (int i = 1; i < 8; i += 2) p.free(r[static_cast<std::size_t>(i)]);
    CHECK(p.health().contiguity() == 1.0 && p.health().free == 64 * kKiB);
}

// The built-in checks fire: a double free, a stale handle, a range larger
// than a buffer, and the spot check over a corrupted count.
void testPoolChecks() {
    const FatalHandler saved = fatalHandler();
    fatalHandler() = throwingFatalHandler;
    auto pool = [] { return std::make_unique<MeshPool>(64 * kKiB, 2, [](std::uint32_t, std::uint64_t) {}); };
    CHECK(fires([&] {
        auto p = pool();
        const auto a = *p->allocate(kKiB);
        p->free(a);
        p->free(a);
    }));
    CHECK(fires([&] {
        auto p = pool();
        const auto a = *p->allocate(kKiB);
        p->free(a);
        (void)p->allocate(kKiB);  // the slot again, a new generation
        (void)p->info(a);
    }));
    CHECK(fires([&] { (void)pool()->allocate(65 * kKiB); }));
    CHECK(fires([&] { (void)pool()->info(PoolRange{}); }));
    CHECK(fires([&] {
        auto p = pool();
        (void)p->allocate(kKiB);
        MeshPoolTestAccess::corruptLiveBytes(*p);
        p->spotCheck();
    }));
    fatalHandler() = saved;
}

}  // namespace

void runMeshPoolTests() {
    testAllocateAndFree();
    testHealth();
    testPoolChecks();
}
