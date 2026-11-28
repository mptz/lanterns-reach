// Single translation unit for header-only third-party implementations, built
// without our warning flags. (stb_image lives in stb_impl.cpp, which the
// CPU-only core links without Vulkan.)
#include "fatal.h"

// VMA's own assertions stay on in every build (versions.md v0.2.6, built-in
// checks), the virtual allocator's included; its expensive ones
// (VMA_HEAVY_ASSERT) stay off.
#define VMA_ASSERT(expr) FATAL_UNLESS(expr, "VMA assertion failed: " #expr)
#define VMA_IMPLEMENTATION
#include <vk_mem_alloc.h>
