#include "dispenser_frame.h"
#include "dispenser_lifecycle.h"
#include "dispenser_source.h"
#include "dispenser_system.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <semaphore>
#include <thread>
#include <utility>
#include <vector>

#ifdef __linux__
#include <sys/resource.h>
#include <unistd.h>
#endif

#include "dispenser_reclaim.h"
#include "fatal.h"
#include "qsbr.h"
#include "worker_marker.h"

// The Dispenser (engine/dispenser; versions.md v0.2.23 b): the one scheduler
// work is pulled from. Sources register under their parent in the actor
// hierarchy (System, the root, created with the Dispenser), advertise
// whether they have work and the priority of their best, and hand out a
// batch when pulled; the Dispenser chooses among them and runs the batch's
// turn. It stores no work.
//
// Three modes (v0.2.31):
// - inline: no worker; runOne runs a turn on the caller's thread (tests);
// - lockstep (v0.2.23 c): one worker and a baton; runOne hands the worker
//   one turn and takes it back, so the threads never overlap; the frame's
//   counted share is the build's per-frame budget (reduced concurrency, for
//   refactor checks; engine/dispenser, "Lockstep mode");
// - free-running (v0.2.31 a): N workers pulling on their own, woken through
//   an eventcount (model/Eventcount.tla): a worker reads the epoch, scans,
//   and if nothing ran waits while the epoch is unchanged; a source's
//   advertisement stores, bumps the epoch, then notifies one; a worker that
//   claims work while more is ready wakes one more (chain wake); destroy()
//   sets the exit flag, bumps and notifies all. System's turn runs on a
//   worker (service() asks for it; the frame thread runs no turn).
//
// One mutex guards the source table, the halts and the in-flight counts; a
// batch's turn runs outside it (and outside its source's). Each node keeps
// the halt flag and the subtree in-flight count halts need (model/Halts.tla).
//
// One instance a process, with internal linkage (design/dispenser.md,
// "access by header"), reached by role: dispenser_lifecycle.h (start,
// destroy), dispenser_source.h (DispenserSource, registration),
// dispenser_frame.h (a turn handed over, System's turn, the frame thread's
// reclamation points), dispenser_system.h (System's intentions and state).
// tools/check_dispenser_headers.py checks who includes which.

using dispenser::Mode;

class Dispenser {
public:
    Dispenser(Mode mode, int workers, int workerNice);
    ~Dispenser();
    Dispenser(const Dispenser&) = delete;
    Dispenser& operator=(const Dispenser&) = delete;
    static constexpr DispenserNode kSystem = dispenser::kSystem;

    DispenserNode registerSource(DispenserSource& source, DispenserNode parent, dispenser::Lane lane);
    void deregisterSource(DispenserSource& source);

    using Ran = dispenser::Ran;
    // Inline and lockstep: one turn, here or handed to the worker. Fatal with
    // free-running workers (they pull on their own).
    std::optional<Ran> runOne(const Budget& budget);

    Mode mode() const { return mode_; }
    int workers() const { return static_cast<int>(workers_.size()); }

    using SystemState = dispenser::SystemState;
    using Intention = dispenser::Intention;
    void intend(Intention i);
    SystemState state() const { return state_.load(std::memory_order_acquire); }
    // System's turn: inline here, lockstep on the worker (the baton), free:
    // asked of a worker (state polled).
    void service();

    std::uint64_t batchesRun() const { return batches_.load(std::memory_order_relaxed); }
    std::uint64_t emptyPulls() const { return emptyPulls_.load(std::memory_order_relaxed); }

