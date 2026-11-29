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
// store need no read-modify-write instruction.
inline void bump(std::atomic<std::uint64_t>& a, std::uint64_t n, std::memory_order order = std::memory_order_relaxed) {
    a.store(a.load(std::memory_order_relaxed) + n, order);
}

std::atomic<std::uint64_t> gNextRegistryId{1};

}  // namespace

const char* kindName(Kind k) {
    switch (k) {
        case Kind::Counter: return "counter";
        case Kind::Gauge: return "gauge";
        case Kind::Histogram: return "histogram";
    }
    return "?";
}

// --- Layout and Histogram -----------------------------------------------------

Layout Layout::make(std::uint64_t maxValue, std::uint32_t subBuckets) {
    FATAL_UNLESS(subBuckets >= 2 && subBuckets <= (1u << 15) && (subBuckets & (subBuckets - 1)) == 0,
                 "histogram: sub-buckets must be a power of two from 2 to 2^15");
    Layout l;
    l.subBits = static_cast<std::uint32_t>(__builtin_ctz(subBuckets));
    l.maxValue = std::max<std::uint64_t>(maxValue, subBuckets - 1);
    l.buckets = l.index(l.maxValue) + 1;
    return l;
}

std::uint64_t Layout::low(std::uint32_t i) const {
    const std::uint32_t s = subBuckets();
    if (i < s) return i;
    const std::uint32_t group = i / s, sub = i % s;
    return static_cast<std::uint64_t>(s + sub) << (group - 1);
}

std::uint64_t Layout::width(std::uint32_t i) const {
    const std::uint32_t s = subBuckets();
    return i < s ? 1 : std::uint64_t{1} << (i / s - 1);
}

void Histogram::record(std::uint64_t v, std::uint64_t n) {
    sum_ += v * n;
    if (v > layout_.maxValue) {
        clamped_ += n;
        v = layout_.maxValue;
    }
    const std::uint32_t i = layout_.index(v);
    counts_[i] += n;
    count_ += n;
    touch(i);
}

void Histogram::addBucket(std::uint32_t index, std::uint64_t n) {
    counts_[index] += n;
    count_ += n;
    touch(index);
}

void Histogram::merge(const Histogram& other) {
    FATAL_UNLESS(other.layout_ == layout_, "histogram merge: the layouts differ");
    for (std::uint32_t i = other.lo_; i <= other.hi_ && i < counts_.size(); ++i) counts_[i] += other.counts_[i];
    if (other.lo_ <= other.hi_) {
        touch(other.lo_);
        touch(other.hi_);
    }
    count_ += other.count_;
    sum_ += other.sum_;
    clamped_ += other.clamped_;
}

void Histogram::clear() {
    if (lo_ <= hi_) std::fill(counts_.begin() + lo_, counts_.begin() + hi_ + 1, 0);
    count_ = sum_ = clamped_ = 0;
    lo_ = UINT32_MAX;
    hi_ = 0;
}

std::uint64_t Histogram::valueAt(double q) const {
    if (count_ == 0) return 0;
    const double r = std::ceil(std::clamp(q, 0.0, 1.0) * static_cast<double>(count_));
    const std::uint64_t rank = std::clamp<std::uint64_t>(static_cast<std::uint64_t>(r), 1, count_);
    std::uint64_t seen = 0;
    for (std::uint32_t i = lo_; i <= hi_; ++i) {
        seen += counts_[i];
        if (seen >= rank) return layout_.low(i) + (layout_.width(i) - 1) / 2;
    }
    return layout_.maxValue;
}

std::uint64_t Histogram::min() const {
    if (lo_ > hi_) return 0;
    for (std::uint32_t i = lo_; i <= hi_; ++i)
        if (counts_[i]) return layout_.low(i);
    return 0;
}

std::uint64_t Histogram::max() const {
    if (lo_ > hi_) return 0;
    for (std::uint32_t i = hi_ + 1; i-- > lo_;)
        if (counts_[i]) return layout_.low(i) + layout_.width(i) - 1;
    return 0;
}

