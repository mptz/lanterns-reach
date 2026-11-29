#pragma once
// Tracy (deps/profiling, versions.md v0.2.7 step c): CPU zones, frame
// marks, plots, messages and lockables. Built with -DSANDBOX_PROFILING=ON,
// which compiles in Tracy's client with TRACY_ENABLE; otherwise every macro
// is empty and nothing of Tracy is built or linked.
//
// The client is built TRACY_ON_DEMAND (it collects only while a viewer is
// connected, so a run with no viewer costs next to nothing and holds no
// growing buffer) and TRACY_ONLY_LOCALHOST (it listens on the loopback
// interface only). BUILD.md says how to build and connect the viewer.
//
//   ZoneScopedN("name");                 a CPU zone to the end of the scope
//   TracyCZoneN(z, "name", 1); ... TracyCZoneEnd(z);   one over a stretch of code
//   FrameMark;                           once a frame
//   TracyPlot("name", value);            a plotted value
//   TracyLockable(std::mutex, m);        a mutex Tracy shows contention on
//   LockableBase(std::mutex)&            a reference to one

#include <tracy/Tracy.hpp>
#include <tracy/TracyC.h>