    // The eventcount: after a source's advertisement, or anything else a
    // sleeping worker should look at (model: Bump, then Notify).
    void signal() {
        epoch_.fetch_add(1, std::memory_order_seq_cst);
        epoch_.notify_one();
    }
    // The urgent worker's own eventcount (v0.2.32 b): the same protocol with
    // one sleeper, so a pool worker never takes its wake-up.
    void signalUrgent() {
        urgentEpoch_.fetch_add(1, std::memory_order_seq_cst);
        urgentEpoch_.notify_all();
    }
    bool hasUrgentWorker() const { return urgent_.joinable(); }
    // Lockstep: the urgent worker pulls only when the caller hands it a
    // turn (a frame's), and the caller waits until it has: its turn run, or
    // nothing pulled (halted, or no work). So its turns fall where the frame
    // puts them, and the baton has one user at a time. Free-running: nothing
    // (it pulls whenever woken).
    void handUrgent() {
        if (mode_ != Mode::Lockstep) return;
        const std::uint64_t before = urgentDone_.load(std::memory_order_seq_cst);
        urgentAsked_.store(true, std::memory_order_seq_cst);
        signalUrgent();
        while (urgentDone_.load(std::memory_order_seq_cst) == before) urgentDone_.wait(before, std::memory_order_seq_cst);
    }

private:
    struct Node {
        DispenserNode parent = kSystem;
        DispenserSource* source = nullptr;  // none: System, or deregistered
        bool halted = false;                // the Dispenser's, not the source's
        int inflight = 0;                   // batches running in the subtree
        bool live = true;
        bool shutDown = false;              // retired by a shutdown: never pulled again
        dispenser::Lane lane = dispenser::Lane::Pool;
    };
    bool effectivelyHalted(DispenserNode n) const;  // under mutex_
    bool anyWork() const;                           // under mutex_: a pool source not halted advertises work
    // The pull and the turn, on this thread; with `chain`, wakes one more
    // worker if work is still ready once this batch is claimed.
    std::optional<Ran> runHere(const Budget& budget, bool chain = false, dispenser::Lane lane = dispenser::Lane::Pool);
    void serviceHere();
    void lockstepLoop();
    void freeLoop(int index);
    void urgentLoop();  // the urgent worker (v0.2.32 b)
    struct Halt {
        Intention forWhat = Intention::Pause;
        enum class Stage : std::uint8_t { Waiting, Runnable, Ran } stage = Stage::Waiting;
    };
    std::optional<Halt> halt_;
    void haltSources(ParentTurn&, Intention forWhat);
    void resumeSources(ParentTurn&);
    void runContinuation(ParentTurn&);
    const Mode mode_;
    mutable std::mutex mutex_;  // nodes_, halt_, System's turn
    // A source deregistering with free-running workers waits here for its
    // batches in flight (v0.2.31); signalled as a node's count reaches 0
    // while one waits.
    std::condition_variable drained_;
    int draining_ = 0;  // under mutex_
    std::mutex intentionsMutex_;
    std::deque<Intention> intentions_;
    std::atomic<SystemState> state_{SystemState::Running};
    std::vector<Node> nodes_;
    std::atomic<std::uint64_t> batches_{0}, emptyPulls_{0};
    std::vector<std::thread> workers_;

public:
    // Each worker's time in turns (v0.2.35: its duty cycle): completed turns'
    // nanoseconds, and the running turn's start (0: none), so a sample in the
    // middle of a long turn counts the part done. One a pool worker (by its
    // index), then the urgent worker's; stable addresses.
    struct WorkerClock {
        std::atomic<std::int64_t> busyNs{0}, startNs{0};
    };
    std::deque<WorkerClock> clocks_;
    static std::int64_t nowNs() {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

private:
    // Lockstep's baton: the frame thread's request, the worker's result.
    std::binary_semaphore toWorker_{0}, toFrame_{0};
    const Budget* request_ = nullptr;  // none: System's turn (service)
    std::optional<Ran> result_;
    bool exit_ = false;
    // Free-running: the eventcount's epoch, the exit flag, System's turn asked for.
    std::atomic<std::uint64_t> epoch_{0};
    std::atomic<bool> exiting_{false};
    std::atomic<bool> systemWanted_{false};
    // The urgent worker (lockstep and free-running) and its eventcount.
    std::thread urgent_;
    std::atomic<std::uint64_t> urgentEpoch_{0};
    std::atomic<bool> urgentAsked_{false};  // lockstep: a turn handed to it
    std::atomic<std::uint64_t> urgentDone_{0};  // lockstep: hands answered
    std::atomic<bool> batonHeld_{false};    // lockstep: the baton's one user (a check)

public:
    // The pool's priority (v0.2.32 e): each free-running worker lowers its
    // own thread's (Linux: setpriority on its thread id; raising it back
    // would need privilege, lowering never does).
    const int workerNice_;
    std::atomic<int> niceFailures_{0};
    void lowerPriority() {
        if (workerNice_ == 0) return;
#ifdef __linux__
        if (setpriority(PRIO_PROCESS, static_cast<id_t>(::gettid()), workerNice_) != 0) niceFailures_.fetch_add(1);
#endif
    }

private:

public:
    // Reclamation (v0.2.24): the frame thread (the one that started the
    // Dispenser) and the workers participate.
    Qsbr qsbr_;
    Qsbr::Participant* frame_ = nullptr;
};

namespace {
std::optional<Dispenser> gDispenser;  // the one instance
thread_local Qsbr::Participant* tParticipant = nullptr;  // the calling thread's (dispenser::offline, online)
thread_local Dispenser::WorkerClock* tClock = nullptr;     // a worker's own (none on the frame thread)

Dispenser& instance() {
    FATAL_UNLESS(gDispenser.has_value(), "the Dispenser used before dispenser::start or after dispenser::destroy");
    return *gDispenser;
}
}  // namespace

void DispenserSource::advertise(bool hasWork, DispenserPriority best, bool urgent) {
    best_.store(best, std::memory_order_relaxed);
    urgent_.store(urgent, std::memory_order_relaxed);
    hasWork_.store(hasWork, std::memory_order_seq_cst);
    // Stored, then the epoch bumped and one sleeper woken (the model's
    // order: BumpFirst loses a wakeup).
    Dispenser* d = dispenser_.load(std::memory_order_acquire);
    if (!d || !hasWork) return;
    if (lane_ == dispenser::Lane::Urgent) {
        if (d->hasUrgentWorker()) d->signalUrgent();
    } else if (d->mode() == Mode::Free) {
        d->signal();
    }
}

Dispenser::Dispenser(Mode mode, int workers, int workerNice) : mode_(mode), workerNice_(workerNice) {
    nodes_.push_back(Node{});  // System
    frame_ = &qsbr_.join();    // the frame thread, online
    tParticipant = frame_;
    switch (mode) {
        case Mode::Inline: break;
        case Mode::Lockstep:
            clocks_.emplace_back();
            workers_.emplace_back([this] { lockstepLoop(); });
            break;
        case Mode::Free:
            FATAL_UNLESS(workers >= 1, "free-running workers: at least one");
            for (int i = 0; i < workers; ++i) clocks_.emplace_back();
            for (int i = 0; i < workers; ++i) workers_.emplace_back([this, i] { freeLoop(i); });
            break;
    }
    if (mode != Mode::Inline) {
        clocks_.emplace_back();  // the urgent worker's, last
        urgent_ = std::thread([this] { urgentLoop(); });
    }
}

Dispenser::~Dispenser() {
    if (mode_ == Mode::Lockstep) {
        // Its exit item: the baton handed over once more, to leave.
        exit_ = true;
        toWorker_.release();
    } else if (mode_ == Mode::Free) {
        exiting_.store(true, std::memory_order_seq_cst);
        epoch_.fetch_add(1, std::memory_order_seq_cst);
        epoch_.notify_all();
    }
    for (std::thread& w : workers_) w.join();
    if (urgent_.joinable()) {
        exiting_.store(true, std::memory_order_seq_cst);
        signalUrgent();
        urgent_.join();
    }
    // Nobody left online: what is still retired runs now.
    qsbr_.leave(*frame_);
    tParticipant = nullptr;
    qsbr_.drain();
    for (const Node& n : nodes_) FATAL_UNLESS(!n.live || n.source == nullptr, "the Dispenser destroyed with a source still registered");
}

DispenserNode Dispenser::registerSource(DispenserSource& source, DispenserNode parent, dispenser::Lane lane) {
    const std::lock_guard<std::mutex> lock(mutex_);
    FATAL_UNLESS(source.dispenser_.load() == nullptr, "a source registered twice");
    FATAL_UNLESS(parent < nodes_.size() && nodes_[parent].live, "a source registered under no live node");
    const auto id = static_cast<DispenserNode>(nodes_.size());
    nodes_.push_back(Node{.parent = parent, .source = &source, .lane = lane});
    source.node_ = id;
    source.lane_ = lane;
    source.dispenser_.store(this, std::memory_order_release);
    return id;
}

void Dispenser::deregisterSource(DispenserSource& source) {
    std::unique_lock<std::mutex> lock(mutex_);
    FATAL_UNLESS(source.dispenser_.load() == this, "deregistering a source not registered here");
    const DispenserNode id = source.node_;
    // Never pulled again; with free-running workers, its batches in flight
    // finish first (their turns end in the source). Inline and lockstep, none
    // can be: the caller's turn and the worker's never overlap.
    nodes_[id].source = nullptr;
    nodes_[id].live = false;
    if (mode_ != Mode::Inline) {  // free-running workers, or the urgent worker
        ++draining_;
        drained_.wait(lock, [&] { return nodes_[id].inflight == 0; });
        --draining_;
    }
    FATAL_UNLESS(nodes_[id].inflight == 0, "deregistering a source with batches in flight");
    source.dispenser_.store(nullptr, std::memory_order_release);
}

bool Dispenser::effectivelyHalted(DispenserNode n) const {
    for (;;) {
        if (nodes_[n].halted || nodes_[n].shutDown) return true;
        if (n == kSystem) return false;
        n = nodes_[n].parent;
    }
}

bool Dispenser::anyWork() const {
    for (DispenserNode i = 1; i < nodes_.size(); ++i) {
        const Node& n = nodes_[i];
        if (n.live && n.source && n.lane == dispenser::Lane::Pool && n.source->hasWork_.load(std::memory_order_seq_cst) && !effectivelyHalted(i))
            return true;
    }
    return false;
}

void Dispenser::lockstepLoop() {
    Qsbr::Participant& me = qsbr_.join();
    tParticipant = &me;
    tClock = &clocks_.front();
    for (;;) {
        qsbr_.offline(me);    // waiting for the baton may block: offline, holding nothing
        toWorker_.acquire();  // the baton: the frame thread waits from here
        qsbr_.online(me);     // G copied before any shared read
        if (exit_) {
            qsbr_.leave(me);
            return;
        }
        qsbr_.attempt();      // asking for work: an attempt, cleanups run here
        if (request_) result_ = runHere(*request_);
        else serviceHere();
        qsbr_.quiescent(me);  // the turn's end
        toFrame_.release();   // and back
    }
}

void Dispenser::urgentLoop() {
    // As a free-running worker, over the urgent lane alone and its own
    // eventcount (v0.2.32 b); no chain wake (it is the one sleeper).
    Qsbr::Participant& me = qsbr_.join();
    tParticipant = &me;
    tClock = &clocks_.back();
    const Budget any{};
    for (;;) {
        const std::uint64_t seen = urgentEpoch_.load(std::memory_order_seq_cst);
        if (exiting_.load(std::memory_order_seq_cst)) break;
        qsbr_.attempt();
        const bool asked = mode_ != Mode::Lockstep || urgentAsked_.exchange(false, std::memory_order_seq_cst);
        const bool ran = asked && runHere(any, /*chain=*/false, dispenser::Lane::Urgent).has_value();
        if (asked && mode_ == Mode::Lockstep) {  // the hand answered
            urgentDone_.fetch_add(1, std::memory_order_seq_cst);
            urgentDone_.notify_all();
        }
        qsbr_.quiescent(me);
        if (ran) continue;
        qsbr_.offline(me);
        urgentEpoch_.wait(seen, std::memory_order_seq_cst);
        qsbr_.online(me);
    }
    tParticipant = nullptr;
    qsbr_.leave(me);
}

void Dispenser::freeLoop(int index) {
    lowerPriority();
    Qsbr::Participant& me = qsbr_.join();
    tParticipant = &me;
    tClock = &clocks_[static_cast<std::size_t>(index)];
    const Budget any{};
    for (;;) {
        // The epoch read before the scan (the model's ScanBeforeRead loses a
        // wakeup), compared in the wait.
        const std::uint64_t seen = epoch_.load(std::memory_order_seq_cst);
        if (exiting_.load(std::memory_order_seq_cst)) break;
        qsbr_.attempt();  // asking for work: an attempt, cleanups run here
        bool ran = false;
        if (systemWanted_.exchange(false, std::memory_order_acq_rel)) {
            serviceHere();
            ran = true;
        } else {
            ran = runHere(any, /*chain=*/true).has_value();
        }
        qsbr_.quiescent(me);  // the turn's end (or the scan's): holding nothing
        if (ran) continue;    // straight back for more: no wake-ups under load
        qsbr_.offline(me);    // the wait may block
        epoch_.wait(seen, std::memory_order_seq_cst);
        qsbr_.online(me);     // G copied before any shared read
    }
    qsbr_.leave(me);
}

std::optional<Dispenser::Ran> Dispenser::runOne(const Budget& budget) {
    switch (mode_) {
        case Mode::Inline:
            qsbr_.attempt();  // no worker: the attempt here
            return runHere(budget);
        case Mode::Lockstep: {
            FATAL_UNLESS(!batonHeld_.exchange(true), "lockstep: the baton handed over by two threads at once");
            request_ = &budget;
            toWorker_.release();
            toFrame_.acquire();
            request_ = nullptr;
            batonHeld_.store(false);
            return std::exchange(result_, std::nullopt);
        }
        case Mode::Free: break;
    }
    fatal("dispenser::runOne with free-running workers: they pull on their own");
}

std::optional<Dispenser::Ran> Dispenser::runHere(const Budget& budget, bool chain, dispenser::Lane lane) {
    DispenserSource* chosen = nullptr;
    DispenserNode node = 0;
    std::optional<Batch> b;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        // The highest advertised source, urgent first (a hint: the pull is
        // authoritative), among those not halted; then the next if its pull
        // finds nothing the budget allows.
        std::vector<DispenserNode> order;
        for (DispenserNode i = 1; i < nodes_.size(); ++i) {
            const Node& n = nodes_[i];
            if (n.live && n.source && n.lane == lane && n.source->hasWork_.load(std::memory_order_seq_cst) && !effectivelyHalted(i))
                order.push_back(i);
        }
        std::stable_sort(order.begin(), order.end(), [&](DispenserNode a, DispenserNode c) {
            const DispenserSource &x = *nodes_[a].source, &y = *nodes_[c].source;
            const bool ux = x.urgent_.load(std::memory_order_relaxed), uy = y.urgent_.load(std::memory_order_relaxed);
            if (ux != uy) return ux;
            return x.best_.load(std::memory_order_relaxed) > y.best_.load(std::memory_order_relaxed);
        });
        for (DispenserNode i : order) {
            b = nodes_[i].source->pullBatch(budget);
            if (!b) {
                emptyPulls_.fetch_add(1, std::memory_order_relaxed);
                continue;
            }
            chosen = nodes_[i].source;
            node = i;
            for (DispenserNode a = i;; a = nodes_[a].parent) {
                ++nodes_[a].inflight;
                if (a == kSystem) break;
            }
            break;
        }
        if (!chosen) return std::nullopt;
        // Chain wake: claimed one and more is ready, so wake one more (the
        // model's NoChainWake leaves a worker idle while work waits).
        if (chain && anyWork()) {
            epoch_.fetch_add(1, std::memory_order_seq_cst);
            epoch_.notify_one();
        }
    }
    const std::int64_t started = tClock ? nowNs() : 0;
    if (tClock) tClock->startNs.store(started, std::memory_order_relaxed);
    if (lane == dispenser::Lane::Pool) {
        const worker::Turn turn;  // the worker marker (v0.2.23 d)
        chosen->runBatch(*b);
    } else {
        // The urgent lane's turns aren't generation: no marker, so the
        // Cartographer's check still refuses them its generate (v0.2.32 b).
        chosen->runBatch(*b);
    }
    if (tClock) {
        tClock->busyNs.fetch_add(nowNs() - started, std::memory_order_relaxed);
        tClock->startNs.store(0, std::memory_order_relaxed);
    }
    bool continuation = false;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        for (DispenserNode a = node;; a = nodes_[a].parent) {
            --nodes_[a].inflight;
            if (a == kSystem) break;
        }
        if (draining_ > 0 && nodes_[node].inflight == 0) drained_.notify_all();
        // The completion that makes a halted System quiet makes its
        // continuation runnable (model/Halts.tla: Finish).
        if (halt_ && halt_->stage == Halt::Stage::Waiting && nodes_[kSystem].inflight == 0) {
            halt_->stage = Halt::Stage::Runnable;
            continuation = true;
        }
    }
    batches_.fetch_add(1, std::memory_order_relaxed);
    if (continuation && mode_ == Mode::Free) {
        // It runs as a turn of System, on a worker.
        systemWanted_.store(true, std::memory_order_seq_cst);
        signal();
    }
    return Ran{chosen, b->goal};
}

