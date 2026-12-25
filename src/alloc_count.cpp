#include "alloc_count.h"

#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <new>

namespace {
std::atomic<std::uint64_t> gCount{0};
thread_local int tDepth = 0;

[[maybe_unused]] void* allocate(std::size_t size, std::size_t align) {
    if (tDepth > 0) gCount.fetch_add(1, std::memory_order_relaxed);
    if (size == 0) size = 1;
    void* p = align <= alignof(std::max_align_t) ? std::malloc(size) : std::aligned_alloc(align, (size + align - 1) / align * align);
    if (!p) throw std::bad_alloc();
    return p;
}
}  // namespace

alloc_count::Scope::Scope() { ++tDepth; }
alloc_count::Scope::~Scope() { --tDepth; }
namespace {
std::atomic<std::uint64_t> gGrowths{0};
thread_local int tSaved = 0;
}  // namespace
alloc_count::Growth::Growth() {
    gGrowths.fetch_add(1, std::memory_order_relaxed);
    tSaved = tDepth;
    tDepth = 0;
}
alloc_count::Growth::~Growth() { tDepth = tSaved; }
std::uint64_t alloc_count::growths() { return gGrowths.load(std::memory_order_relaxed); }
std::uint64_t alloc_count::count() { return gCount.load(std::memory_order_relaxed); }

// The replaced global allocation functions (every other form forwards to these).
// Not under ThreadSanitizer (v0.2.23 g), whose runtime replaces them itself:
// there the count stays zero (that build runs only the concurrency tests).
#if defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define BEACON_ALLOC_COUNT_OFF 1
#endif
#endif
#ifndef BEACON_ALLOC_COUNT_OFF
void* operator new(std::size_t size) { return allocate(size, alignof(std::max_align_t)); }
void* operator new[](std::size_t size) { return allocate(size, alignof(std::max_align_t)); }
void* operator new(std::size_t size, std::align_val_t a) { return allocate(size, static_cast<std::size_t>(a)); }
void* operator new[](std::size_t size, std::align_val_t a) { return allocate(size, static_cast<std::size_t>(a)); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete[](void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { std::free(p); }
#endif  // BEACON_ALLOC_COUNT_OFF
