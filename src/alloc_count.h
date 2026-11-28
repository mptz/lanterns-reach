#pragma once
// A heap-allocation counter for one path (versions.md v0.2.6,
// invariant/concurrency/mesh-path-no-allocation): the sandbox replaces the
// global operator new, and counts the allocations made on a thread while a
// Scope is open there. The soak reads the count after its warm-up and at
// the end; steady state must add nothing.

#include <cstdint>

namespace alloc_count {

struct Scope {
    Scope();
    ~Scope();
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
};
// Inside a Scope: growth (a new pool buffer, more staging blocks) is not
// steady state; it is counted apart, as growth events.
struct Growth {
    Growth();
    ~Growth();
    Growth(const Growth&) = delete;
    Growth& operator=(const Growth&) = delete;
};
std::uint64_t growths();  // growth events so far
std::uint64_t count();  // allocations made inside scopes so far, every thread

}  // namespace alloc_count
