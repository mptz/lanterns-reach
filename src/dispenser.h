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

#include <atomic>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <semaphore>
#include <thread>
#include <vector>

#include "dispenser_source.h"

// The passkey of a parent's turn (design/dispenser.md, "One call halts"):
// only the Dispenser constructs one, for System's turn (service) today, so
// halting and resuming a child, and what the continuation does, can be
// called from nowhere else (v0.2.23 f: types only).
class ParentTurn {
    ParentTurn() = default;
    friend class Dispenser;

public:
    ParentTurn(const ParentTurn&) = delete;
    ParentTurn& operator=(const ParentTurn&) = delete;
};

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

    // System (v0.2.23 e; design/dispenser.md, "The root actor, halts and
    // shutdown"; model/Halts.tla): from outside, the only way in is an
    // intention, handled in System's next turn; the only way to learn the
    // result is System's published state, polled.
    enum class SystemState : std::uint8_t { Running, Paused, ShutDown };
    enum class Intention : std::uint8_t { Pause, Resume, Shutdown };
    void intend(Intention i);
    SystemState state() const { return state_.load(std::memory_order_acquire); }
    // System's turn (once a frame, from the main thread; in lockstep on the
    // worker, handed over with the baton): a runnable continuation run, the
    // intentions handled in the order sent (a resume or a shutdown behind a
    // pause still completing waits for its continuation), then one made
    // runnable by them. Pause halts System's sources (the Dispenser's flag:
    // never pulled while it is set) with a continuation that publishes
    // Paused; resume clears it; shutdown halts them with a continuation that
    // retires them for good and publishes ShutDown. A continuation becomes
    // runnable at the halt if nothing is in flight, else at the completion
    // that empties the count; it runs once.
    void service();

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
        bool shutDown = false;              // retired by a shutdown: never pulled again
    };
    bool effectivelyHalted(DispenserNode n) const;
    std::optional<Ran> runHere(const Budget& budget);  // the pull and the turn, on this thread
    void serviceHere();
    void workerLoop();
    // The halt System holds (one level): what its continuation completes, and
    // where it is. The token is the continuation's: only once it has run may
    // a resume consume it.
    struct Halt {
        Intention forWhat = Intention::Pause;
        enum class Stage : std::uint8_t { Waiting, Runnable, Ran } stage = Stage::Waiting;
    };
    std::optional<Halt> halt_;
    void haltSources(ParentTurn&, Intention forWhat);
    void resumeSources(ParentTurn&);
    void runContinuation(ParentTurn&);
    std::mutex intentionsMutex_;
    std::deque<Intention> intentions_;
    std::atomic<SystemState> state_{SystemState::Running};
    std::vector<Node> nodes_;
    std::uint64_t batches_ = 0, emptyPulls_ = 0;
    // The baton: the frame thread's request, the worker's result.
    std::thread worker_;
    std::binary_semaphore toWorker_{0}, toFrame_{0};
    const Budget* request_ = nullptr;  // none: System's turn (service)
    std::optional<Ran> result_;
    bool exit_ = false;
};