void Dispenser::intend(Intention i) {
    const std::lock_guard<std::mutex> lock(intentionsMutex_);
    intentions_.push_back(i);
}

void Dispenser::service() {
    switch (mode_) {
        case Mode::Inline:
            qsbr_.attempt();
            serviceHere();
            return;
        case Mode::Lockstep:
            FATAL_UNLESS(!batonHeld_.exchange(true), "lockstep: the baton handed over by two threads at once");
            request_ = nullptr;  // System's turn, not a pull
            toWorker_.release();
            toFrame_.acquire();
            batonHeld_.store(false);
            return;
        case Mode::Free:
            systemWanted_.store(true, std::memory_order_seq_cst);
            signal();
            return;
    }
}

void Dispenser::haltSources(ParentTurn&, Intention forWhat) {
    for (DispenserNode i = 1; i < nodes_.size(); ++i)
        if (nodes_[i].live && nodes_[i].parent == kSystem) nodes_[i].halted = true;
    // Runnable at once if nothing is in flight (model/Halts.tla: V3 shows a
    // halt of an idle source otherwise never completes).
    halt_ = Halt{forWhat, nodes_[kSystem].inflight == 0 ? Halt::Stage::Runnable : Halt::Stage::Waiting};
}

void Dispenser::resumeSources(ParentTurn&) {
    for (DispenserNode n = 1; n < nodes_.size(); ++n)
        if (nodes_[n].parent == kSystem) nodes_[n].halted = false;
    halt_.reset();
    state_.store(SystemState::Running, std::memory_order_release);
}

