#pragma once
// The Dispenser's lifecycle (design/dispenser.md, "access by header";
// versions.md v0.2.23): one instance a process, started at startup with
// System its root and, in lockstep, its one worker; destroyed at shutdown,
// once every source has deregistered (its worker joined). For the app's
// startup and shutdown and for tests only (tools/check_dispenser_headers.py).

namespace dispenser {

void start(bool lockstep);
void destroy();
bool running();
bool lockstep();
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
    ~Run() { destroy(); }
    Run(const Run&) = delete;
    Run& operator=(const Run&) = delete;
};

}  // namespace dispenser
