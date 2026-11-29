// Tests: the telemetry registry and its histograms (telemetry.h; versions.md
// v0.2.7 step b, acceptance 4 and 5). Registered through sandbox_tests.cpp.

#include <algorithm>
#include <cmath>
#include <memory>
#include <random>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "alloc_count.h"
#include "fatal.h"
#include "telemetry.h"
#include "test_support.h"

namespace {

using telemetry::Histogram;
using telemetry::Layout;
using telemetry::Registry;
using telemetry::Window;

// Buckets: exact below S; above, each power of two in S buckets; every
// value's bucket holds it; widths at most 1/S of the values.
void testLayout() {
    const Layout l = Layout::make(1'000'000'000, 16);
    CHECK(l.subBuckets() == 16);
    for (std::uint64_t v = 0; v < 16; ++v) CHECK(l.index(v) == v && l.width(l.index(v)) == 1);
    std::mt19937_64 rng(7);
    for (int k = 0; k < 20000; ++k) {
        const std::uint64_t v = rng() % (l.maxValue + 1);
        const std::uint32_t i = l.index(v);
        CHECK(i < l.buckets && l.low(i) <= v && v < l.low(i) + l.width(i));
        CHECK(v < 16 || l.width(i) * 16 <= l.low(i));
    }
    for (std::uint32_t i = 1; i < l.buckets; ++i) CHECK(l.low(i) == l.low(i - 1) + l.width(i - 1));  // contiguous
    Histogram h(l);
    h.record(l.maxValue * 4);
    CHECK(h.clamped() == 1 && h.count() == 1 && h.max() >= l.maxValue);
}

// The exact q-quantile: the ceil(q·n)-th smallest.
std::uint64_t exactAt(const std::vector<std::uint64_t>& sorted, double q) {
    const auto rank = std::clamp<std::size_t>(static_cast<std::size_t>(std::ceil(q * static_cast<double>(sorted.size()))), 1, sorted.size());
    return sorted[rank - 1];
}

// Every percentile of seeded distributions within one bucket's width.
void testPercentiles() {
    std::mt19937_64 rng(2027);
    auto check = [](const std::vector<std::uint64_t>& values, std::uint32_t s) {
        Histogram h(Layout::make(1ull << 36, s));
        for (std::uint64_t v : values) h.record(v);
        std::vector<std::uint64_t> sorted = values;
        std::sort(sorted.begin(), sorted.end());
        bool ok = h.count() == values.size();
        for (double q : {0.0, 0.001, 0.01, 0.1, 0.25, 0.5, 0.75, 0.9, 0.99, 0.999, 1.0}) {
            const std::uint64_t exact = exactAt(sorted, q), got = h.valueAt(q);
            const std::uint64_t width = h.layout().width(h.layout().index(exact));
            ok = ok && (got > exact ? got - exact : exact - got) < width;
        }
        ok = ok && h.min() <= sorted.front() && h.max() >= sorted.back();
        return ok;
    };
    std::vector<std::uint64_t> uniform, exponential, bimodal, single(5000, 16'666'667);
    std::uniform_int_distribution<std::uint64_t> u(0, 50'000'000);
    std::exponential_distribution<double> e(1.0 / 2'000'000.0);
    std::normal_distribution<double> fast(1'000'000.0, 50'000.0), slow(30'000'000.0, 2'000'000.0);
    for (int i = 0; i < 100000; ++i) {
        uniform.push_back(u(rng));
        exponential.push_back(static_cast<std::uint64_t>(e(rng)));
        bimodal.push_back(static_cast<std::uint64_t>(std::max(0.0, i % 10 == 0 ? slow(rng) : fast(rng))));
    }
    for (std::uint32_t s : {8u, 16u, 64u}) {
        CHECK(check(uniform, s));
        CHECK(check(exponential, s));
        CHECK(check(bimodal, s));
        CHECK(check(single, s));
    }
}

// Merging two histograms equals recording both.
void testMerge() {
    const Layout l = Layout::make(1ull << 30, 32);
    Histogram a(l), b(l), both(l);
    std::mt19937_64 rng(11);
    for (int i = 0; i < 20000; ++i) {
        const std::uint64_t v = rng() % (1ull << 31);  // some clamped
        (i % 3 ? a : b).record(v);
        both.record(v);
    }
    a.merge(b);
    CHECK(a.counts() == both.counts() && a.count() == both.count() && a.sum() == both.sum() && a.clamped() == both.clamped());
}

std::uint64_t gClockNs = 0;
std::uint64_t testClock() { return gClockNs; }

// The second and minute windows: the last completed second, and the sum of
// the last 12 complete five-second blocks, across the ring's wrap; the frame
// and run windows.
void testWindows() {
    gClockNs = 1'000'000'000ull * 1000;  // second 1000
    auto reg = std::make_unique<Registry>(testClock);
    reg->attachThread();
    const auto h = reg->histogram("t.value", "count", 1u << 20, 16);
    const auto c = reg->counter("t.events", "count");
    std::vector<std::uint64_t> perSecond;  // what each second recorded: value s, (s % 7) + 1 times
    for (std::uint64_t s = 0; s < 150; ++s) {
        const std::uint64_t times = s % 7 + 1;
        for (int f = 0; f < 4; ++f) {  // four frames a second
            for (std::uint64_t k = 0; k < times; ++k)
                if (k % 4 == static_cast<std::uint64_t>(f)) {
                    reg->record(h, s);
                    reg->add(c);
                }
            gClockNs += 250'000'000ull;
            reg->mergeFrame();
        }
        perSecond.push_back(times);
        // Second s has ended: it is the last second, and the minute holds
        // the 60 seconds before the end of the last complete block.
        const Histogram& last = reg->window(h, Window::Second);
        CHECK(last.count() == times && last.sum() == s * times);
        const std::uint64_t end = telemetry::kBlockSeconds * ((s + 1) / telemetry::kBlockSeconds);
        const std::uint64_t span = telemetry::kBlockSeconds * telemetry::kMinuteBlocks;
        std::uint64_t count = 0, sum = 0;
        for (std::uint64_t t = end >= span ? end - span : 0; t < end; ++t) {
            count += perSecond[t];
            sum += t * perSecond[t];
        }
        const Histogram& minute = reg->window(h, Window::Minute);
        CHECK(minute.count() == count && minute.sum() == sum);
    }
    CHECK(reg->window(h, Window::Run).count() == reg->total(c));
    reg->restartRun();
    CHECK(reg->window(h, Window::Run).count() == 0 && reg->value(c) == 0);
    reg->record(h, 3);
    reg->add(c, 5);
    reg->mergeFrame();
    CHECK(reg->window(h, Window::Frame).count() == 1 && reg->window(h, Window::Run).count() == 1);
    CHECK(reg->value(c, Window::Frame) == 5 && reg->value(c) == 5);
    reg->mergeFrame();
    CHECK(reg->window(h, Window::Frame).count() == 0 && reg->value(c, Window::Frame) == 0 && reg->value(c) == 5);
    // A long pause: at most a minute of empty seconds, then the windows are empty.
    gClockNs += 1'000'000'000ull * 500;
    reg->mergeFrame();
    CHECK(reg->window(h, Window::Minute).count() == 0 && reg->window(h, Window::Second).count() == 0);
}

// Registering a name twice is fatal; so is recording unattached.
void testRegistrationChecks() {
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
    auto reg = std::make_unique<Registry>(testClock);
    reg->counter("a", "count");
    CHECK(fires([&] { reg->counter("a", "count"); }));
    CHECK(fires([&] { reg->histogram("a", "ns", 100, 8); }));
    const auto b = reg->counter("b", "count");
    CHECK(fires([&] { reg->add(b); }));  // this thread hasn't attached
    reg->attachThread();
    CHECK(!fires([&] { reg->add(b); }));
    fatalHandler() = saved;
}

// Two threads' records merge to the total.
void testThreads() {
    auto reg = std::make_unique<Registry>(testClock);
    reg->attachThread();
    const auto c = reg->counter("x.count", "count");
    const auto h = reg->histogram("x.ns", "ns", 1u << 30, 32);
    constexpr int kEach = 200000;
    std::thread worker([&] {
        reg->attachThread();
        for (int i = 0; i < kEach; ++i) {
            reg->add(c, 2);
            reg->record(h, 1000 + static_cast<std::uint64_t>(i));
        }
    });
    for (int i = 0; i < kEach; ++i) {
        reg->add(c, 1);
        reg->record(h, 5);
        if (i % 1000 == 0) reg->mergeFrame();  // merging while the worker records
    }
    worker.join();
    reg->mergeFrame();
    CHECK(reg->total(c) == 3ull * kEach);
    const Histogram& run = reg->window(h, Window::Run);
    CHECK(run.count() == 2ull * kEach);
    CHECK(run.sum() == 5ull * kEach + 1000ull * kEach + static_cast<std::uint64_t>(kEach) * (kEach - 1) / 2);
}

// The dump lists every metric with its counts; a histogram read back from
// it gives the same percentiles.
void testDump() {
    auto reg = std::make_unique<Registry>(testClock);
    reg->attachThread();
    const auto c = reg->counter("d.count", "count");
    const auto g = reg->gauge("d.ratio", "ratio");
    const auto h = reg->histogram("d.ns", "ns", 1ull << 34, 64);
    std::mt19937_64 rng(5);
    std::exponential_distribution<double> e(1.0 / 3'000'000.0);
    for (int i = 0; i < 50000; ++i) reg->record(h, static_cast<std::uint64_t>(e(rng)));
    reg->add(c, 42);
    reg->set(g, 0.25);
    reg->mergeFrame();
    const std::string text = reg->dumpJson();
    const nlohmann::json d = nlohmann::json::parse(text);
    CHECK(d.at("metrics").size() == 3);
    CHECK(d.at("metrics")[0].at("name") == "d.count" && d.at("metrics")[0].at("value") == 42);
    CHECK(d.at("metrics")[1].at("kind") == "gauge" && d.at("metrics")[1].at("value") == 0.25);
    CHECK(d.at("metrics")[2].at("count") == 50000);
    const Histogram back = Registry::histogramFromDump(text, "d.ns");
    const Histogram& run = reg->window(h, Window::Run);
    CHECK(back.counts() == run.counts() && back.sum() == run.sum());
    for (double q : {0.5, 0.9, 0.99, 0.999}) CHECK(back.valueAt(q) == run.valueAt(q));
    CHECK(d.at("metrics")[2].at("p99") == run.valueAt(0.99));
}

// Recording and merging allocate nothing.
void testNoAllocation() {
    auto reg = std::make_unique<Registry>(testClock);
    reg->attachThread();
    const auto c = reg->counter("n.count", "count");
    const auto g = reg->gauge("n.gauge", "ratio");
    const auto h = reg->histogram("n.ns", "ns", 1ull << 34, 64);
    Histogram local(Layout::make(1ull << 34, 64));
    reg->mergeFrame();
    const std::uint64_t before = alloc_count::count();
    {
        alloc_count::Scope scope;
        for (std::uint64_t i = 0; i < 10000; ++i) {
            reg->record(h, i * 977);
            reg->add(c);
            reg->set(g, static_cast<double>(i));
            local.record(i * 977);
            if (i % 100 == 0) {
                gClockNs += 300'000'000ull;  // seconds end: the ring moves
                reg->mergeFrame();
            }
        }
        (void)reg->window(h, Window::Minute).valueAt(0.99);
    }
    CHECK(alloc_count::count() == before);
}

}  // namespace

void runTelemetryTests() {
    testLayout();
    testPercentiles();
    testMerge();
    testWindows();
    testRegistrationChecks();
    testThreads();
    testDump();
    testNoAllocation();
}