void Dispenser::runContinuation(ParentTurn&) {
    FATAL_UNLESS(halt_ && halt_->stage == Halt::Stage::Runnable, "a continuation run that isn't runnable");
    FATAL_UNLESS(nodes_[kSystem].inflight == 0, "a continuation run while the halted sources have batches in flight");
    halt_->stage = Halt::Stage::Ran;
    if (halt_->forWhat == Intention::Pause) {
        state_.store(SystemState::Paused, std::memory_order_release);
        return;
    }
    for (DispenserNode i = 1; i < nodes_.size(); ++i)
        if (nodes_[i].live && nodes_[i].parent == kSystem) nodes_[i].shutDown = true;
    state_.store(SystemState::ShutDown, std::memory_order_release);
}

void Dispenser::serviceHere() {
    ParentTurn turn;  // System's turn
    const std::lock_guard<std::mutex> lock(mutex_);
    if (halt_ && halt_->stage == Halt::Stage::Runnable) runContinuation(turn);
    std::deque<Intention> pending;
    {
        const std::lock_guard<std::mutex> ilock(intentionsMutex_);
        pending.swap(intentions_);
    }
    std::deque<Intention> waiting;
    for (const Intention i : pending) {
        const SystemState s = state_.load(std::memory_order_relaxed);
        if (s == SystemState::ShutDown) continue;  // nothing more after a shutdown
        // Behind a halt still completing: a resume or a shutdown waits for
        // its continuation (the token is the continuation's; model V4).
        if (i != Intention::Pause && halt_ && halt_->stage != Halt::Stage::Ran) {
            waiting.push_back(i);
            continue;
        }
        switch (i) {
            case Intention::Pause:
                if (s == SystemState::Running && !halt_) haltSources(turn, Intention::Pause);
                break;
            case Intention::Resume:
                if (s == SystemState::Paused) resumeSources(turn);
                break;
            case Intention::Shutdown:
                if (!halt_) haltSources(turn, Intention::Shutdown);
                else halt_ = Halt{Intention::Shutdown, Halt::Stage::Runnable};  // paused: already quiet
                break;
        }
    }
    if (!waiting.empty()) {
        const std::lock_guard<std::mutex> ilock(intentionsMutex_);
        intentions_.insert(intentions_.begin(), waiting.begin(), waiting.end());
    }
    // One the intentions made runnable (a later turn of System, in effect).
    if (halt_ && halt_->stage == Halt::Stage::Runnable) runContinuation(turn);
}

