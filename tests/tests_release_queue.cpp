// Tests: deferred release by timeline value (release_queue.h; versions.md
// v0.2.6 step a and its built-in checks). Registered through
// sandbox_tests.cpp.

#include <memory>

#include "release_queue.h"
#include "test_support.h"

namespace {

// Counts how many of its objects are alive, so a test sees when one is freed.
struct Tracked {
    explicit Tracked(int& alive) : alive_(&alive) { ++*alive_; }
    Tracked(Tracked&& o) noexcept : alive_(std::exchange(o.alive_, nullptr)) {}
    Tracked& operator=(Tracked&& o) noexcept {
        if (this != &o) {
            if (alive_) --*alive_;
            alive_ = std::exchange(o.alive_, nullptr);
        }
        return *this;
    }
    ~Tracked() {
        if (alive_) --*alive_;
    }
    int* alive_;
};

// Nothing is freed before its value completes, everything is freed once it
// has, and in order.
void testReleaseOrder() {
    int alive = 0;
    ReleaseQueue<Tracked> q;
    q.retire(0, Tracked(alive));  // retired before any submission: free at once
    q.retire(3, Tracked(alive));
    q.retire(3, Tracked(alive));
    q.retire(5, Tracked(alive));
    CHECK(alive == 4);
    q.collect(0, 5);
    CHECK(alive == 3 && q.size() == 3);
    q.collect(2, 5);  // nothing at 3 yet
    CHECK(alive == 3);
    q.collect(3, 5);
    CHECK(alive == 1 && q.size() == 1);
    q.collect(4, 5);
    CHECK(alive == 1);
    q.collect(5, 5);
    CHECK(alive == 0 && q.size() == 0);
    q.retire(7, Tracked(alive));
    q.clear();
    CHECK(alive == 0);
    // Many cycles, collecting part of the queue each time (the front erase).
    ReleaseQueue<Tracked> r;
    for (std::uint64_t v = 1; v <= 1000; ++v) {
        r.retire(v, Tracked(alive));
        r.retire(v, Tracked(alive));
        if (v % 3 == 0) r.collect(v - 2, v);
    }
    CHECK(alive == static_cast<int>(r.size()) && r.size() == 6);  // values 998 to 1000 remain
    r.collect(1000, 1000);
    CHECK(alive == 0 && r.size() == 0);
}

// The built-in checks fire: a value retired out of order, the completed
// value going backwards or passing the last submission.
void testReleaseChecks() {
    const FatalHandler saved = fatalHandler();
    fatalHandler() = throwingFatalHandler;
    auto fires = [](auto&& f) {
        try {
            f();
        } catch (const FatalError&) {
            return true;
        }
        return false;
    };
    CHECK(fires([] {
        ReleaseQueue<int> q;
        q.retire(4, 1);
        q.retire(3, 2);
    }));
    CHECK(fires([] {
        ReleaseQueue<int> q;
        q.collect(4, 4);
        q.collect(3, 4);
    }));
    CHECK(fires([] {
        ReleaseQueue<int> q;
        q.collect(5, 4);
    }));
    CHECK(!fires([] {
        ReleaseQueue<int> q;
        q.retire(3, 1);
        q.retire(3, 2);
        q.collect(2, 3);
        q.collect(3, 3);
    }));
    fatalHandler() = saved;
}

}  // namespace

void runReleaseQueueTests() {
    testReleaseOrder();
    testReleaseChecks();
}
