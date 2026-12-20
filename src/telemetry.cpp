#include "telemetry.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <new>

#include <nlohmann/json.hpp>

#include "fatal.h"

namespace telemetry {

namespace {

std::uint64_t steadyNs() {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

// Single-writer increments: only the owning thread stores, so a load and a
// store need no read-modify-write instruction. Wrapping is fine: the merger
// takes differences.
inline void bump(std::atomic<std::uint64_t>& a, std::uint64_t n, std::memory_order order = std::memory_order_relaxed) {
    a.store(a.load(std::memory_order_relaxed) + n, order);
}

// Min and max: the merger resets them (exchange), so the writer's update is
// a compare-exchange, never a plain store over a reset.
inline void lower(std::atomic<std::uint64_t>& a, std::uint64_t v) {
    std::uint64_t cur = a.load(std::memory_order_relaxed);
    while (v < cur && !a.compare_exchange_weak(cur, v, std::memory_order_relaxed)) {}
}
inline void raise(std::atomic<std::uint64_t>& a, std::uint64_t v) {
    std::uint64_t cur = a.load(std::memory_order_relaxed);
    while (v > cur && !a.compare_exchange_weak(cur, v, std::memory_order_relaxed)) {}
}

std::atomic<std::uint64_t> gNextRegistryId{1};

}  // namespace

const char* kindName(Kind k) {
    switch (k) {
        case Kind::Counter: return "counter";
        case Kind::Gauge: return "gauge";
        case Kind::Stat: return "stat";
    }
    return "?";
}

// --- Limits and Summary -------------------------------------------------------

Limits Limits::of(std::initializer_list<std::uint64_t> values) {
    FATAL_UNLESS(values.size() <= kMaxLimits, "telemetry: more limits than a stat holds");
    Limits l;
    for (std::uint64_t v : values) l.at[l.size++] = v;
    return l;
}

void Summary::record(std::uint64_t v, const Limits& limits) {
    ++count_;
    sum_ += v;
    sumSq_ += static_cast<Uint128>(v) * v;
    min_ = std::min(min_, v);
    max_ = std::max(max_, v);
    for (std::uint32_t i = 0; i < limits.size; ++i) over_[i] += v > limits.at[i] ? 1 : 0;
}

void Summary::merge(const Summary& o) {
    if (o.count_ == 0) return;
    count_ += o.count_;
    sum_ += o.sum_;
    sumSq_ += o.sumSq_;
    min_ = std::min(min_, o.min_);
    max_ = std::max(max_, o.max_);
    for (std::size_t i = 0; i < kMaxLimits; ++i) over_[i] += o.over_[i];
}

void Summary::add(std::uint64_t count, std::uint64_t sum, Uint128 sumSq, std::uint64_t min, std::uint64_t max,
                  const std::array<std::uint64_t, kMaxLimits>& over) {
    if (count == 0) return;
    count_ += count;
    sum_ += sum;
    sumSq_ += sumSq;
    min_ = std::min(min_, min);
    max_ = std::max(max_, max);
    for (std::size_t i = 0; i < kMaxLimits; ++i) over_[i] += over[i];
}

double Summary::variance() const {
    if (count_ < 2) return 0.0;
    // n·Σx² − (Σx)², exact in 128 bits for any window this engine keeps,
    // then divided by n².
    const Uint128 n = count_, s = sum_;
    const Uint128 num = n * sumSq_ - s * s;
    const long double nn = static_cast<long double>(count_);
    return static_cast<double>(static_cast<long double>(num) / (nn * nn));
}

double Summary::stddev() const { return std::sqrt(variance()); }

// --- Registry -------------------------------------------------------------------

// One thread's records of one stat: written by that thread only (min and
// max also reset by the merger). Count, sum and the sum of squares are
// running totals, 64-bit and wrapping; the merger takes what changed since
// its last look, so a frame's values must not wrap one (a frame's sum of
// squares under 2^64: 65,536 values of 2^24).
struct Registry::ThreadStat {
    explicit ThreadStat(const Limits& l) : limits(l) {}
    const Limits limits;  // the stat's, copied so recording reads only this
    std::atomic<std::uint64_t> count{0}, sum{0}, sumSq{0};
    std::atomic<std::uint64_t> min{UINT64_MAX}, max{0};
    std::array<std::atomic<std::uint64_t>, kMaxLimits> over{};
    // The merger's view of what it has taken (the frame thread only).
    std::uint64_t seenCount = 0, seenSum = 0, seenSumSq = 0;
    std::array<std::uint64_t, kMaxLimits> seenOver{};
};

struct Registry::Slot {
    std::thread::id owner;
    std::array<std::atomic<std::uint64_t>, kMaxMetrics> counters{};
    std::array<std::uint64_t, kMaxMetrics> counterSeen{};  // the merger's
    std::array<std::atomic<ThreadStat*>, kMaxMetrics> stats{};
    std::array<std::unique_ptr<ThreadStat>, kMaxMetrics> owned;
};

struct Registry::Metric {
    std::string name, unit;
    Kind kind = Kind::Counter;
    Limits limits;
    std::atomic<double> gauge{0.0};
    std::uint64_t total = 0, runBase = 0, frameDelta = 0;  // counters
    // Stats: the windows. `current` fills during a second; at its end it
    // becomes `lastSecond`.
    Summary frame, current, lastSecond, run;
    // The exponentially weighted count, sum and sum of squares: each merge
    // decays them by e^(−Δt/τ) and adds the frame's.
    double ewCount = 0.0, ewSum = 0.0, ewSumSq = 0.0;
};

namespace {
struct SlotCache {
    std::uint64_t registry = 0;
    void* slot = nullptr;
};
thread_local SlotCache tSlot;
}  // namespace

Registry::Registry(Clock clock) : clock_(clock ? clock : steadyNs), id_(gNextRegistryId.fetch_add(1)) {}
Registry::~Registry() = default;

std::uint32_t Registry::add(const char* name, const char* unit, Kind kind, const Limits& limits) {
    std::lock_guard lock(mutex_);
    const std::uint32_t n = count_.load(std::memory_order_relaxed);
    for (std::uint32_t i = 0; i < n; ++i)
        FATAL_UNLESS(metrics_[i]->name != name, "telemetry: a metric registered twice");
    FATAL_UNLESS(n < kMaxMetrics, "telemetry: more metrics than the registry holds");
    auto m = std::make_unique<Metric>();
    m->name = name;
    m->unit = unit;
    m->kind = kind;
    m->limits = limits;
    if (kind == Kind::Stat)
        for (std::uint32_t t = 0; t < slotCount_.load(std::memory_order_relaxed); ++t) {
            Slot& s = *slots_[t];
            s.owned[n] = std::make_unique<ThreadStat>(limits);
            s.stats[n].store(s.owned[n].get(), std::memory_order_release);
        }
    metrics_[n] = std::move(m);
    count_.store(n + 1, std::memory_order_release);
    return n;
}

CounterId Registry::counter(const char* name, const char* unit) { return {add(name, unit, Kind::Counter, {})}; }
GaugeId Registry::gauge(const char* name, const char* unit) { return {add(name, unit, Kind::Gauge, {})}; }
StatId Registry::stat(const char* name, const char* unit, std::initializer_list<std::uint64_t> limits) {
    return {add(name, unit, Kind::Stat, Limits::of(limits))};
}

void Registry::attachThread() {
    if (slot()) return;
    std::lock_guard lock(mutex_);
    const std::uint32_t t = slotCount_.load(std::memory_order_relaxed);
    FATAL_UNLESS(t < kMaxThreads, "telemetry: more threads than the registry has slots");
    auto s = std::make_unique<Slot>();
    s->owner = std::this_thread::get_id();
    for (std::uint32_t i = 0; i < count_.load(std::memory_order_relaxed); ++i)
        if (metrics_[i]->kind == Kind::Stat) {
            s->owned[i] = std::make_unique<ThreadStat>(metrics_[i]->limits);
            s->stats[i].store(s->owned[i].get(), std::memory_order_release);
        }
    slots_[t] = std::move(s);
    slotCount_.store(t + 1, std::memory_order_release);
}

Registry::Slot* Registry::slot() {
    if (tSlot.registry == id_) return static_cast<Slot*>(tSlot.slot);
    const std::uint32_t n = slotCount_.load(std::memory_order_acquire);
    for (std::uint32_t t = 0; t < n; ++t)
        if (slots_[t]->owner == std::this_thread::get_id()) {
            tSlot = {id_, slots_[t].get()};
            return slots_[t].get();
        }
    return nullptr;
}

void Registry::add(CounterId c, std::uint64_t n) {
    Slot* s = slot();
    FATAL_UNLESS(s, "telemetry: recording on a thread that hasn't attached");
    FATAL_UNLESS(c.index < count_.load(std::memory_order_relaxed), "telemetry: an unregistered counter");
    bump(s->counters[c.index], n);
}

void Registry::set(GaugeId g, double v) {
    FATAL_UNLESS(g.index < count_.load(std::memory_order_acquire), "telemetry: an unregistered gauge");
    metrics_[g.index]->gauge.store(v, std::memory_order_relaxed);
}

void Registry::record(StatId id, std::uint64_t v) {
    Slot* s = slot();
    FATAL_UNLESS(s, "telemetry: recording on a thread that hasn't attached");
    FATAL_UNLESS(id.index < kMaxMetrics, "telemetry: an unregistered stat");
    ThreadStat* ts = s->stats[id.index].load(std::memory_order_acquire);
    FATAL_UNLESS(ts, "telemetry: an unregistered stat");
    const Limits& limits = ts->limits;
    bump(ts->sum, v);
    bump(ts->sumSq, v * v);
    lower(ts->min, v);
    raise(ts->max, v);
    for (std::uint32_t i = 0; i < limits.size; ++i)
        if (v > limits.at[i]) bump(ts->over[i], 1);
    bump(ts->count, 1, std::memory_order_release);  // last: a merger that sees the count sees the rest
}

void Registry::mergeFrame() {
    std::lock_guard lock(mutex_);
    const std::uint32_t n = count_.load(std::memory_order_acquire), threads = slotCount_.load(std::memory_order_acquire);
    const std::uint64_t nowNs = clock_();
    // One decay for every stat: the time since the last merge.
    const double dt = lastMergeNs_ == 0 ? 0.0 : static_cast<double>(nowNs - std::min(nowNs, lastMergeNs_)) * 1e-9;
    const double decay = std::exp(-dt / kNowTauSeconds);
    lastMergeNs_ = std::max<std::uint64_t>(nowNs, 1);
    for (std::uint32_t i = 0; i < n; ++i) {
        Metric& m = *metrics_[i];
        if (m.kind == Kind::Counter) {
            std::uint64_t delta = 0;
            for (std::uint32_t t = 0; t < threads; ++t) {
                Slot& s = *slots_[t];
                const std::uint64_t v = s.counters[i].load(std::memory_order_relaxed);
                delta += v - s.counterSeen[i];
                s.counterSeen[i] = v;
            }
            m.frameDelta = delta;
            m.total += delta;
        } else if (m.kind == Kind::Stat) {
            m.frame.clear();
            for (std::uint32_t t = 0; t < threads; ++t) {
                ThreadStat* ts = slots_[t]->stats[i].load(std::memory_order_acquire);
                if (!ts) continue;
                const std::uint64_t c = ts->count.load(std::memory_order_acquire);
                if (c == ts->seenCount) continue;
                const std::uint64_t sum = ts->sum.load(std::memory_order_relaxed), sq = ts->sumSq.load(std::memory_order_relaxed);
                std::array<std::uint64_t, kMaxLimits> over{};
                for (std::size_t k = 0; k < kMaxLimits; ++k) {
                    const std::uint64_t v = ts->over[k].load(std::memory_order_relaxed);
                    over[k] = v - ts->seenOver[k];
                    ts->seenOver[k] = v;
                }
                // A value recorded between these loads and the resets puts its
                // min or max in this frame and its count in the next: the run
                // window is exact, a frame's extremes may take a neighbour's.
                const std::uint64_t lo = ts->min.exchange(UINT64_MAX, std::memory_order_relaxed);
                const std::uint64_t hi = ts->max.exchange(0, std::memory_order_relaxed);
                m.frame.add(c - ts->seenCount, sum - ts->seenSum, sq - ts->seenSumSq, lo, hi, over);
                ts->seenCount = c;
                ts->seenSum = sum;
                ts->seenSumSq = sq;
            }
            m.current.merge(m.frame);
            m.run.merge(m.frame);
            // The exponential weights, by time: old values decay, the
            // frame's are added at full weight.
            const Summary& f = m.frame;
            m.ewCount = m.ewCount * decay + static_cast<double>(f.count());
            m.ewSum = m.ewSum * decay + static_cast<double>(f.sum());
            m.ewSumSq = m.ewSumSq * decay + static_cast<double>(f.sumSquares());
        }
    }
    ++frames_;
    // The second: when it ends, what filled it is the last second; after a
    // pause of more than a second, the last second was empty.
    const std::uint64_t now = nowNs / 1'000'000'000ull;
    if (second_ == 0 || now < second_) second_ = now;
    if (second_ < now) {
        const bool one = now - second_ == 1;
        for (std::uint32_t i = 0; i < n; ++i) {
            Metric& m = *metrics_[i];
            if (m.kind != Kind::Stat) continue;
            if (one) m.lastSecond = m.current;
            else m.lastSecond.clear();
            m.current.clear();
        }
        second_ = now;
    }
}

void Registry::restartRun() {
    std::lock_guard lock(mutex_);
    for (std::uint32_t i = 0; i < count_.load(std::memory_order_relaxed); ++i) {
        Metric& m = *metrics_[i];
        m.runBase = m.total;
        m.run.clear();
    }
    runSince_ = frames_;
}

std::uint64_t Registry::value(CounterId c, Window w) const {
    const Metric& m = *metrics_[c.index];
    return w == Window::Frame ? m.frameDelta : m.total - m.runBase;
}
std::uint64_t Registry::total(CounterId c) const { return metrics_[c.index]->total; }
double Registry::value(GaugeId g) const { return metrics_[g.index]->gauge.load(std::memory_order_relaxed); }

const Summary& Registry::window(StatId s, Window w) const {
    const Metric& m = *metrics_[s.index];
    switch (w) {
        case Window::Frame: return m.frame;
        case Window::Second: return m.lastSecond;
        case Window::Run: return m.run;
    }
    return m.run;
}
const Limits& Registry::limits(StatId s) const { return metrics_[s.index]->limits; }
double Registry::now(StatId s) const {
    const Metric& m = *metrics_[s.index];
    return m.ewCount > 0.0 ? m.ewSum / m.ewCount : 0.0;
}
double Registry::nowStddev(StatId s) const {
    const Metric& m = *metrics_[s.index];
    if (m.ewCount <= 0.0) return 0.0;
    const double mean = m.ewSum / m.ewCount;
    return std::sqrt(std::max(0.0, m.ewSumSq / m.ewCount - mean * mean));
}
bool Registry::hasNow(StatId s) const { return metrics_[s.index]->ewCount > 0.0; }

const std::string& Registry::name(std::uint32_t i) const { return metrics_[i]->name; }
const std::string& Registry::unit(std::uint32_t i) const { return metrics_[i]->unit; }
Kind Registry::kind(std::uint32_t i) const { return metrics_[i]->kind; }

std::optional<std::uint32_t> Registry::find(const std::string& name) const {
    for (std::uint32_t i = 0; i < size(); ++i)
        if (metrics_[i]->name == name) return i;
    return std::nullopt;
}

std::string Registry::dumpJson() const {
    std::lock_guard lock(mutex_);
    nlohmann::json out;
    out["version"] = 2;
    out["frames"] = frames_;
    out["run_since_frame"] = runSince_;
    nlohmann::json& list = out["metrics"] = nlohmann::json::array();
    for (std::uint32_t i = 0; i < count_.load(std::memory_order_relaxed); ++i) {
        const Metric& m = *metrics_[i];
        nlohmann::json e{{"name", m.name}, {"kind", kindName(m.kind)}, {"unit", m.unit}};
        if (m.kind == Kind::Counter) {
            e["value"] = m.total - m.runBase;
            e["total"] = m.total;
        } else if (m.kind == Kind::Gauge) {
            e["value"] = m.gauge.load(std::memory_order_relaxed);
        } else {
            const Summary& s = m.run;
            e["count"] = s.count();
            e["sum"] = s.sum();
            e["min"] = s.min();
            e["max"] = s.max();
            e["mean"] = s.mean();
            e["stddev"] = s.stddev();
            nlohmann::json over = nlohmann::json::array();
            for (std::uint32_t k = 0; k < m.limits.size; ++k) over.push_back({{"limit", m.limits.at[k]}, {"count", s.over(k)}});
            e["over"] = std::move(over);
        }
        list.push_back(std::move(e));
    }
    return out.dump(1);
}

bool Registry::dump(const char* path) const {
    const std::string text = dumpJson();
    std::FILE* f = std::fopen(path, "w");
    if (!f) return false;
    const bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size() && std::fputc('\n', f) != EOF;
    return std::fclose(f) == 0 && ok;
}

std::size_t Registry::bytes() const {
    std::lock_guard lock(mutex_);
    std::size_t total = 0;
    const std::uint32_t threads = slotCount_.load(std::memory_order_relaxed);
    for (std::uint32_t i = 0; i < count_.load(std::memory_order_relaxed); ++i) {
        const Metric& m = *metrics_[i];
        total += sizeof(Metric) + m.name.capacity() + m.unit.capacity();
        if (m.kind == Kind::Stat) total += threads * sizeof(ThreadStat);
    }
    total += threads * sizeof(Slot);
    return total;
}

Registry& registry() {
    alignas(Registry) static unsigned char storage[sizeof(Registry)];
    static Registry* const instance = new (storage) Registry();
    return *instance;
}

}  // namespace telemetry
