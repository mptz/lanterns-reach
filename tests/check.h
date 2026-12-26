#pragma once
// Minimal in-house test macro (deps/testing): no framework. A failed CHECK
// prints its location and expression and marks the run failed; the test
// executable's exit status is the number of failures (capped).

#include <chrono>
#include <cstdio>
#include <cstdlib>

namespace check {
inline int& failures() {
    static int n = 0;
    return n;
}
inline int& expected() {  // expected failures seen (EXPECT_UNTIL)
    static int n = 0;
    return n;
}
}  // namespace check

// Variadic so brace-initializers with commas (CellPos{1, 2, 3}) need no
// extra parentheses.
#define CHECK(...)                                                                        \
    do {                                                                                  \
        if (!(__VA_ARGS__)) {                                                             \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #__VA_ARGS__); \
            ++check::failures();                                                          \
        }                                                                                 \
    } while (0)

// An expected failure (v0.2.16: the cases written before the fix): the
// behaviour wanted, known not to hold until `step`. It fails the run if it
// holds, so it is made a CHECK in the step that fixes it.
#define EXPECT_UNTIL(step, ...)                                                                               \
    do {                                                                                                      \
        if (__VA_ARGS__) {                                                                                    \
            std::fprintf(stderr, "%s:%d: now holds, expected to fail until %s (make it a CHECK): %s\n", __FILE__, \
                         __LINE__, step, #__VA_ARGS__);                                                       \
            ++check::failures();                                                                              \
        } else {                                                                                              \
            ++check::expected();                                                                              \
        }                                                                                                     \
    } while (0)

// A test function run and timed (v0.2.26: ctest's time): with
// BEACON_TEST_TIMES set, each one's seconds printed, for finding the slow.
#define TIMED(fn)                                                                                    \
    do {                                                                                             \
        const auto t0_ = std::chrono::steady_clock::now();                                           \
        fn();                                                                                        \
        if (std::getenv("BEACON_TEST_TIMES"))                                                        \
            std::printf("  time %8.2f s  %s\n",                                                     \
                        std::chrono::duration<double>(std::chrono::steady_clock::now() - t0_).count(), #fn); \
    } while (0)
