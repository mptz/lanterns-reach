#pragma once
// The Dispenser's lifecycle (design/dispenser.md, "access by header";
// versions.md v0.2.23): one instance a process, started at startup with
// System its root and, in lockstep, its one worker; destroyed at shutdown,
// once every source has deregistered (its worker joined). For the app's
// startup and shutdown and for tests only (tools/check_dispenser_headers.py).

namespace dispenser {

// Inline: no worker (tests). Lockstep: one worker taking turns with the
// frame thread through a baton (refactor checks; v0.2.23 c). Free: N
// free-running workers (play; v0.2.31).
enum class Mode { Inline, Lockstep, Free };
void start(Mode mode, int workers = 1);
void start(bool lockstep);  // Lockstep or Inline
void destroy();
bool running();
bool lockstep();
bool freeRunning();  // false when not running
int workers();
// The default count, in addition to the frame thread: T − 2 below 6
// hardware threads, T − 3 from 6, at least one (design/dispenser.md).
int defaultWorkers(unsigned hardwareThreads);
// The calling thread's quiescent point and an attempt (v0.2.24): what an
// owner about to free its storage, or a test, calls until its retired
// cleanups have run (two calls normally suffice). From the frame thread
// (the one that started it).
void reclaim();

// Started for a scope, destroyed at its end however it ends (tests: a
// failing check can't leave it running into the next case).
class Run {
public:
    explicit Run(bool lockstep = false) { start(lockstep); }
    Run(Mode mode, int workers) { start(mode, workers); }
    ~Run() { destroy(); }
    Run(const Run&) = delete;
    Run& operator=(const Run&) = delete;
};

}  // namespace dispenser