// --- Registry -------------------------------------------------------------------

// One thread's records of one histogram: written by that thread only.
struct Registry::ThreadHistogram {
    explicit ThreadHistogram(const Layout& l)
        : layout(l), counts(new std::atomic<std::uint64_t>[l.buckets]()), seen(l.buckets, 0) {}
    Layout layout;
    std::unique_ptr<std::atomic<std::uint64_t>[]> counts;
    std::atomic<std::uint64_t> count{0}, sum{0}, clamped{0};
    std::atomic<std::uint32_t> lo{UINT32_MAX}, hi{0};  // the buckets ever touched: only widens
    // The merger's view of what it has taken (the frame thread only).
    std::vector<std::uint64_t> seen;
    std::uint64_t seenCount = 0, seenSum = 0, seenClamped = 0;
};

struct Registry::Slot {
    std::thread::id owner;
    std::array<std::atomic<std::uint64_t>, kMaxMetrics> counters{};
    std::array<std::uint64_t, kMaxMetrics> counterSeen{};  // the merger's
    std::array<std::atomic<ThreadHistogram*>, kMaxMetrics> histograms{};
    std::array<std::unique_ptr<ThreadHistogram>, kMaxMetrics> owned;
};

struct Registry::Metric {
    std::string name, unit;
    Kind kind = Kind::Counter;
    Layout layout;
    std::atomic<double> gauge{0.0};
    std::uint64_t total = 0, runBase = 0, frameDelta = 0;  // counters
    // Histograms: the windows. `current` fills during a second; at its end
    // it becomes `lastSecond` and is added to `block`; every five seconds
    // the block goes into the minute's ring.
    Histogram frame, current, lastSecond, block, minute, run;
    std::size_t blockSeconds = 0;
    std::vector<std::uint32_t> ring;  // kMinuteBlocks × buckets
    std::array<std::uint64_t, kMinuteBlocks> ringSum{}, ringClamped{};
    std::size_t ringHead = 0;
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

std::uint32_t Registry::add(const char* name, const char* unit, Kind kind, Layout layout) {
    std::lock_guard lock(mutex_);
    const std::uint32_t n = count_.load(std::memory_order_relaxed);
    for (std::uint32_t i = 0; i < n; ++i)
        FATAL_UNLESS(metrics_[i]->name != name, "telemetry: a metric registered twice");
    FATAL_UNLESS(n < kMaxMetrics, "telemetry: more metrics than the registry holds");
    auto m = std::make_unique<Metric>();
    m->name = name;
    m->unit = unit;
    m->kind = kind;
    m->layout = layout;
    if (kind == Kind::Histogram) {
        m->frame = m->current = m->lastSecond = m->block = m->minute = m->run = Histogram(layout);
        m->ring.assign(kMinuteBlocks * layout.buckets, 0);
        for (std::uint32_t t = 0; t < slotCount_.load(std::memory_order_relaxed); ++t) {
            Slot& s = *slots_[t];
            s.owned[n] = std::make_unique<ThreadHistogram>(layout);
            s.histograms[n].store(s.owned[n].get(), std::memory_order_release);
        }
    }
    metrics_[n] = std::move(m);
    count_.store(n + 1, std::memory_order_release);
    return n;
}

CounterId Registry::counter(const char* name, const char* unit) { return {add(name, unit, Kind::Counter, {})}; }
GaugeId Registry::gauge(const char* name, const char* unit) { return {add(name, unit, Kind::Gauge, {})}; }
HistogramId Registry::histogram(const char* name, const char* unit, std::uint64_t maxValue, std::uint32_t subBuckets) {
    return {add(name, unit, Kind::Histogram, Layout::make(maxValue, subBuckets))};
}

void Registry::attachThread() {
    if (slot()) return;
    std::lock_guard lock(mutex_);
    const std::uint32_t t = slotCount_.load(std::memory_order_relaxed);
    FATAL_UNLESS(t < kMaxThreads, "telemetry: more threads than the registry has slots");
    auto s = std::make_unique<Slot>();
    s->owner = std::this_thread::get_id();
    for (std::uint32_t i = 0; i < count_.load(std::memory_order_relaxed); ++i)
        if (metrics_[i]->kind == Kind::Histogram) {
            s->owned[i] = std::make_unique<ThreadHistogram>(metrics_[i]->layout);
            s->histograms[i].store(s->owned[i].get(), std::memory_order_release);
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

void Registry::record(HistogramId h, std::uint64_t v) {
    Slot* s = slot();
    FATAL_UNLESS(s, "telemetry: recording on a thread that hasn't attached");
    FATAL_UNLESS(h.index < kMaxMetrics, "telemetry: an unregistered histogram");
    ThreadHistogram* th = s->histograms[h.index].load(std::memory_order_acquire);
    FATAL_UNLESS(th, "telemetry: an unregistered histogram");
    bump(th->sum, v);
    if (v > th->layout.maxValue) {
        bump(th->clamped, 1);
        v = th->layout.maxValue;
    }
    const std::uint32_t i = th->layout.index(v);
    if (i < th->lo.load(std::memory_order_relaxed)) th->lo.store(i, std::memory_order_relaxed);
    if (i > th->hi.load(std::memory_order_relaxed)) th->hi.store(i, std::memory_order_relaxed);
    bump(th->counts[i], 1);
    bump(th->count, 1, std::memory_order_release);  // after its bucket: a merger that sees the count sees the bucket
}

void Registry::stepSecond(Metric& m) {
    m.lastSecond = m.current;  // same size: no allocation
    m.block.merge(m.current);
    m.current.clear();
    if (++m.blockSeconds == kBlockSeconds) {
        stepBlock(m);
        m.blockSeconds = 0;
    }
}

void Registry::stepBlock(Metric& m) {
    const std::size_t buckets = m.layout.buckets;
    std::uint32_t* oldest = m.ring.data() + m.ringHead * buckets;
    // The minute: drop the block leaving the ring, add the one entering
    // (what leaves was added a minute ago, so the minute holds it). Every
    // bucket either touched lies in the minute's range or the block's.
    Histogram& minute = m.minute;
    const std::vector<std::uint64_t>& entering = m.block.counts();
    const auto [lo, hi] = minute.touched(m.block);
    for (std::size_t b = lo; b <= hi && b < buckets; ++b) {
        const std::uint64_t out = oldest[b], in = entering[b];
        if (out == in) continue;
        if (in > out) minute.addBucket(static_cast<std::uint32_t>(b), in - out);
        else minute.removeBucket(static_cast<std::uint32_t>(b), out - in);
        oldest[b] = static_cast<std::uint32_t>(std::min<std::uint64_t>(in, UINT32_MAX));
    }
    minute.addSum(m.block.sum());
    minute.removeSum(m.ringSum[m.ringHead]);
    minute.addClamped(m.block.clamped());
    minute.removeClamped(m.ringClamped[m.ringHead]);
    m.ringSum[m.ringHead] = m.block.sum();
    m.ringClamped[m.ringHead] = m.block.clamped();
    m.ringHead = (m.ringHead + 1) % kMinuteBlocks;
    m.block.clear();
}

void Registry::mergeFrame() {
    std::lock_guard lock(mutex_);
    const std::uint32_t n = count_.load(std::memory_order_acquire), threads = slotCount_.load(std::memory_order_acquire);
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
        } else if (m.kind == Kind::Histogram) {
            m.frame.clear();
            for (std::uint32_t t = 0; t < threads; ++t) {
                ThreadHistogram* th = slots_[t]->histograms[i].load(std::memory_order_acquire);
                if (!th) continue;
                const std::uint64_t c = th->count.load(std::memory_order_acquire);
                if (c == th->seenCount) continue;
                th->seenCount = c;
                const std::uint32_t lo = th->lo.load(std::memory_order_relaxed), hi = th->hi.load(std::memory_order_relaxed);
                for (std::uint32_t b = lo; b <= hi; ++b) {
                    const std::uint64_t v = th->counts[b].load(std::memory_order_relaxed);
                    if (v == th->seen[b]) continue;
                    const std::uint64_t d = v - th->seen[b];
                    th->seen[b] = v;
                    m.frame.addBucket(b, d);
                    m.current.addBucket(b, d);
                    m.run.addBucket(b, d);
                }
                const std::uint64_t sum = th->sum.load(std::memory_order_relaxed), cl = th->clamped.load(std::memory_order_relaxed);
                for (Histogram* w : {&m.frame, &m.current, &m.run}) {
                    w->addSum(sum - th->seenSum);
                    w->addClamped(cl - th->seenClamped);
                }
                th->seenSum = sum;
                th->seenClamped = cl;
            }
        }
    }
    ++frames_;
    // The windows' seconds: each second that has ended moves into the ring
    // (at most a minute of them after a long pause).
    const std::uint64_t now = clock_() / 1'000'000'000ull;
    if (second_ == 0 || now < second_) second_ = now;
    for (int steps = 0; second_ < now; ++second_) {
        if (steps++ < static_cast<int>(kBlockSeconds * (kMinuteBlocks + 1)))
            for (std::uint32_t i = 0; i < n; ++i)
                if (metrics_[i]->kind == Kind::Histogram) stepSecond(*metrics_[i]);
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

const Histogram& Registry::window(HistogramId h, Window w) const {
    const Metric& m = *metrics_[h.index];
    switch (w) {
        case Window::Frame: return m.frame;
        case Window::Second: return m.lastSecond;
        case Window::Minute: return m.minute;
        case Window::Run: return m.run;
    }
    return m.run;
}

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
    out["version"] = 1;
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
            const Histogram& h = m.run;
            e["max_value"] = m.layout.maxValue;
            e["sub_buckets"] = m.layout.subBuckets();
            e["count"] = h.count();
            e["sum"] = h.sum();
            e["clamped"] = h.clamped();
            e["min"] = h.min();
            e["max"] = h.max();
            e["p50"] = h.valueAt(0.5);
            e["p90"] = h.valueAt(0.9);
            e["p99"] = h.valueAt(0.99);
            nlohmann::json buckets = nlohmann::json::array();
            for (std::uint32_t b = 0; b < h.counts().size(); ++b)
                if (h.counts()[b]) buckets.push_back({b, h.counts()[b]});
            e["buckets"] = std::move(buckets);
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

Histogram Registry::histogramFromDump(const std::string& json, const std::string& name) {
    const nlohmann::json d = nlohmann::json::parse(json);
    for (const nlohmann::json& e : d.at("metrics")) {
        if (e.at("name") != name || e.at("kind") != "histogram") continue;
        Histogram h(Layout::make(e.at("max_value").get<std::uint64_t>(), e.at("sub_buckets").get<std::uint32_t>()));
        for (const nlohmann::json& b : e.at("buckets")) h.addBucket(b.at(0).get<std::uint32_t>(), b.at(1).get<std::uint64_t>());
        h.addSum(e.at("sum").get<std::uint64_t>());
        h.addClamped(e.at("clamped").get<std::uint64_t>());
        return h;
    }
    return Histogram();
}

std::size_t Registry::bytes() const {
    std::lock_guard lock(mutex_);
    std::size_t total = 0;
    const std::uint32_t threads = slotCount_.load(std::memory_order_relaxed);
    for (std::uint32_t i = 0; i < count_.load(std::memory_order_relaxed); ++i) {
        const Metric& m = *metrics_[i];
        total += sizeof(Metric) + m.name.capacity() + m.unit.capacity();
        if (m.kind == Kind::Histogram) {
            total += 6 * m.layout.buckets * sizeof(std::uint64_t) + m.ring.size() * sizeof(std::uint32_t);
            total += threads * (sizeof(ThreadHistogram) + 2 * m.layout.buckets * sizeof(std::uint64_t));
        }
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
