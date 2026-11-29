#pragma once
// Tracy's Vulkan GPU zones (profiling.h): a context per queue, a zone per
// render-graph pass, collected once a frame. Without SANDBOX_PROFILING,
// GpuProfiler is a null pointer and the macros are empty.

#include <vulkan/vulkan.h>

#include "profiling.h"

#include <tracy/TracyVulkan.hpp>

using GpuProfiler = TracyVkCtx;
