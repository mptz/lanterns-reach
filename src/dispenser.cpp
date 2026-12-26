#include "dispenser_frame.h"
#include "dispenser_lifecycle.h"
#include "dispenser_source.h"
#include "dispenser_system.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <semaphore>
#include <thread>
#include <utility>
#include <vector>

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
// As built in v0.2.23 b and c: one worker in lockstep (startLockstepWorker:
// runOne, called where the inline executor ran, hands the worker a baton for
// one turn and takes it back, so the two threads never overlap; without the
// worker, runOne runs on the caller's thread), one source (the terrain's GoalSource), a batch of one goal actor
// (no batching), no ageing (nothing to choose between). Each node keeps the
// halt flag and the subtree in-flight count halts need (e; model/Halts.tla):
// the Dispenser reads the flag at every pull, never the source.

#include <atomic>
//
// One instance a process, here, with internal linkage (design/dispenser.md,
// "access by header"; owner, 2026-12-21: one scheduler a host's threads),
// reached by role: dispenser_lifecycle.h (start, destroy: startup,
// shutdown, tests), dispenser_source.h (DispenserSource, registration:
// sources), dispenser_frame.h (a turn handed to the worker, System's turn:
// the frame thread's side), dispenser_system.h (System's intentions and
// state: the app's input). tools/check_dispenser_headers.py checks who
// includes which.

class Dispenser {
public:
    Dispenser();
    ~Dispenser();
    Dispenser(const Dispenser&) = delete;
    Dispenser& operator=(const Dispenser&) = delete;
    static constexpr DispenserNode kSystem = dispenser::kSystem;

    // A source registered under its parent's node; deregistered before it
    // is destroyed (fatal otherwise, at the Dispenser's end).
    DispenserNode registerSource(DispenserSource& source, DispenserNode parent);
    void deregisterSource(DispenserSource& source);

    // The worker's side: the best advertised source not effectively halted
    // (it or an ancestor), pulled and its batch run; none if nothing ran.
    using Ran = dispenser::Ran;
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
    using SystemState = dispenser::SystemState;
    using Intention = dispenser::Intention;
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
    // Reclamation (v0.2.24): the frame thread (the one that started the
    // Dispenser) and the worker participate.
public:
    Qsbr qsbr_;
    Qsbr::Participant* frame_ = nullptr;
};

namespace {
std::optional<Dispenser> gDispenser;  // the one instance

Dispenser& instance() {
    FATAL_UNLESS(gDispenser.has_value(), "the Dispenser used before dispenser::start or after dispenser::destroy");
    return *gDispenser;
}
}  // namespace

void DispenserSource::advertise(bool hasWork, DispenserPriority best, bool urgent) {
    best_.store(best, std::memory_order_relaxed);
    urgent_.store(urgent, std::memory_order_relaxed);
    hasWork_.store(hasWork, std::memory_order_release);
}

Dispenser::Dispenser() {
    nodes_.push_back(Node{});  // System
    frame_ = &qsbr_.join();    // the frame thread, online
}

Dispenser::~Dispenser() {
    if (worker_.joinable()) {
        // Its exit item: the baton handed over once more, to leave.
        exit_ = true;
        toWorker_.release();
        worker_.join();
    }
    // Nobody left online: what is still retired runs now.
    qsbr_.leave(*frame_);
    qsbr_.drain();
    for (const Node& n : nodes_) FATAL_UNLESS(!n.live || n.source == nullptr, "the Dispenser destroyed with a source still registered");
}

DispenserNode Dispenser::registerSource(DispenserSource& source, DispenserNode parent) {
    FATAL_UNLESS(source.dispenser_ == nullptr, "a source registered twice");
    FATAL_UNLESS(parent < nodes_.size() && nodes_[parent].live, "a source registered under no live node");
    const auto id = static_cast<DispenserNode>(nodes_.size());
    nodes_.push_back(Node{.parent = parent, .source = &source});
    source.dispenser_ = this;
    source.node_ = id;
    return id;
}

void Dispenser::deregisterSource(DispenserSource& source) {
    FATAL_UNLESS(source.dispenser_ == this, "deregistering a source not registered here");
    Node& n = nodes_[source.node_];
    FATAL_UNLESS(n.inflight == 0, "deregistering a source with batches in flight");
    n.source = nullptr;
    n.live = false;
    source.dispenser_ = nullptr;
}

bool Dispenser::effectivelyHalted(DispenserNode n) const {
    for (;;) {
        if (nodes_[n].halted || nodes_[n].shutDown) return true;
        if (n == kSystem) return false;
        n = nodes_[n].parent;
    }
}

void Dispenser::startLockstepWorker() {
    FATAL_UNLESS(!worker_.joinable(), "the lockstep worker started twice");
    worker_ = std::thread([this] { workerLoop(); });
}

