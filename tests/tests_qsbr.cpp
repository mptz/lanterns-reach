// Tests: quiescent-state-based reclamation (qsbr.h; versions.md v0.2.24;
// model/QSBR.tla). Registered through beacon_tests.cpp (and its
// --only-concurrency entry, the TSan build's).

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "append_only.h"
#include "qsbr.h"
#include "test_support.h"

namespace {

// The ordering, one thread playing several participants, in the shapes the
// model's failing variants found.
void testQsbrOrdering() {
    // A reader holding what was unlinked is waited for, until its next
    // quiescent point; the attempt that advances G can't count its own
    // stale word, so it takes a second (the design's two attempts).
    {
        Qsbr q;
        Qsbr::Participant& reader = q.join();
        bool freed = false;
        q.retire([&] { freed = true; });  // unlinked first; tagged G + 1 = 2
        CHECK(q.grace() == 1 && q.pending() == 1);
        CHECK(q.attempt() == 0 && !freed && q.grace() == 2);  // G advanced; the reader's word still 1
        CHECK(q.attempt() == 0 && !freed);                     // still holding: waited for
        q.quiescent(reader);                                    // holds nothing now; copies 2
        CHECK(q.attempt() == 1 && freed && q.pending() == 0);
        q.leave(reader);
    }
    // A thread that copies G after the advance can't hold it back, and one
    // coming online copies G (not its old word, which would hold it back
    // forever: the model's c1).
    {
        Qsbr q;
        Qsbr::Participant& a = q.join();
        Qsbr::Participant& b = q.join();
        q.offline(b);
        bool freed = false;
        q.retire([&] { freed = true; });
        CHECK(q.attempt() == 0 && q.grace() == 2);
        q.online(b);  // copies 2
        q.quiescent(a);
        CHECK(q.attempt() == 1 && freed);
        q.leave(a);
        q.leave(b);
    }
    // Tagged after the unlink at G + 1, never at G: a cleanup retired after
    // the reader's quiescent point copied G still waits for the next one.
    {
        Qsbr q;
        Qsbr::Participant& reader = q.join();
        q.quiescent(reader);  // word 1 = G
        bool freed = false;
        q.retire([&] { freed = true; });  // tag 2, not 1
        CHECK(q.attempt() == 0 && !freed);
        q.quiescent(reader);
        CHECK(q.attempt() == 1 && freed);
        q.leave(reader);
    }
    // Every participant offline: nothing can hold it; and a drain at the end.
    {
        Qsbr q;
        Qsbr::Participant& p = q.join();
        q.offline(p);
        int freed = 0;
        q.retire([&] { ++freed; });
        CHECK(q.attempt() == 1 && freed == 1);
        q.retire([&] { ++freed; });
        q.drain();
        CHECK(freed == 2 && q.pending() == 0 && q.retired() == 2 && q.freed() == 2);
        q.leave(p);
    }
    // The oldest pending cleanup (v0.2.25 c): the first retired, kept while
    // it waits, the next once it has run; none once all have.
    {
        Qsbr q;
        Qsbr::Participant& reader = q.join();
        CHECK(!q.oldest());
        q.retire([] {});  // tag 2
        const std::optional<Qsbr::Oldest> first = q.oldest();
        CHECK(first && first->tag == 2 && first->retiredAt <= std::chrono::steady_clock::now());
        CHECK(q.attempt() == 0 && q.grace() == 2);  // G advanced: one grace period old
        q.retire([] {});                           // tag 3, younger
        CHECK(q.oldest() && q.oldest()->tag == 2 && q.oldest()->retiredAt == first->retiredAt);
        q.quiescent(reader);                       // copies 2: the first may run
        CHECK(q.attempt() == 1 && q.oldest() && q.oldest()->tag == 3);
        q.quiescent(reader);
        CHECK(q.attempt() == 1 && !q.oldest());
        q.retire([] {});
        q.offline(reader);
        q.drain();
        CHECK(!q.oldest() && q.pending() == 0);
        q.leave(reader);
    }
}

// Real threads: readers borrow the object a writer has published through an
// atomic, check it on every borrow, and pass quiescent points between
// borrows; writers publish new objects and retire the old, whose cleanup
// marks it dead (kept, not deleted, so a late reader reads a dead mark, not
// freed memory) and runs from the writers' attempts. No reader may ever see
// a dead object; every retired object is freed in the end.
void testQsbrStress() {
    constexpr int kReaders = 3, kWriters = 2, kSwaps = 2000, kBorrows = 20000;
    struct Obj {
        std::atomic<bool> dead{false};
        int value = 0;
    };
    std::mutex graveyardMutex;
    std::vector<std::unique_ptr<Obj>> graveyard;  // every object, freed or not, kept to the end
    auto make = [&](int v) {
        auto o = std::make_unique<Obj>();
        o->value = v;
        Obj* raw = o.get();
        const std::lock_guard<std::mutex> lock(graveyardMutex);
        graveyard.push_back(std::move(o));
        return raw;
    };
    Qsbr q;
    std::atomic<Obj*> current{make(0)};
    std::atomic<int> seenDead{0}, borrows{0};
    std::atomic<bool> stop{false};
    std::vector<std::thread> threads;
    for (int r = 0; r < kReaders; ++r)
        threads.emplace_back([&] {
            Qsbr::Participant& me = q.join();
            for (int i = 0; i < kBorrows; ++i) {
                const Obj* o = current.load(std::memory_order_acquire);
                if (o->dead.load(std::memory_order_acquire)) seenDead.fetch_add(1);
                volatile int v = o->value;  // a read of it, while borrowed
                (void)v;
                borrows.fetch_add(1, std::memory_order_relaxed);
                if (i % 7 == 0) {  // sometimes offline across a "wait"
                    q.quiescent(me);
                    q.offline(me);
                    std::this_thread::yield();
                    q.online(me);
                } else {
                    q.quiescent(me);
                }
            }
            q.leave(me);
        });
    for (int w = 0; w < kWriters; ++w)
        threads.emplace_back([&, w] {
            for (int i = 0; i < kSwaps; ++i) {
                Obj* fresh = make(w * kSwaps + i + 1);
                Obj* old = current.exchange(fresh, std::memory_order_acq_rel);  // the unlink
                q.retire([old] { old->dead.store(true, std::memory_order_release); });
                q.attempt();
            }
        });
    for (std::thread& t : threads) t.join();
    (void)stop;
    // The last one unlinked too; then nothing is online: everything runs.
    Obj* last = current.exchange(nullptr);
    q.retire([last] { last->dead.store(true, std::memory_order_release); });
    while (q.attempt() > 0) {
    }
    q.drain();
    CHECK(seenDead.load() == 0 && q.retired() == static_cast<std::uint64_t>(kWriters * kSwaps + 1) && q.freed() == q.retired());
    std::printf("  qsbr stress: %d readers, %d writers, %d borrows, %llu retired and freed (at most %zu pending), %d borrows of a freed object\n",
                kReaders, kWriters, borrows.load(), static_cast<unsigned long long>(q.freed()), q.mostPending(), seenDead.load());
}

// v0.2.31 e: AppendOnlyArray (the state table's rows) read while one
// thread appends: each reader reads only indices published after their
// append (an atomic count, as an id reaches a worker), and every element
// read is the value appended there, across every growth.
void testAppendOnlyArray() {
    AppendOnlyArray<std::uint64_t> a;
    std::atomic<std::size_t> published{0};
    std::atomic<bool> done{false};
    std::atomic<int> wrong{0};
    std::atomic<std::uint64_t> reads{0};
    std::atomic<int> started{0};
    constexpr std::size_t kCount = 200000;
    std::vector<std::thread> readers;
    for (int r = 0; r < 3; ++r)
        readers.emplace_back([&, r] {
            std::uint64_t n = 0, seed = static_cast<std::uint64_t>(r) * 7919u + 1u;
            started.fetch_add(1);
            while (!done.load(std::memory_order_acquire)) {
                const std::size_t upTo = published.load(std::memory_order_acquire);
                if (upTo == 0) continue;
                seed = seed * 6364136223846793005ull + 1442695040888963407ull;
                const std::size_t i = static_cast<std::size_t>(seed >> 33) % upTo;
                if (a[i] != i * 3 + 1) wrong.fetch_add(1);
                ++n;
            }
            reads.fetch_add(n);
        });
    while (started.load() < 3) std::this_thread::yield();  // the readers running first (a loaded host)
    for (std::size_t i = 0; i < kCount; ++i) {
        a.push_back(i * 3 + 1);
        published.store(i + 1, std::memory_order_release);
        if (i % 1024 == 0) std::this_thread::yield();
    }
    done.store(true, std::memory_order_release);
    for (std::thread& t : readers) t.join();
    CHECK(a.size() == kCount && wrong.load() == 0 && reads.load() > 0);
    std::printf("  append-only array: %zu appended (capacity %zu) under 3 readers, %llu reads, %d wrong\n", a.size(), a.capacity(),
                static_cast<unsigned long long>(reads.load()), wrong.load());
}

}  // namespace

void runQsbrTests() {
    testQsbrOrdering();
    testQsbrStress();
    testAppendOnlyArray();
}
