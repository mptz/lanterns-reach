#pragma once
// Fatal checks that stay on in every build (data/cheap-invariants): a broken
// invariant aborts rather than corrupting the world. The report (log.h)
// names the check, the message, the source location, the frame and the
// thread, on stderr and in the log file (versions.md v0.2.7 step a). Tests
// install a handler that throws, so "this check fires" is testable
// in-process.

#include <source_location>
#include <stdexcept>

#include "log.h"

using FatalHandler = void (*)(const char* what);

inline FatalHandler& fatalHandler() {
    static FatalHandler handler = nullptr;
    return handler;
}

[[noreturn]] inline void fatalCheck(const char* check, const char* what, const std::source_location& where) {
    if (FatalHandler h = fatalHandler()) h(what);  // may throw (tests only)
    logging::fatalReport(check, what, where);
}

[[noreturn]] inline void fatal(const char* what, const std::source_location& where = std::source_location::current()) {
    fatalCheck(nullptr, what, where);
}

struct FatalError : std::runtime_error {
    using std::runtime_error::runtime_error;
};
inline void throwingFatalHandler(const char* what) { throw FatalError(what); }

#define FATAL_UNLESS(cond, what)                                                   \
    do {                                                                           \
        if (!(cond)) fatalCheck(#cond, what, std::source_location::current());     \
    } while (0)
