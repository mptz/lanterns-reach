#pragma once
// The telemetry registry (versions.md v0.2.7 step b, v0.2.18 b;
// engine/telemetry): named counters (monotonic), gauges (last value) and
// stats, registered once by name with a unit. Any thread that has attached
// records without locking or allocating, into its own slot; the frame thread
// merges the slots once a frame into windows: this frame, the last second and
// the run (since the warm-up). Headless runs dump everything as JSON
// (--dump-telemetry FILE).
//
// A stat (proposals/stats.md, v0.2.18 b) keeps, per window, the count, sum,
// min, max and sum of squares of its values, so their mean and standard
// deviation, exactly: values are integers (microseconds, bytes, counts;
// fractions scaled first, e.g. per mille), and the sum of squares is 128-bit.
// A stat may have up to kMaxLimits thresholds, given at registration, each
// counting the values over it. No percentiles: nothing stores the values.
// The merger also keeps each stat's exponentially weighted mean and standard
// deviation, by time (kNowTauSeconds), for F1's "now"; they aren't dumped.

#include <array>
#include <atomic>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace telemetry {

__extension__ typedef unsigned __int128 Uint128;  // the sums of squares (exact for 64-bit values' squares)

constexpr std::size_t kMaxLimits = 4;

// A stat's thresholds: a value over at[i] counts toward over(i).
struct Limits {
    std::array<std::uint64_t, kMaxLimits> at{};
    std::uint32_t size = 0;
    static Limits of(std::initializer_list<std::uint64_t> values);  // fatal past kMaxLimits
};

// The statistics of a window's values.
class Summary {
public:
    void record(std::uint64_t v, const Limits& limits = {});
    void merge(const Summary& other);
    void clear() { *this = Summary(); }
    // The merger's: a thread's values since its last merge.
    void add(std::uint64_t count, std::uint64_t sum, Uint128 sumSq, std::uint64_t min, std::uint64_t max,
             const std::array<std::uint64_t, kMaxLimits>& over);

    std::uint64_t count() const { return count_; }
    std::uint64_t sum() const { return sum_; }
    Uint128 sumSquares() const { return sumSq_; }
    std::uint64_t min() const { return count_ ? min_ : 0; }  // 0 if empty
    std::uint64_t max() const { return max_; }               // 0 if empty
    double mean() const { return count_ ? static_cast<double>(sum_) / static_cast<double>(count_) : 0.0; }
    double variance() const;  // the population variance of the values; 0 if fewer than 2
    double stddev() const;
    std::uint64_t over(std::size_t i) const { return over_[i]; }  // values over the stat's i-th limit

private:
    std::uint64_t count_ = 0, sum_ = 0, min_ = UINT64_MAX, max_ = 0;
    Uint128 sumSq_ = 0;
    std::array<std::uint64_t, kMaxLimits> over_{};
};

// Timings are recorded in microseconds.
inline std::uint64_t microseconds(double seconds) {
    return seconds <= 0.0 ? 0 : static_cast<std::uint64_t>(seconds * 1e6 + 0.5);
}

constexpr std::size_t kMaxMetrics = 256;
constexpr std::size_t kMaxThreads = 16;
constexpr long kRunWarmupFrames = 120;  // the run window starts after these (the soak's and --gpu-report's warm-up)
// The exponential weights' time constant (proposals/stats.md, section 6):
// a value's weight falls to 1/e after it, to half after 0.35 s; about what
// a 1-second window's mean carries, updated smoothly (owner, 2026-12-19).
constexpr double kNowTauSeconds = 0.5;

enum class Kind : std::uint8_t { Counter, Gauge, Stat };
const char* kindName(Kind k);

struct CounterId { std::uint32_t index = UINT32_MAX; };
struct GaugeId { std::uint32_t index = UINT32_MAX; };
struct StatId { std::uint32_t index = UINT32_MAX; };

enum class Window : std::uint8_t { Frame, Second, Run };

class Registry {
public:
    using Clock = std::uint64_t (*)();  // nanoseconds, for the windows and the EWMA; tests pass their own
    explicit Registry(Clock clock = nullptr);
    Registry(const Registry&) = delete;
    Registry& operator=(const Registry&) = delete;
    ~Registry();

    // Registration: once per name (twice is fatal); allocates. Any thread.
    CounterId counter(const char* name, const char* unit);
    GaugeId gauge(const char* name, const char* unit);
    StatId stat(const char* name, const char* unit, std::initializer_list<std::uint64_t> limits = {});

    // A thread records only after attaching (allocates its slot; recording
    // unattached is fatal). Idempotent.
    void attachThread();

    // Recording: an attached thread; no lock, no allocation.
    void add(CounterId c, std::uint64_t n = 1);
    void set(GaugeId g, double v);  // any thread; the last value wins
    void record(StatId s, std::uint64_t v);

    // The frame thread, once a frame: fold every thread's records into the
    // windows and the EWMAs. restartRun empties the run window (the
    // warm-up's end).
    void mergeFrame();
    void restartRun();
    std::uint64_t frames() const { return frames_; }  // merges so far

    // Reads (the frame thread, between merges).
    std::uint64_t value(CounterId c, Window w = Window::Run) const;  // Frame and Run only (Second: Run)
    std::uint64_t total(CounterId c) const;                         // since registration
    double value(GaugeId g) const;
    const Summary& window(StatId s, Window w) const;
    const Limits& limits(StatId s) const;
    // The exponentially weighted mean and standard deviation of the stat's
    // values, each weighted e^(−age/τ): every value counts, and with none
    // for a while both stay put (0 until its first value).
    double now(StatId s) const;
    double nowStddev(StatId s) const;
    bool hasNow(StatId s) const;  // whether it has had a value

    // The metrics, in registration order.
    std::uint32_t size() const { return count_.load(std::memory_order_acquire); }
    const std::string& name(std::uint32_t i) const;
    const std::string& unit(std::uint32_t i) const;
    Kind kind(std::uint32_t i) const;
    std::optional<std::uint32_t> find(const std::string& name) const;

    // Every metric as JSON (the run window; a stat's count, sum, min, max,
    // mean, standard deviation and its limits' counts).
    std::string dumpJson() const;
    bool dump(const char* path) const;

    // Memory held: the metrics' windows, the threads' slots.
    std::size_t bytes() const;

private:
    struct Metric;
    struct ThreadStat;
    struct Slot;
    Slot* slot();
    std::uint32_t add(const char* name, const char* unit, Kind kind, const Limits& limits);

    Clock clock_;
    std::uint64_t id_;          // tells registries apart in the threads' slot caches
    mutable std::mutex mutex_;  // registration, attaching, merging
    std::array<std::unique_ptr<Metric>, kMaxMetrics> metrics_;
    std::atomic<std::uint32_t> count_{0};
    std::array<std::unique_ptr<Slot>, kMaxThreads> slots_;
    std::atomic<std::uint32_t> slotCount_{0};
    std::uint64_t frames_ = 0, runSince_ = 0;
    std::uint64_t second_ = 0;  // the current second of the windows (clock / 1 s)
    std::uint64_t lastMergeNs_ = 0;  // for the exponential weights' decay (0: no merge yet)
};

Registry& registry();  // the engine's

}  // namespace telemetry
