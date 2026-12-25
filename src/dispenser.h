#pragma once
// The Dispenser (engine/dispenser; versions.md v0.2.23 b): the one scheduler
// work is pulled from. Sources register under their parent in the actor
// hierarchy (System, the root, created with the Dispenser), advertise
// whether they have work and the priority of their best, and hand out a
// batch when pulled; the Dispenser chooses among them and runs the batch's
// turn. It stores no work.
//
// As built in v0.2.23 b and c: one worker in lockstep (startLockstepWorker:
// runOne, called where the inline executor ran, hands the worker a baton for
// one turn and takes it back, so the two threads never overlap; without the
// worker, runOne runs on the caller's thread), one source (the terrain's GoalSource), a batch of one goal actor
// (no batching), no ageing (nothing to choose between). Each node keeps the
// halt flag and the subtree in-flight count halts need (e; model/Halts.tla):
// the Dispenser reads the flag at every pull, never the source.

#include <cstdint>
#include <optional>
#include <semaphore>
#include <thread>
#include <vector>

#include "dispenser_source.h"

class Dispenser {
public:
    // `start` in the design: System, the root, is node 0.
    Dispenser();
    ~Dispenser();
    Dispenser(const Dispenser&) = delete;
    Dispenser& operator=(const Dispenser&) = delete;
    static constexpr DispenserNode kSystem = 0;

    // A source registered under its parent's node; deregistered before it
    // is destroyed (fatal otherwise, at the Dispenser's end).
    DispenserNode registerSource(DispenserSource& source, DispenserNode parent);
    void deregisterSource(DispenserSource& source);

    // The worker's side: the best advertised source not effectively halted
    // (it or an ancestor), pulled and its batch run; none if nothing ran.
    struct Ran {
        DispenserSource* source = nullptr;
        GoalActor* goal = nullptr;
    };
    std::optional<Ran> runOne(const Budget& budget);

    // Lockstep (v0.2.23 c; engine/dispenser, "Lockstep mode"): one worker
    // thread and a baton, two binary semaphores. Each runOne from then on
    // hands the worker one turn (the counted share: one, the inline pace)
    // and waits for it; the worker pulls and runs it and hands the baton
    // back. The threads never overlap; each handoff orders what one left
    // for the other. The worker exits when the Dispenser goes.
    void startLockstepWorker();
    bool lockstep() const { return worker_.joinable(); }

    // Counts (tests, telemetry): batches run, pulls that found nothing.
    std::uint64_t batchesRun() const { return batches_; }
    std::uint64_t emptyPulls() const { return emptyPulls_; }

private:
    struct Node {
        DispenserNode parent = kSystem;
        DispenserSource* source = nullptr;  // none: System, or deregistered
        bool halted = false;                // the Dispenser's, not the source's (e)
        int inflight = 0;                   // batches running in the subtree (e)
        bool live = true;
    };
    bool effectivelyHalted(DispenserNode n) const;
    std::optional<Ran> runHere(const Budget& budget);  // the pull and the turn, on this thread
    void workerLoop();
    std::vector<Node> nodes_;
    std::uint64_t batches_ = 0, emptyPulls_ = 0;
    // The baton: the frame thread's request, the worker's result.
    std::thread worker_;
    std::binary_semaphore toWorker_{0}, toFrame_{0};
    const Budget* request_ = nullptr;
    std::optional<Ran> result_;
    bool exit_ = false;
};
