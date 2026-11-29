#pragma once
// The telemetry registry (versions.md v0.2.7 step b, engine/telemetry):
// named counters (monotonic), gauges (last value) and log-linear histograms,
// registered once by name with a unit. Any thread that has attached records
// without locking or allocating, into its own slot; the frame thread merges
// the slots once a frame into windows: this frame, the last second, the last
// minute (in five-second blocks) and the run (since the warm-up). Headless runs dump everything as
// JSON (--dump-telemetry FILE), histograms as their bucket counts.
//
// Histograms (the HdrHistogram scheme): values are integers (nanoseconds,
// bytes, counts; fractions scaled first, e.g. per mille). Values below S
// have a bucket each; above, each power of two [2^k, 2^(k+1)) is split into
// S linear buckets, so a bucket is at most 1/S of its values wide and a
// percentile read from the counts is within one bucket of the exact one.
// Values past the histogram's maximum go into its last bucket and are
// counted as clamped.

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace telemetry {

// The bucket layout of a histogram: S = 2^subBits sub-buckets per power of two.
struct Layout {
    std::uint32_t subBits = 0;
    std::uint32_t buckets = 0;
    std::uint64_t maxValue = 0;  // the largest value counted in its own bucket

    static Layout make(std::uint64_t maxValue, std::uint32_t subBuckets);  // subBuckets: a power of two, 2 to 2^15
    std::uint32_t subBuckets() const { return 1u << subBits; }
    std::uint32_t index(std::uint64_t v) const {
        const std::uint64_t s = std::uint64_t{1} << subBits;
        if (v < s) return static_cast<std::uint32_t>(v);
        const auto msb = static_cast<std::uint32_t>(63 - __builtin_clzll(v));
        const std::uint32_t group = msb - subBits + 1;  // >= 1
        return static_cast<std::uint32_t>(group * s + ((v >> (group - 1)) - s));
    }
    std::uint64_t low(std::uint32_t i) const;    // the bucket's lowest value
    std::uint64_t width(std::uint32_t i) const;  // how many values it holds
    bool operator==(const Layout&) const = default;
};

class Histogram {
public:
    Histogram() = default;
    explicit Histogram(Layout layout) : layout_(layout), counts_(layout.buckets, 0) {}

    void record(std::uint64_t v, std::uint64_t n = 1);
    void addBucket(std::uint32_t index, std::uint64_t n);  // the merge and the dump reader
    void addSum(std::uint64_t s) { sum_ += s; }
    void addClamped(std::uint64_t n) { clamped_ += n; }
    // The minute window's ring takes back the second that leaves it.
    void removeBucket(std::uint32_t index, std::uint64_t n) {  // only a bucket added before
        counts_[index] -= n;
        count_ -= n;
    }
    void removeSum(std::uint64_t s) { sum_ -= s; }
    void removeClamped(std::uint64_t n) { clamped_ -= n; }
    void merge(const Histogram& other);  // fatal unless the layouts match
    void clear();

    const Layout& layout() const { return layout_; }
    const std::vector<std::uint64_t>& counts() const { return counts_; }
    std::uint64_t count() const { return count_; }
    std::uint64_t sum() const { return sum_; }  // exact, of the values as recorded (before clamping)
    std::uint64_t clamped() const { return clamped_; }
    double mean() const { return count_ ? static_cast<double>(sum_) / static_cast<double>(count_) : 0.0; }
    // The value at quantile q (0 to 1): the middle of the bucket holding
    // the ceil(q * count)-th smallest value; 0 if empty.
    std::uint64_t valueAt(double q) const;
    std::uint64_t min() const;  // the lowest value of the lowest bucket with a count; 0 if empty
    // The range of buckets touched in this histogram or another since their
    // last clears (lo > hi if neither was).
    std::pair<std::uint32_t, std::uint32_t> touched(const Histogram& other) const {
        return {std::min(lo_, other.lo_), std::max(hi_, other.hi_)};
    }
    std::uint64_t max() const;  // the highest value of the highest bucket with a count; 0 if empty

private:
    Layout layout_;
    std::vector<std::uint64_t> counts_;
    std::uint64_t count_ = 0, sum_ = 0, clamped_ = 0;
    // The buckets touched since the last clear, so clearing and reading
    // walk only those (frame times cluster in a few dozen of thousands).
    std::uint32_t lo_ = UINT32_MAX, hi_ = 0;
    void touch(std::uint32_t i) {
        lo_ = std::min(lo_, i);
        hi_ = std::max(hi_, i);
    }
};

// Timings are recorded in microseconds, up to 2^24 µs (about 17 s); past
// that they are clamped.
constexpr std::uint64_t kMicrosecondsMax = 1ull << 24;
inline std::uint64_t microseconds(double seconds) {
    return seconds <= 0.0 ? 0 : static_cast<std::uint64_t>(seconds * 1e6 + 0.5);
}

constexpr std::size_t kMaxMetrics = 256;
constexpr std::size_t kMaxThreads = 16;
// The minute window: the last 12 complete five-second blocks (placeholders),
// so it lags by up to five seconds.
constexpr std::size_t kBlockSeconds = 5;
constexpr std::size_t kMinuteBlocks = 12;
constexpr long kRunWarmupFrames = 120;      // the run window starts after these (the soak's and --gpu-report's warm-up)

enum class Kind : std::uint8_t { Counter, Gauge, Histogram };
const char* kindName(Kind k);

struct CounterId { std::uint32_t index = UINT32_MAX; };
struct GaugeId { std::uint32_t index = UINT32_MAX; };
struct HistogramId { std::uint32_t index = UINT32_MAX; };

enum class Window : std::uint8_t { Frame, Second, Minute, Run };

class Registry {
public:
    using Clock = std::uint64_t (*)();  // nanoseconds, for the windows; tests pass their own
    explicit Registry(Clock clock = nullptr);
    Registry(const Registry&) = delete;
    Registry& operator=(const Registry&) = delete;
    ~Registry();

    // Registration: once per name (twice is fatal); allocates. Any thread.
    CounterId counter(const char* name, const char* unit);
    GaugeId gauge(const char* name, const char* unit);
    HistogramId histogram(const char* name, const char* unit, std::uint64_t maxValue, std::uint32_t subBuckets);

    // A thread records only after attaching (allocates its slot; recording
    // unattached is fatal). Idempotent.
    void attachThread();

    // Recording: an attached thread; no lock, no allocation.
    void add(CounterId c, std::uint64_t n = 1);
    void set(GaugeId g, double v);  // any thread; the last value wins
    void record(HistogramId h, std::uint64_t v);

    // The frame thread, once a frame: fold every thread's records into the
    // windows. restartRun empties the run window (the warm-up's end).
    void mergeFrame();
    void restartRun();
    std::uint64_t frames() const { return frames_; }          // merges so far
    std::uint64_t runSinceFrame() const { return runSince_; }  // the merge the run window starts after

    // Reads (the frame thread, between merges).
    std::uint64_t value(CounterId c, Window w = Window::Run) const;  // Frame and Run only (Second, Minute: Run)
    std::uint64_t total(CounterId c) const;                         // since registration
    double value(GaugeId g) const;
    const Histogram& window(HistogramId h, Window w) const;

    // The metrics, in registration order.
    std::uint32_t size() const { return count_.load(std::memory_order_acquire); }
    const std::string& name(std::uint32_t i) const;
    const std::string& unit(std::uint32_t i) const;
    Kind kind(std::uint32_t i) const;
    std::optional<std::uint32_t> find(const std::string& name) const;

    // Every metric as JSON (the run window; histograms as [index, count]
    // pairs for buckets with a count, with their layout, so percentiles can
    // be recomputed exactly from the dump).
    std::string dumpJson() const;
    bool dump(const char* path) const;
    // A histogram back from a dump's entry (tests and tools).
    static Histogram histogramFromDump(const std::string& json, const std::string& name);

    // Memory held: the metrics' windows, the threads' slots.
    std::size_t bytes() const;

private:
    struct Metric;
    struct ThreadHistogram;
    struct Slot;
    Slot* slot();
    void stepSecond(Metric& m);
    void stepBlock(Metric& m);
    std::uint32_t add(const char* name, const char* unit, Kind kind, Layout layout);

    Clock clock_;
    std::uint64_t id_;          // tells registries apart in the threads' slot caches
    mutable std::mutex mutex_;  // registration, attaching, merging
    std::array<std::unique_ptr<Metric>, kMaxMetrics> metrics_;
    std::atomic<std::uint32_t> count_{0};
    std::array<std::unique_ptr<Slot>, kMaxThreads> slots_;
    std::atomic<std::uint32_t> slotCount_{0};
    std::uint64_t frames_ = 0, runSince_ = 0;
    std::uint64_t second_ = 0;  // the current second of the windows (clock / 1 s)
};

Registry& registry();  // the engine's

}  // namespace telemetry
