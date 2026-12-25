#include "dispenser.h"

#include <algorithm>
#include <utility>

#include "fatal.h"
#include "worker_marker.h"

void DispenserSource::advertise(bool hasWork, DispenserPriority best, bool urgent) {
    best_.store(best, std::memory_order_relaxed);
    urgent_.store(urgent, std::memory_order_relaxed);
    hasWork_.store(hasWork, std::memory_order_release);
}

Dispenser::Dispenser() { nodes_.push_back(Node{}); }  // System

Dispenser::~Dispenser() {
    if (worker_.joinable()) {
        // Its exit item: the baton handed over once more, to leave.
        exit_ = true;
        toWorker_.release();
        worker_.join();
    }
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
    for (;;) {
        toWorker_.acquire();  // the baton: the frame thread waits from here
        if (exit_) return;
        if (request_) result_ = runHere(*request_);
        else serviceHere();
        toFrame_.release();   // and back
    }
}

std::optional<Dispenser::Ran> Dispenser::runOne(const Budget& budget) {
    if (!worker_.joinable()) return runHere(budget);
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
    if (!worker_.joinable()) return serviceHere();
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
