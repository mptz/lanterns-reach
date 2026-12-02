#pragma once
// The logger (versions.md v0.2.7 step a, engine/telemetry): levels and
// per-subsystem channels, fixed-size records in an in-memory ring, a stderr
// sink written as each record is made and a file sink (--log FILE) written
// from the ring by the frame thread between frames, rate limiting per call
// site, and the fatal-check report. Every line the engine prints goes
// through here (acceptance 7).
//
//   LOG_INFO(Render, "GPU: %s", name);      // printf format, checked
//   LOG_WARN(Scenario, "...");  LOG_ERROR(Assets, "...");  LOG_DEBUG / LOG_TRACE
//
// A call below its channel's threshold costs a load and a branch. A call
// above it formats into a stack buffer and copies the text into the ring
// under a short lock; nothing on the logging path allocates. A message
// longer than one record continues in up to kMaxRecordsPerMessage records
// (validation messages run to a kilobyte or more); past that it is cut and
// marked as truncated. The stderr lines are the ones the engine printed
// before v0.2.7 ("[beacon] ...", "[beacon] warning: ...", "[vulkan ERROR]
// ..."); the file adds the time, frame, thread, level and channel.

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <source_location>

namespace logging {

enum class Level : std::uint8_t { Trace, Debug, Info, Warn, Error };
enum class Channel : std::uint8_t { Engine, Render, Vulkan, Mesh, World, Input, Scenario, Assets, Worldgen };
constexpr std::size_t kChannelCount = 9;

const char* levelName(Level l);
const char* channelName(Channel c);

// Placeholders (versions.md v0.2.7 stand-ins).
constexpr std::size_t kRingRecords = 4096;
constexpr std::size_t kMessageBytes = 240;
constexpr std::size_t kMaxRecordsPerMessage = 8;  // a message up to 1,920 bytes stays whole
constexpr std::uint32_t kSiteLinesPerSecond = 20;

struct Record {
    std::uint64_t sequence = 0;  // 1, 2, ... in the order written
    std::uint64_t timeNs = 0;    // since the logger started
    std::int64_t frame = -1;     // -1: before the first frame
    std::uint32_t thread = 0;
    Level level = Level::Info;
    Channel channel = Channel::Engine;
    std::uint8_t part = 0;        // 0 for a message's first record, 1, 2, ... for its continuations
    bool more = false;            // another record of this message follows
    bool truncated = false;       // the message was cut after this record
    std::uint8_t length = 0;      // bytes of text
    char text[kMessageBytes];
};

// One per call site (a function-local static in the macros); its rate limit
// is kept under the logger's lock.
struct Site {
    const char* file;
    int line;
    std::int64_t second = -1;
    std::uint32_t count = 0;
    std::uint32_t dropped = 0;
    bool listed = false;  // in the logger's list of sites with drops to report
    constexpr Site(const char* f, int l) : file(f), line(l) {}
};

class Logger {
public:
    using Clock = std::uint64_t (*)();  // nanoseconds; tests pass their own
    explicit Logger(std::FILE* stderrSink = stderr, Clock clock = nullptr);
    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;
    ~Logger();

    bool enabled(Channel c, Level l) const {
        return static_cast<std::uint8_t>(l) >= threshold_[static_cast<std::size_t>(c)].load(std::memory_order_relaxed);
    }
    void setThreshold(Channel c, Level l) { threshold_[static_cast<std::size_t>(c)].store(static_cast<std::uint8_t>(l)); }
    void setStderrSink(std::FILE* f) { stderr_ = f; }

    // The file sink; false if it can't be opened. Records already in the
    // ring are written at the next pump.
    bool openFile(const char* path);
    bool attachFile(std::FILE* f);  // tests: a file the caller owns
    void setFrame(std::int64_t frame) { frame_.store(frame, std::memory_order_relaxed); }
    std::int64_t frame() const { return frame_.load(std::memory_order_relaxed); }

    void write(Site& site, Channel c, Level l, const char* fmt, ...) __attribute__((format(printf, 5, 6)));
    void writeText(Site& site, Channel c, Level l, const char* text, std::size_t length);

    // Between frames, on the frame thread: report sites whose drops are
    // over, then write the ring's new records to the file.
    void pump();

    // The newest n records (oldest first); returns how many were copied.
    std::size_t tail(Record* out, std::size_t n) const;
    std::uint64_t written() const;  // records written so far

    // The fatal report's last step: everything to the file, then flush.
    void flushForFatal();

    // The fatal report's lines: no rate limit and no level prefix on stderr.
    void writeBare(Channel c, Level l, const char* text);

private:
    void record(Site* site, Channel c, Level l, const char* text, std::size_t length, bool truncated, bool bare);
    void emitLocked(Channel c, Level l, const char* text, std::size_t length, bool truncated, std::uint64_t timeNs);
    void printStderr(Channel c, Level l, const char* text, std::size_t length, bool truncated, bool bare);
    void drain();

    std::FILE* stderr_;
    std::FILE* file_ = nullptr;
    bool ownsFile_ = false;
    Clock clock_;
    std::uint64_t start_;
    std::array<std::atomic<std::uint8_t>, kChannelCount> threshold_;
    std::atomic<std::int64_t> frame_{-1};
    mutable std::mutex mutex_;  // the ring, the sequence numbers and the sites' rate limits
    std::mutex fileMutex_;      // the file sink (pump and the fatal report)
    std::uint64_t next_ = 1;        // the next record's sequence
    std::uint64_t fileNext_ = 1;    // the next sequence the file sink writes
    std::array<Record, kRingRecords> ring_{};
    std::array<Site*, 64> dropSites_{};
    std::size_t dropSiteCount_ = 0;
};

Logger& logger();  // the engine's

// The calling thread's number (0 for the first to log, in practice main)
// and name, shown in the file and in fatal reports.
std::uint32_t threadId();
void setThreadName(const char* name);
const char* threadName();

// The fatal-check report (fatal.h): the check, the message, the source
// location, the frame and the thread, to stderr and the file; then abort.
[[noreturn]] void fatalReport(const char* check, const char* what, const std::source_location& where);

}  // namespace logging

#define LOG_AT(level, channel, ...)                                                       \
    do {                                                                                  \
        if (::logging::logger().enabled(channel, level)) {                                \
            static constinit ::logging::Site logSite_{__FILE__, __LINE__};                \
            ::logging::logger().write(logSite_, channel, level, __VA_ARGS__);             \
        }                                                                                 \
    } while (0)
#define LOG_TRACE(ch, ...) LOG_AT(::logging::Level::Trace, ::logging::Channel::ch, __VA_ARGS__)
#define LOG_DEBUG(ch, ...) LOG_AT(::logging::Level::Debug, ::logging::Channel::ch, __VA_ARGS__)
#define LOG_INFO(ch, ...) LOG_AT(::logging::Level::Info, ::logging::Channel::ch, __VA_ARGS__)
#define LOG_WARN(ch, ...) LOG_AT(::logging::Level::Warn, ::logging::Channel::ch, __VA_ARGS__)
#define LOG_ERROR(ch, ...) LOG_AT(::logging::Level::Error, ::logging::Channel::ch, __VA_ARGS__)
