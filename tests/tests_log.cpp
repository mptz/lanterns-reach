// Tests: the logger (log.h; versions.md v0.2.7 step a, acceptance 3).
// Each test makes its own Logger with temporary files for its sinks and a
// clock it moves by hand. Registered through sandbox_tests.cpp.

#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "alloc_count.h"
#include "log.h"
#include "test_support.h"

namespace {

using logging::Channel;
using logging::Level;
using logging::Logger;
using logging::Record;
using logging::Site;

std::uint64_t gNowNs = 0;
std::uint64_t testClock() { return gNowNs; }

std::vector<std::string> readLines(std::FILE* f) {
    std::fflush(f);
    std::rewind(f);
    std::vector<std::string> lines;
    std::string line;
    for (int c; (c = std::fgetc(f)) != EOF;) {
        if (c == '\n') {
            lines.push_back(line);
            line.clear();
        } else {
            line.push_back(static_cast<char>(c));
        }
    }
    return lines;
}

struct TestLogger {
    std::FILE* err = std::tmpfile();
    std::FILE* file = std::tmpfile();
    std::unique_ptr<Logger> log;
    TestLogger() {
        gNowNs = 0;
        log = std::make_unique<Logger>(err, testClock);
        log->attachFile(file);
    }
    ~TestLogger() {
        log.reset();
        std::fclose(err);
        std::fclose(file);
    }
};

// A record is made only at or above its channel's threshold.
void testLevels() {
    TestLogger t;
    Site site{"test", 1};
    CHECK(!t.log->enabled(Channel::Render, Level::Debug) && t.log->enabled(Channel::Render, Level::Info));
    t.log->write(site, Channel::Render, Level::Debug, "below");
    CHECK(t.log->written() == 0);
    t.log->write(site, Channel::Render, Level::Info, "at %d", 1);
    CHECK(t.log->written() == 1);
    t.log->setThreshold(Channel::Render, Level::Warn);
    t.log->write(site, Channel::Render, Level::Info, "below now");
    t.log->write(site, Channel::Mesh, Level::Info, "another channel");
    t.log->write(site, Channel::Render, Level::Error, "above");
    CHECK(t.log->written() == 3);
    t.log->setThreshold(Channel::Mesh, Level::Trace);
    t.log->write(site, Channel::Mesh, Level::Trace, "trace");
    CHECK(t.log->written() == 4);
    const std::vector<std::string> err = readLines(t.err);
    CHECK(err.size() == 4);
    CHECK(err.size() == 4 && err[0] == "[sandbox] at 1" && err[2] == "[sandbox] error: above");
}

// A message longer than a record continues in more records; past
// kMaxRecordsPerMessage it is cut and marked.
void testTruncation() {
    TestLogger t;
    Site site{"test", 1};
    const std::string two(logging::kMessageBytes + 1, 'a');
    t.log->write(site, Channel::Engine, Level::Info, "%s", two.c_str());
    Record r[logging::kMaxRecordsPerMessage];
    CHECK(t.log->tail(r, 2) == 2);
    CHECK(r[0].part == 0 && r[0].more && r[0].length == logging::kMessageBytes);
    CHECK(r[1].part == 1 && !r[1].more && r[1].length == 1 && !r[1].truncated);
    const std::string cap(logging::kMaxRecordsPerMessage * logging::kMessageBytes, 'b');
    const std::string longer = cap + "cut off";
    t.log->write(site, Channel::Engine, Level::Info, "%s", longer.c_str());
    CHECK(t.log->written() == 2 + logging::kMaxRecordsPerMessage);
    CHECK(t.log->tail(r, logging::kMaxRecordsPerMessage) == logging::kMaxRecordsPerMessage);
    CHECK(r[0].part == 0 && r[logging::kMaxRecordsPerMessage - 1].truncated && !r[logging::kMaxRecordsPerMessage - 1].more);
    const std::vector<std::string> err = readLines(t.err);
    CHECK(err.size() == 2);
    CHECK(err.size() == 2 && err[0] == "[sandbox] " + two);
    CHECK(err.size() == 2 && err[1] == "[sandbox] " + cap + " [truncated]");
}

// The ring keeps the newest kRingRecords records.
void testRingWraps() {
    TestLogger t;
    Site site{"test", 1};
    const std::uint64_t n = logging::kRingRecords + 904;
    for (std::uint64_t i = 1; i <= n; ++i) {
        gNowNs = i * 1'000'000'000ull;  // one a second: under the rate limit
        t.log->write(site, Channel::World, Level::Info, "line %llu", static_cast<unsigned long long>(i));
    }
    std::vector<Record> r(logging::kRingRecords);
    CHECK(t.log->tail(r.data(), r.size()) == logging::kRingRecords);
    CHECK(r.front().sequence == n - logging::kRingRecords + 1 && r.back().sequence == n);
    CHECK(std::string(r.back().text, r.back().length) == "line " + std::to_string(n));
    // The file wasn't pumped: it reports what it lost, then holds the rest.
    t.log->pump();
    const std::vector<std::string> file = readLines(t.file);
    CHECK(file.size() == logging::kRingRecords + 1);
    CHECK(!file.empty() && file.front().find("904 record(s) lost") != std::string::npos);
}

// A site over the limit is suppressed, and says how many lines it dropped:
// before its next line in a later second, or at a pump once its second is over.
void testRateLimit() {
    TestLogger t;
    Site a{"a.cpp", 10}, b{"b.cpp", 20};
    gNowNs = 5'000'000'000ull;
    for (int i = 0; i < 30; ++i) t.log->write(a, Channel::Input, Level::Info, "a %d", i);
    for (int i = 0; i < 25; ++i) t.log->write(b, Channel::Input, Level::Info, "b %d", i);
    CHECK(t.log->written() == 2 * logging::kSiteLinesPerSecond);
    t.log->pump();  // the same second: nothing to report yet
    CHECK(t.log->written() == 2 * logging::kSiteLinesPerSecond);
    gNowNs = 6'200'000'000ull;
    t.log->write(a, Channel::Input, Level::Info, "a again");  // its summary comes first
    CHECK(t.log->written() == 2 * logging::kSiteLinesPerSecond + 2);
    t.log->pump();  // b's second is over: its summary
    CHECK(t.log->written() == 2 * logging::kSiteLinesPerSecond + 3);
    const std::vector<std::string> err = readLines(t.err);
    const std::size_t base = 2 * logging::kSiteLinesPerSecond;
    CHECK(err.size() == base + 3);
    CHECK(err.size() == base + 3 && err[base] == "[sandbox] warning: suppressed 10 line(s) from a.cpp:10 (over 20 a second)");
    CHECK(err.size() == base + 3 && err[base + 1] == "[sandbox] a again");
    CHECK(err.size() == base + 3 && err[base + 2] == "[sandbox] warning: suppressed 5 line(s) from b.cpp:20 (over 20 a second)");
    t.log->pump();  // reported once
    CHECK(t.log->written() == base + 3);
}

// The file holds what stderr held, each line with its time, frame, thread,
// level and channel.
void testFileMatchesStderr() {
    TestLogger t;
    Site site{"test", 1};
    t.log->setFrame(7);
    t.log->write(site, Channel::Render, Level::Info, "plain %s", "line");
    t.log->write(site, Channel::Scenario, Level::Warn, "a warning");
    t.log->write(site, Channel::Assets, Level::Error, "an error");
    t.log->write(site, Channel::Vulkan, Level::Error, "a validation message");
    const std::string longer(3 * logging::kMessageBytes + 17, 'x');
    t.log->write(site, Channel::Mesh, Level::Info, "%s", longer.c_str());
    t.log->pump();
    const std::vector<std::string> err = readLines(t.err), file = readLines(t.file);
    CHECK(err.size() == 5 && file.size() == 5);
    if (err.size() != 5 || file.size() != 5) return;
    const char* prefixes[] = {"[sandbox] ", "[sandbox] warning: ", "[sandbox] error: ", "[vulkan ERROR] ", "[sandbox] "};
    const char* fields[] = {"info  render", "warn  scenario", "error assets", "error vulkan", "info  mesh"};
    for (std::size_t i = 0; i < 5; ++i) {
        CHECK(err[i].rfind(prefixes[i], 0) == 0);
        const std::string message = err[i].substr(std::strlen(prefixes[i]));
        CHECK(file[i].size() > message.size() && file[i].compare(file[i].size() - message.size(), message.size(), message) == 0);
        CHECK(file[i].find(" f7 ") != std::string::npos && file[i].find(fields[i]) != std::string::npos);
    }
}

// Nothing on the logging path allocates: formatting, records, continuation,
// truncation, suppression, its report and the file sink.
void testNoAllocation() {
    TestLogger t;
    Site site{"test", 1}, busy{"busy", 2};
    t.log->write(site, Channel::Engine, Level::Info, "warm %d", 0);  // the files' first writes set up their buffers
    t.log->pump();
    const std::string longer(logging::kMaxRecordsPerMessage * logging::kMessageBytes + 100, 'z');
    const std::uint64_t before = alloc_count::count();
    {
        alloc_count::Scope scope;
        for (int i = 0; i < 100; ++i) t.log->write(site, Channel::Engine, Level::Info, "line %d of %s, %.3f", i, "many", 1.5);
        t.log->write(site, Channel::Engine, Level::Info, "%s", longer.c_str());
        for (int i = 0; i < 50; ++i) t.log->write(busy, Channel::Engine, Level::Info, "busy %d", i);
        gNowNs += 2'000'000'000ull;
        t.log->pump();
    }
    CHECK(alloc_count::count() == before);
}

}  // namespace

void runLogTests() {
    testLevels();
    testTruncation();
    testRingWraps();
    testRateLimit();
    testFileMatchesStderr();
    testNoAllocation();
}