void Dispenser::workerLoop() {
    Qsbr::Participant& me = qsbr_.join();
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

std::optional<Dispenser::Ran> Dispenser::runOne(const Budget& budget) {
    if (!worker_.joinable()) {
        qsbr_.attempt();  // no worker: the attempt here
        return runHere(budget);
    }
    request_ = &budget;
    toWorker_.release();
    toFrame_.acquire();
    request_ = nullptr;
    return std::exchange(result_, std::nullopt);
}

std::optional<Dispenser::Ran> Dispenser::runHere(const Budget& budget) {
    // The highest advertised source, urgent first (a hint: the pull is
    // authoritative), among those not halted; then the next if its pull
    // finds nothing the budget allows.
    std::vector<DispenserNode> order;
    for (DispenserNode i = 1; i < nodes_.size(); ++i) {
        const Node& n = nodes_[i];
        if (n.live && n.source && n.source->hasWork_.load(std::memory_order_acquire) && !effectivelyHalted(i)) order.push_back(i);
    }
    std::stable_sort(order.begin(), order.end(), [&](DispenserNode a, DispenserNode b) {
        const DispenserSource &x = *nodes_[a].source, &y = *nodes_[b].source;
        const bool ux = x.urgent_.load(std::memory_order_relaxed), uy = y.urgent_.load(std::memory_order_relaxed);
        if (ux != uy) return ux;
        return x.best_.load(std::memory_order_relaxed) > y.best_.load(std::memory_order_relaxed);
    });
    for (DispenserNode i : order) {
        DispenserSource& s = *nodes_[i].source;
        std::optional<Batch> b = s.pullBatch(budget);
        if (!b) {
            ++emptyPulls_;
            continue;
        }
        for (DispenserNode a = i;; a = nodes_[a].parent) {
            ++nodes_[a].inflight;
            if (a == kSystem) break;
        }
        {
            const worker::Turn turn;  // the worker marker (v0.2.23 d)
            s.runBatch(*b);
        }
        for (DispenserNode a = i;; a = nodes_[a].parent) {
            --nodes_[a].inflight;
            if (a == kSystem) break;
        }
        // The completion that makes a halted System quiet makes its
        // continuation runnable (model/Halts.tla: Finish).
        if (halt_ && halt_->stage == Halt::Stage::Waiting && nodes_[kSystem].inflight == 0) halt_->stage = Halt::Stage::Runnable;
        ++batches_;
        return Ran{&s, b->goal};
    }
    return std::nullopt;
}

void Dispenser::intend(Intention i) {
    const std::lock_guard<std::mutex> lock(intentionsMutex_);
    intentions_.push_back(i);
}

void Dispenser::service() {
    if (!worker_.joinable()) {
        qsbr_.attempt();
        return serviceHere();
    }
    request_ = nullptr;  // System's turn, not a pull
    toWorker_.release();
    toFrame_.acquire();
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
    if (halt_ && halt_->stage == Halt::Stage::Runnable) runContinuation(turn);
    std::deque<Intention> pending;
    {
        const std::lock_guard<std::mutex> lock(intentionsMutex_);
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
        const std::lock_guard<std::mutex> lock(intentionsMutex_);
        intentions_.insert(intentions_.begin(), waiting.begin(), waiting.end());
    }
    // One the intentions made runnable (a later turn of System, in effect).
    if (halt_ && halt_->stage == Halt::Stage::Runnable) runContinuation(turn);
}

// --- by role ------------------------------------------------------------------
namespace dispenser {

void start(bool lockstep) {
    FATAL_UNLESS(!gDispenser.has_value(), "dispenser::start called twice");
    gDispenser.emplace();
    if (lockstep) gDispenser->startLockstepWorker();
}
void destroy() {
    FATAL_UNLESS(gDispenser.has_value(), "dispenser::destroy without start");
    gDispenser.reset();  // joins the worker; fatal if a source is still registered
}
bool running() { return gDispenser.has_value(); }
bool lockstep() { return instance().lockstep(); }

DispenserNode registerSource(DispenserSource& source, DispenserNode parent) { return instance().registerSource(source, parent); }
void deregisterSource(DispenserSource& source) { instance().deregisterSource(source); }

std::optional<Ran> runOne(const Budget& budget) { return instance().runOne(budget); }
void service() { instance().service(); }
std::uint64_t batchesRun() { return instance().batchesRun(); }
std::uint64_t emptyPulls() { return instance().emptyPulls(); }

void intend(Intention i) { instance().intend(i); }
SystemState state() { return instance().state(); }

void retire(std::function<void()> cleanup) { instance().qsbr_.retire(std::move(cleanup)); }
void frameQuiescent() { instance().qsbr_.quiescent(*instance().frame_); }
void reclaim() {
    Dispenser& d = instance();
    d.qsbr_.quiescent(*d.frame_);
    (void)d.qsbr_.attempt();  // the worker waits offline for the baton: only the frame thread's word counts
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
