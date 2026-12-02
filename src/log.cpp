#include "log.h"

#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <new>
#include <thread>

#include "profiling.h"

namespace logging {

namespace {

std::uint64_t steadyNs() {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

constexpr std::size_t kMessageCap = kMaxRecordsPerMessage * kMessageBytes;
constexpr std::size_t kLineCap = kMessageCap + 64;  // a message, its prefix, the truncation mark and the newline
constexpr char kTruncatedMark[] = " [truncated]";

std::atomic<std::uint32_t> gNextThread{0};
thread_local std::uint32_t tThread = gNextThread.fetch_add(1);
thread_local char tThreadName[16] = "";

}  // namespace

const char* levelName(Level l) {
    switch (l) {
        case Level::Trace: return "trace";
        case Level::Debug: return "debug";
        case Level::Info: return "info";
        case Level::Warn: return "warn";
        case Level::Error: return "error";
    }
    return "?";
}

const char* channelName(Channel c) {
    switch (c) {
        case Channel::Engine: return "engine";
        case Channel::Render: return "render";
        case Channel::Vulkan: return "vulkan";
        case Channel::Mesh: return "mesh";
        case Channel::World: return "world";
        case Channel::Input: return "input";
        case Channel::Scenario: return "scenario";
        case Channel::Assets: return "assets";
        case Channel::Worldgen: return "worldgen";
    }
    return "?";
}

std::uint32_t threadId() { return tThread; }
void setThreadName(const char* name) {
    std::strncpy(tThreadName, name, sizeof tThreadName - 1);
    tThreadName[sizeof tThreadName - 1] = '\0';
}
const char* threadName() { return tThreadName; }

Logger::Logger(std::FILE* stderrSink, Clock clock) : stderr_(stderrSink), clock_(clock ? clock : steadyNs) {
    start_ = clock_();
    for (auto& t : threshold_) t.store(static_cast<std::uint8_t>(Level::Info));
}

Logger::~Logger() {
    drain();
    if (ownsFile_ && file_) std::fclose(file_);
}

bool Logger::openFile(const char* path) {
    std::FILE* f = std::fopen(path, "w");
    if (!f) return false;
    std::lock_guard lock(fileMutex_);
    if (ownsFile_ && file_) std::fclose(file_);
    file_ = f;
    ownsFile_ = true;
    return true;
}

bool Logger::attachFile(std::FILE* f) {
    std::lock_guard lock(fileMutex_);
    if (ownsFile_ && file_) std::fclose(file_);
    file_ = f;
    ownsFile_ = false;
    return f != nullptr;
}

void Logger::write(Site& site, Channel c, Level l, const char* fmt, ...) {
    char buf[kMessageCap + 1];
    va_list args;
    va_start(args, fmt);
    const int n = std::vsnprintf(buf, sizeof buf, fmt, args);
    va_end(args);
    if (n < 0) return;
    const auto want = static_cast<std::size_t>(n);
    record(&site, c, l, buf, std::min(want, kMessageCap), want > kMessageCap, false);
}

void Logger::writeText(Site& site, Channel c, Level l, const char* text, std::size_t length) {
    record(&site, c, l, text, std::min(length, kMessageCap), length > kMessageCap, false);
}

void Logger::writeBare(Channel c, Level l, const char* text) {
    const std::size_t length = std::strlen(text);
    record(nullptr, c, l, text, std::min(length, kMessageCap), length > kMessageCap, true);
}

void Logger::record(Site* site, Channel c, Level l, const char* text, std::size_t length, bool truncated, bool bare) {
    if (!enabled(c, l)) return;
    const std::uint64_t now = clock_() - start_;
    const auto second = static_cast<std::int64_t>(now / 1'000'000'000ull);
    char summary[kMessageBytes];
    std::size_t summaryLength = 0;
    {
        std::lock_guard lock(mutex_);
        if (site) {
            if (site->second != second) {
                if (site->dropped > 0) {  // the site's suppressed second is over: say so before its next line
                    const int m = std::snprintf(summary, sizeof summary, "suppressed %u line(s) from %s:%d (over %u a second)",
                                                site->dropped, site->file, site->line, kSiteLinesPerSecond);
                    summaryLength = std::min(static_cast<std::size_t>(std::max(m, 0)), sizeof summary - 1);
                    emitLocked(c, Level::Warn, summary, summaryLength, false, now);
                    site->dropped = 0;
                }
                site->second = second;
                site->count = 0;
            }
            if (++site->count > kSiteLinesPerSecond) {
                ++site->dropped;
                if (!site->listed && dropSiteCount_ < dropSites_.size()) {
                    dropSites_[dropSiteCount_++] = site;
                    site->listed = true;
                }
                return;
            }
        }
        emitLocked(c, l, text, length, truncated, now);
    }
    if (summaryLength > 0) printStderr(c, Level::Warn, summary, summaryLength, false, false);
    printStderr(c, l, text, length, truncated, bare);
    if (l > Level::Info) TracyMessageC(text, length, l == Level::Error ? 0xff4040 : 0xffc040);  // warnings and errors, in Tracy too
}

void Logger::emitLocked(Channel c, Level l, const char* text, std::size_t length, bool truncated, std::uint64_t timeNs) {
    const std::int64_t frame = frame_.load(std::memory_order_relaxed);
    std::size_t offset = 0;
    std::uint8_t part = 0;
    do {
        Record& r = ring_[(next_ - 1) % kRingRecords];
        const std::size_t n = std::min(length - offset, kMessageBytes);
        r.sequence = next_++;
        r.timeNs = timeNs;
        r.frame = frame;
        r.thread = tThread;
        r.level = l;
        r.channel = c;
        r.part = part++;
        r.length = static_cast<std::uint8_t>(n);
        std::memcpy(r.text, text + offset, n);
        offset += n;
        r.more = offset < length;
        r.truncated = !r.more && truncated;
    } while (offset < length);
}

void Logger::printStderr(Channel c, Level l, const char* text, std::size_t length, bool truncated, bool bare) {
    if (!stderr_) return;
    char line[kLineCap];
    int p = 0;
    if (c == Channel::Vulkan)
        p = std::snprintf(line, sizeof line, "[vulkan %s] ", l == Level::Error ? "ERROR" : l == Level::Warn ? "warning" : "info");
    else
        p = std::snprintf(line, sizeof line, "[beacon] %s",
                          bare ? "" : l == Level::Error ? "error: " : l == Level::Warn ? "warning: " : "");
    auto n = static_cast<std::size_t>(std::max(p, 0));
    std::memcpy(line + n, text, length);
    n += length;
    if (truncated) {
        std::memcpy(line + n, kTruncatedMark, sizeof kTruncatedMark - 1);
        n += sizeof kTruncatedMark - 1;
    }
    line[n++] = '\n';
    std::fwrite(line, 1, n, stderr_);  // one write a line, so threads' lines don't interleave
}

void Logger::pump() {
    const std::uint64_t now = clock_() - start_;
    const auto second = static_cast<std::int64_t>(now / 1'000'000'000ull);
    // Sites that dropped lines in a second now over and haven't logged since.
    char summaries[8][kMessageBytes];
    Channel channels[8];
    std::size_t lengths[8];
    std::size_t count = 0;
    {
        std::lock_guard lock(mutex_);
        std::size_t kept = 0;
        for (std::size_t i = 0; i < dropSiteCount_; ++i) {
            Site* s = dropSites_[i];
            if (s->dropped > 0 && s->second < second && count < 8) {
                const int m = std::snprintf(summaries[count], kMessageBytes, "suppressed %u line(s) from %s:%d (over %u a second)",
                                            s->dropped, s->file, s->line, kSiteLinesPerSecond);
                lengths[count] = std::min(static_cast<std::size_t>(std::max(m, 0)), kMessageBytes - 1);
                channels[count] = Channel::Engine;
                emitLocked(channels[count], Level::Warn, summaries[count], lengths[count], false, now);
                ++count;
                s->dropped = 0;
                s->listed = false;
            } else if (s->dropped > 0) {
                dropSites_[kept++] = s;
            } else {
                s->listed = false;
            }
        }
        dropSiteCount_ = kept;
    }
    for (std::size_t i = 0; i < count; ++i) printStderr(channels[i], Level::Warn, summaries[i], lengths[i], false, false);
    drain();
}

void Logger::drain() {
    std::lock_guard fileLock(fileMutex_);
    if (!file_) return;
    ZoneScopedN("log flush");
    constexpr std::size_t kBatch = 32;
    Record batch[kBatch];
    bool continuing = false;  // the last record written left its message open
    for (;;) {
        std::size_t n = 0;
        std::uint64_t lost = 0;
        {
            std::lock_guard lock(mutex_);
            if (next_ - fileNext_ > kRingRecords) {  // the ring wrapped past records the file hadn't written
                lost = next_ - kRingRecords - fileNext_;
                fileNext_ = next_ - kRingRecords;
            }
            while (n < kBatch && fileNext_ < next_) batch[n++] = ring_[(fileNext_++ - 1) % kRingRecords];
        }
        if (lost > 0) {
            if (continuing) std::fputc('\n', file_);
            continuing = false;
            std::fprintf(file_, "(%llu record(s) lost: the ring wrapped before the file caught up)\n",
                         static_cast<unsigned long long>(lost));
        }
        if (n == 0) break;
        for (std::size_t i = 0; i < n; ++i) {
            const Record& r = batch[i];
            if (r.part == 0 || !continuing) {
                if (continuing) std::fputc('\n', file_);
                std::fprintf(file_, "%11.6f f%-6lld t%-2u %-5s %-8s %s", static_cast<double>(r.timeNs) * 1e-9,
                             static_cast<long long>(r.frame), r.thread, levelName(r.level), channelName(r.channel),
                             r.part == 0 ? "" : "[continued] ");
            }
            std::fwrite(r.text, 1, r.length, file_);
            if (r.truncated) std::fputs(kTruncatedMark, file_);
            continuing = r.more;
            if (!r.more) std::fputc('\n', file_);
        }
    }
    if (continuing) std::fputc('\n', file_);
    std::fflush(file_);
}

std::size_t Logger::tail(Record* out, std::size_t n) const {
    std::lock_guard lock(mutex_);
    const std::uint64_t have = std::min<std::uint64_t>(next_ - 1, kRingRecords);
    const std::size_t count = static_cast<std::size_t>(std::min<std::uint64_t>(have, n));
    for (std::size_t i = 0; i < count; ++i) out[i] = ring_[(next_ - 1 - count + i) % kRingRecords];
    return count;
}

std::uint64_t Logger::written() const {
    std::lock_guard lock(mutex_);
    return next_ - 1;
}

void Logger::flushForFatal() {
    drain();
    if (stderr_) std::fflush(stderr_);
}

Logger& logger() {
    // Never destroyed: lines logged from static destructors still work. The
    // engine pumps it before exiting.
    alignas(Logger) static unsigned char storage[sizeof(Logger)];
    static Logger* const instance = new (storage) Logger();
    return *instance;
}

void fatalReport(const char* check, const char* what, const std::source_location& where) {
    static std::atomic<bool> reporting{false};
    if (reporting.exchange(true)) {  // another thread is reporting: let it finish
        std::this_thread::sleep_for(std::chrono::seconds(5));
        std::abort();
    }
    Logger& log = logger();
    char line[kMessageCap];
    std::snprintf(line, sizeof line, "FATAL: %s", what);
    log.writeBare(Channel::Engine, Level::Error, line);
    if (check) {
        std::snprintf(line, sizeof line, "  check: %s", check);
        log.writeBare(Channel::Engine, Level::Error, line);
    }
    std::snprintf(line, sizeof line, "  at %s:%u in %s", where.file_name(), static_cast<unsigned>(where.line()),
                  where.function_name());
    log.writeBare(Channel::Engine, Level::Error, line);
    const char* name = threadName();
    std::snprintf(line, sizeof line, "  frame %lld, thread %u%s%s%s", static_cast<long long>(log.frame()), threadId(),
                  name[0] ? " (" : "", name, name[0] ? ")" : "");
    log.writeBare(Channel::Engine, Level::Error, line);
    log.flushForFatal();
    std::abort();
}

}  // namespace logging
