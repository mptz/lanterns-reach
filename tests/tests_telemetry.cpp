// Tests: the telemetry registry and its stats (telemetry.h; versions.md
// v0.2.7 step b, v0.2.18 b; proposals/stats.md). Registered through
// beacon_tests.cpp.

#include <algorithm>
#include <cmath>
#include <memory>
#include <random>
#include <thread>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "alloc_count.h"
#include "fatal.h"
#include "telemetry.h"
#include "test_support.h"

namespace {

using telemetry::Limits;
using telemetry::Registry;
using telemetry::Summary;
using telemetry::Window;

// The mean and population standard deviation, worked out directly.
struct Exact {
    double mean = 0.0, sd = 0.0;
};
Exact exactOf(const std::vector<std::uint64_t>& v) {
    long double s = 0.0L;
    for (std::uint64_t x : v) s += static_cast<long double>(x);
    const long double m = s / static_cast<long double>(v.size());
    long double q = 0.0L;
    for (std::uint64_t x : v) q += (static_cast<long double>(x) - m) * (static_cast<long double>(x) - m);
    return {static_cast<double>(m), static_cast<double>(std::sqrt(q / static_cast<long double>(v.size())))};
}

bool near(double a, double b) { return std::abs(a - b) <= 1e-9 * std::max(1.0, std::abs(b)); }

// Count, sum, min, max, mean and standard deviation of seeded
// distributions, exactly (to double rounding), and the values over each
// limit; recording two halves and merging equals recording all.
void testSummary() {
    std::mt19937_64 rng(2027);
    std::uniform_int_distribution<std::uint64_t> u(0, 50'000'000);
    std::exponential_distribution<double> e(1.0 / 2'000'000.0);
    std::vector<std::vector<std::uint64_t>> sets(3);
    for (int i = 0; i < 100000; ++i) {
        sets[0].push_back(u(rng));
        sets[1].push_back(static_cast<std::uint64_t>(e(rng)));
    }
    sets[2].assign(5000, 16'666'667);  // all equal: σ exactly 0
    const Limits limits = Limits::of({1'000'000, 16'666'667, 40'000'000});
    for (const auto& values : sets) {
        Summary all, a, b;
        for (std::size_t i = 0; i < values.size(); ++i) {
            all.record(values[i], limits);
            (i % 3 ? a : b).record(values[i], limits);
        }
        a.merge(b);
        const Exact x = exactOf(values);
        CHECK(all.count() == values.size() && near(all.mean(), x.mean) && near(all.stddev(), x.sd));
        CHECK(all.min() == *std::min_element(values.begin(), values.end()) && all.max() == *std::max_element(values.begin(), values.end()));
        for (std::size_t k = 0; k < limits.size; ++k) {
            const auto over = static_cast<std::uint64_t>(std::count_if(values.begin(), values.end(), [&](std::uint64_t v) { return v > limits.at[k]; }));
            CHECK(all.over(k) == over);
        }
        CHECK(a.count() == all.count() && a.sum() == all.sum() && a.sumSquares() == all.sumSquares() && a.min() == all.min() &&
              a.max() == all.max() && a.over(0) == all.over(0) && a.over(2) == all.over(2));
    }
    CHECK(Summary().min() == 0 && Summary().max() == 0 && Summary().mean() == 0.0 && Summary().stddev() == 0.0);
    // The extremes of the range: squares of 2^40 sum exactly in 128 bits.
    Summary big;
    for (int i = 0; i < 1000; ++i) big.record(i % 2 ? 1ull << 40 : 0);
    CHECK(near(big.mean(), 0.5 * 1099511627776.0) && near(big.stddev(), 0.5 * 1099511627776.0));
}

std::uint64_t gClockNs = 0;
std::uint64_t testClock() { return gClockNs; }

// The second window is the last completed second; a pause of more than a
// second leaves it empty; the frame and run windows; the limits per window.
void testWindows() {
    gClockNs = 1'000'000'000ull * 1000;  // second 1000
    auto reg = std::make_unique<Registry>(testClock);
    reg->attachThread();
    const auto h = reg->stat("t.value", "count", {3});
    const auto c = reg->counter("t.events", "count");
    for (std::uint64_t s = 0; s < 20; ++s) {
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
        const Summary& last = reg->window(h, Window::Second);
        CHECK(last.count() == times && last.sum() == s * times && last.min() == s && last.max() == s);
        CHECK(last.over(0) == (s > 3 ? times : 0));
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
    // A long pause: the last second was empty.
    reg->record(h, 9);
    gClockNs += 1'000'000'000ull * 500;
    reg->mergeFrame();
    CHECK(reg->window(h, Window::Second).count() == 0 && reg->window(h, Window::Run).count() == 2);
}

// The smoothed mean and standard deviation: every value weighted
// e^(−age/τ), checked against those weights worked out directly; the same at
// any frame rate; each value counts (a frame of ten outweighs a frame of
// one); with no values both stay put, and after a gap new values dominate.
void testNow() {
    const double tau = telemetry::kNowTauSeconds;
    for (double fps : {30.0, 144.0}) {
        gClockNs = 1'000'000'000ull * 5000;
        auto reg = std::make_unique<Registry>(testClock);
        reg->attachThread();
        const auto h = reg->stat("e.value", "us");
        reg->mergeFrame();
        CHECK(!reg->hasNow(h) && reg->now(h) == 0.0);
        std::vector<std::pair<std::uint64_t, std::uint64_t>> recorded;  // (ns, value)
        auto at = [&](std::uint64_t value) {
            reg->record(h, value);
            recorded.push_back({gClockNs, value});
        };
        auto expected = [&](double& mean, double& sd) {
            double w = 0.0, s = 0.0, q = 0.0;
            for (const auto& [ns, v] : recorded) {
                const double k = std::exp(-static_cast<double>(gClockNs - ns) * 1e-9 / tau), x = static_cast<double>(v);
                w += k, s += k * x, q += k * x * x;
            }
            mean = s / w;
            sd = std::sqrt(std::max(0.0, q / w - mean * mean));
        };
        const auto step = static_cast<std::uint64_t>(1e9 / fps);
        gClockNs += step;
        at(100);
        reg->mergeFrame();
        CHECK(reg->hasNow(h) && reg->now(h) == 100.0 && reg->nowStddev(h) == 0.0);
        const int frames = static_cast<int>(std::lround(tau * fps));
        for (int f = 0; f < frames; ++f) {
            gClockNs += step;
            at(200);
            if (f == frames / 2)
                for (int k = 0; k < 9; ++k) at(400);  // one frame of ten values
            reg->mergeFrame();
        }
        double mean = 0.0, sd = 0.0;
        expected(mean, sd);
        CHECK(std::abs(reg->now(h) - mean) < 1e-6 * mean && std::abs(reg->nowStddev(h) - sd) < 1e-6 * mean);
        const double before = reg->now(h), sdBefore = reg->nowStddev(h);
        for (int f = 0; f < 30; ++f) {  // no values: both stay put
            gClockNs += step;
            reg->mergeFrame();
        }
        CHECK(std::abs(reg->now(h) - before) < 1e-9 * before && std::abs(reg->nowStddev(h) - sdBefore) < 1e-6 * before);
        gClockNs += 4'000'000'000ull;  // 8τ more
        at(1000);
        reg->mergeFrame();
        expected(mean, sd);
        CHECK(std::abs(reg->now(h) - mean) < 1e-6 * mean && reg->now(h) > 990.0);
    }
}

// Registering a name twice is fatal; so is recording unattached, and more
// limits than a stat holds.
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
    CHECK(fires([&] { reg->stat("a", "ns"); }));
    CHECK(fires([&] { reg->stat("l", "ns", {1, 2, 3, 4, 5}); }));
    const auto b = reg->counter("b", "count");
    CHECK(fires([&] { reg->add(b); }));  // this thread hasn't attached
    reg->attachThread();
    CHECK(!fires([&] { reg->add(b); }));
    fatalHandler() = saved;
}

// Two threads' records merge to the total, exactly: count, sum, sum of
// squares, min, max and the limits' counts.
void testThreads() {
    auto reg = std::make_unique<Registry>(testClock);
    reg->attachThread();
    const auto c = reg->counter("x.count", "count");
    const auto h = reg->stat("x.ns", "ns", {500});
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
    const Summary& run = reg->window(h, Window::Run);
    Summary want;
    for (int i = 0; i < kEach; ++i) {
        want.record(5);
        want.record(1000 + static_cast<std::uint64_t>(i));
    }
    CHECK(run.count() == want.count() && run.sum() == want.sum() && run.sumSquares() == want.sumSquares());
    CHECK(run.min() == 5 && run.max() == 1000 + kEach - 1 && run.over(0) == static_cast<std::uint64_t>(kEach));
}

// The dump lists every metric: counters' and gauges' values, a stat's run
// summary and its limits' counts.
void testDump() {
    auto reg = std::make_unique<Registry>(testClock);
    reg->attachThread();
    const auto c = reg->counter("d.count", "count");
    const auto g = reg->gauge("d.ratio", "ratio");
    const auto h = reg->stat("d.ns", "ns", {10, 20});
    for (std::uint64_t v : {5u, 15u, 25u, 35u}) reg->record(h, v);
    reg->add(c, 42);
    reg->set(g, 0.25);
    reg->mergeFrame();
    const nlohmann::json d = nlohmann::json::parse(reg->dumpJson());
    CHECK(d.at("metrics").size() == 3);
    CHECK(d.at("metrics")[0].at("name") == "d.count" && d.at("metrics")[0].at("value") == 42);
    CHECK(d.at("metrics")[1].at("kind") == "gauge" && d.at("metrics")[1].at("value") == 0.25);
    const nlohmann::json& s = d.at("metrics")[2];
    CHECK(s.at("kind") == "stat" && s.at("count") == 4 && s.at("sum") == 80 && s.at("min") == 5 && s.at("max") == 35);
    CHECK(s.at("mean") == 20.0 && std::abs(s.at("stddev").get<double>() - std::sqrt(125.0)) < 1e-12);
    CHECK(s.at("over").size() == 2 && s.at("over")[0].at("limit") == 10 && s.at("over")[0].at("count") == 3 &&
          s.at("over")[1].at("count") == 2);
}

// Recording and merging allocate nothing.
void testNoAllocation() {
    auto reg = std::make_unique<Registry>(testClock);
    reg->attachThread();
    const auto c = reg->counter("n.count", "count");
    const auto g = reg->gauge("n.gauge", "ratio");
    const auto h = reg->stat("n.ns", "ns", {1000});
    Summary local;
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
                gClockNs += 300'000'000ull;  // seconds end
                reg->mergeFrame();
            }
        }
        (void)reg->window(h, Window::Second).stddev();
    }
    CHECK(alloc_count::count() == before);
}

}  // namespace

void runTelemetryTests() {
    testSummary();
    testWindows();
    testNow();
    testRegistrationChecks();
    testThreads();
    testDump();
    testNoAllocation();
}
