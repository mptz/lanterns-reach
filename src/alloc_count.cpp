#include "alloc_count.h"

#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <new>

namespace {
std::atomic<std::uint64_t> gCount{0};
thread_local int tDepth = 0;

void* allocate(std::size_t size, std::size_t align) {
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