// --- by role ------------------------------------------------------------------
namespace dispenser {

int defaultWorkers(unsigned hardwareThreads) {
    // In addition to the frame thread: T − 2 below 6 hardware threads, T − 3
    // from 6, at least one (design/dispenser.md, "Worker count").
    const int t = static_cast<int>(hardwareThreads);
    return std::max(1, t < 6 ? t - 2 : t - 3);
}

void start(Mode mode, int workers, int workerNice) {
    FATAL_UNLESS(!gDispenser.has_value(), "dispenser::start called twice");
    gDispenser.emplace(mode, workers, workerNice);
}
void start(bool lockstep) { start(lockstep ? Mode::Lockstep : Mode::Inline, 1); }
void destroy() {
    FATAL_UNLESS(gDispenser.has_value(), "dispenser::destroy without start");
    gDispenser.reset();  // joins the workers; fatal if a source is still registered
}
bool running() { return gDispenser.has_value(); }
bool lockstep() { return instance().mode() == Mode::Lockstep; }
bool freeRunning() { return gDispenser.has_value() && gDispenser->mode() == Mode::Free; }
int workers() { return instance().workers(); }

DispenserNode registerSource(DispenserSource& source, DispenserNode parent, Lane lane) { return instance().registerSource(source, parent, lane); }
void deregisterSource(DispenserSource& source) { instance().deregisterSource(source); }

std::optional<Ran> runOne(const Budget& budget) { return instance().runOne(budget); }
void service() { instance().service(); }
std::uint64_t batchesRun() { return instance().batchesRun(); }
std::uint64_t emptyPulls() { return instance().emptyPulls(); }

void intend(Intention i) { instance().intend(i); }
SystemState state() { return instance().state(); }

void retire(std::function<void()> cleanup) { instance().qsbr_.retire(std::move(cleanup)); }
void frameQuiescent() {
    Dispenser& d = instance();
    d.qsbr_.quiescent(*d.frame_);
    // With free-running workers, an attempt each frame keeps grace periods
    // moving while the workers sleep (in place of the ticker; v0.2.30).
    if (d.mode() == Mode::Free) (void)d.qsbr_.attempt();
}
void frameOffline() { instance().qsbr_.offline(*instance().frame_); }
void frameOnline() { instance().qsbr_.online(*instance().frame_); }
void offline() {
    FATAL_UNLESS(tParticipant, "dispenser::offline on a thread that isn't the Dispenser's");
    instance().qsbr_.offline(*tParticipant);
}
void online() {
    FATAL_UNLESS(tParticipant, "dispenser::online on a thread that isn't the Dispenser's");
    instance().qsbr_.online(*tParticipant);
}
bool urgentWorker() { return instance().hasUrgentWorker(); }
void handUrgent() { instance().handUrgent(); }
int workerNice() {
#ifdef __linux__
    return instance().workerNice_;
#else
    return 0;
#endif
}
int workerNiceFailures() { return instance().niceFailures_.load(); }
Busy busy() {
    Dispenser& d = instance();
    Busy b;
    const std::int64_t now = Dispenser::nowNs();
    auto seconds = [&](const Dispenser::WorkerClock& c) {
        const std::int64_t start = c.startNs.load(std::memory_order_relaxed);
        return static_cast<double>(c.busyNs.load(std::memory_order_relaxed) + (start > 0 ? now - start : 0)) * 1e-9;
    };
    const std::size_t pool = d.clocks_.size() - (d.hasUrgentWorker() ? 1 : 0);
    for (std::size_t i = 0; i < pool; ++i) b.poolSeconds.push_back(seconds(d.clocks_[i]));
    if (d.hasUrgentWorker()) b.urgentSeconds = seconds(d.clocks_.back());
    b.at = static_cast<double>(now) * 1e-9;
    return b;
}
void reclaim() {
    Dispenser& d = instance();
    d.qsbr_.quiescent(*d.frame_);
    (void)d.qsbr_.attempt();
}
Reclaimed reclaimed() {
    const Qsbr& q = instance().qsbr_;
    Reclaimed r{.retired = q.retired(), .freed = q.freed(), .pending = q.pending(), .mostPending = q.mostPending(), .grace = q.grace()};
    if (const std::optional<Qsbr::Oldest> o = q.oldest()) {
        // Retired with the tag G + 1: G's steps since are G + 1 - tag.
        r.oldestGraces = r.grace + 1 >= o->tag ? r.grace + 1 - o->tag : 0;
        r.oldestUs = static_cast<std::uint64_t>(
            std::max<std::int64_t>(0, std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - o->retiredAt).count()));
    }
    return r;
}

}  // namespace dispenser
