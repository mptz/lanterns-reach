#include "goal_source.h"

#include <algorithm>
#include <limits>

#include "dispenser_lifecycle.h"
#include "dispenser_reclaim.h"
#include "fatal.h"

// Locking (v0.2.31): every public call takes mutex_ except run()'s turn,
// which runs outside it; the private helpers (abandon, cascade, detach,
// makeRunnable, unrun, effective, readvertise, setState, claim, release)
// expect it held.

const char* goalStateName(GoalState s) {
    switch (s) {
        case GoalState::Unregistered: return "unregistered";
        case GoalState::Pending: return "pending";
        case GoalState::Running: return "running";
        case GoalState::Completed: return "completed";
        case GoalState::Abandoned: return "abandoned";
    }
    return "?";
}

GoalActor::~GoalActor() {
    if (state_.load(std::memory_order_relaxed) != GoalState::Unregistered && !released_)
        fatal("goal source: a registered goal actor destroyed other than by its cleanup");
}

void GoalSource::registerGoal(ClientTurn&, GoalActor& g, std::span<GoalActor* const> deps, GoalPriority priority) {
    const std::lock_guard<std::mutex> lock(mutex_);
    FATAL_UNLESS(g.state() == GoalState::Unregistered, "goal source: a goal actor registered twice");
    bool dead = false;
    for (GoalActor* d : deps) {
        FATAL_UNLESS(d && d->state() != GoalState::Unregistered, "goal source: a dependency registered after its dependent");
        if (d->state() == GoalState::Abandoned || d->withdrawn()) dead = true;
    }
    g.priority_ = priority;
    ++registered_;
    registeredTotal_.fetch_add(1, std::memory_order_relaxed);
    if (dead) {
        setState(g, GoalState::Abandoned);
        abandonedUnrun_.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    setState(g, GoalState::Pending);
    for (GoalActor* d : deps) {
        // Listed even when already Completed (met): its turn reads that
        // data, so withdrawing the dependency must still reach it.
        if (d->state() != GoalState::Completed) ++g.unmet_;
        g.dependencies_.push_back(d);
        d->dependents_.push_back(&g);
    }
    if (g.unmet_ == 0) makeRunnable(g);
    readvertise();  // a dependency's effective priority may have risen
}

void GoalSource::withdraw(ClientTurn&, std::span<GoalActor* const> gs) {
    const std::lock_guard<std::mutex> lock(mutex_);
    for (GoalActor* g : gs) {
        FATAL_UNLESS(g->state() != GoalState::Unregistered, "goal source: withdrawing a goal actor never registered");
        FATAL_UNLESS(!g->withdrawn(), "goal source: a goal actor withdrawn twice");
        g->withdrawn_.store(true, std::memory_order_release);
        switch (g->state()) {
            case GoalState::Pending: abandon(*g); break;
            case GoalState::Running: cascade(*g); break;    // it ends Abandoned; its Pending dependents go now
            case GoalState::Completed: cascade(*g); break;  // stays Completed
            case GoalState::Abandoned: break;               // its Pending dependents went with it
            case GoalState::Unregistered: break;
        }
    }
}

GoalSource::Counts GoalSource::countsWith(const std::function<void()>& f) const {
    const std::lock_guard<std::mutex> lock(mutex_);
    f();
    Counts c;
    for (std::size_t s = 0; s < c.byState.size(); ++s) c.byState[s] = byState_[s].load(std::memory_order_relaxed);
    c.runnable = runnable_.size();
    c.registered = registered_;
    return c;
}

void GoalSource::update(ClientTurn&, const std::function<void()>& f) {
    const std::lock_guard<std::mutex> lock(mutex_);
    f();
    readvertise();
}

GoalPriority GoalSource::effective(const GoalActor& g) const {
    GoalPriority p = g.priority_;
    for (const GoalActor* d : g.dependents_)
        if (d->state() == GoalState::Pending) p = std::max(p, effective(*d));
    return p;
}

GoalActor* GoalSource::claim(GoalActor* g) {
    if (!g) return nullptr;
    FATAL_UNLESS(!g->withdrawn(), "goal source: a withdrawn goal actor pulled");
    unrun(*g);
    setState(*g, GoalState::Running);
    return g;
}

GoalActor* GoalSource::pull(const std::function<double(const GoalActor&)>& cost,
                             const std::function<bool(const GoalActor&)>& eligible) {
    const std::lock_guard<std::mutex> lock(mutex_);
    GoalActor* best = nullptr;
    GoalPriority bestP = std::numeric_limits<GoalPriority>::min();
    double bestC = 0.0;
    for (GoalActor* g : runnable_) {
        if (eligible && !eligible(*g)) continue;
        const GoalPriority p = effective(*g);
        const double c = cost(*g);
        if (!best || p > bestP || (p == bestP && c < bestC)) best = g, bestP = p, bestC = c;
    }
    return claim(best);
}

GoalActor* GoalSource::pullRandom(std::mt19937_64& rng, const std::function<bool(const GoalActor&)>& eligible) {
    const std::lock_guard<std::mutex> lock(mutex_);
    std::vector<GoalActor*> from;
    for (GoalActor* x : runnable_)
        if (!eligible || eligible(*x)) from.push_back(x);
    if (from.empty()) return nullptr;
    return claim(from[std::uniform_int_distribution<std::size_t>(0, from.size() - 1)(rng)]);
}

void GoalSource::run(GoalActor& g) {
    FATAL_UNLESS(g.state() == GoalState::Running, "goal source: running a goal actor not pulled");
    {
        GoalTurn turn;
        g.runTurn(turn);  // outside the mutex: the work
    }
    const std::lock_guard<std::mutex> lock(mutex_);
    runTotal_.fetch_add(1, std::memory_order_relaxed);
    if (g.withdrawn() || g.abandonedInTurn_) {
        setState(g, GoalState::Abandoned);  // publishes nothing
        abandonedRun_.fetch_add(1, std::memory_order_relaxed);
        cascade(g);
        detach(g);
        return;
    }
    setState(g, GoalState::Completed);  // publishes its data
    completedTotal_.fetch_add(1, std::memory_order_relaxed);
    for (GoalActor* d : g.dependents_) {
        if (d->state() != GoalState::Pending) continue;
        FATAL_UNLESS(d->unmet_ > 0, "goal source: a dependent's count underflowed");
        if (--d->unmet_ == 0) makeRunnable(*d);
    }
    detach(g);
}

void GoalSource::abandon(GoalActor& g) {
    unrun(g);
    setState(g, GoalState::Abandoned);
    abandonedUnrun_.fetch_add(1, std::memory_order_relaxed);
    cascade(g);
    detach(g);
}

void GoalSource::cascade(GoalActor& g) {
    // A copy: abandoning a dependent detaches it from g's list.
    const std::vector<GoalActor*> ds = g.dependents_;
    for (GoalActor* d : ds)
        if (d->state() == GoalState::Pending) abandon(*d);
}

void GoalSource::detach(GoalActor& g) {
    for (GoalActor* d : g.dependencies_) std::erase(d->dependents_, &g);
    g.dependencies_.clear();
}

void GoalSource::setState(GoalActor& g, GoalState s) {
    const GoalState was = g.state_.load(std::memory_order_relaxed);
    if (was != GoalState::Unregistered) byState_[static_cast<std::size_t>(was)].fetch_sub(1, std::memory_order_relaxed);
    byState_[static_cast<std::size_t>(s)].fetch_add(1, std::memory_order_relaxed);
    g.state_.store(s, std::memory_order_release);
}

GoalSource::Totals GoalSource::totals() const {
    constexpr auto r = std::memory_order_relaxed;
    return {registeredTotal_.load(r), runTotal_.load(r), completedTotal_.load(r), abandonedUnrun_.load(r), abandonedRun_.load(r),
            freedTotal_.load(r)};
}

void GoalSource::makeRunnable(GoalActor& g) {
    runnable_.push_back(&g);
    readvertise();
}

void GoalSource::unrun(GoalActor& g) {
    std::erase(runnable_, &g);
    readvertise();
}

void GoalSource::readvertise() {
    // Whether there is work, and the best runnable's effective priority (a
    // hint: the pull, ranked against current state, is authoritative).
    GoalPriority best = std::numeric_limits<GoalPriority>::min();
    for (const GoalActor* g : runnable_) best = std::max(best, effective(*g));
    advertise(!runnable_.empty(), best);
}

void GoalSource::release(GoalActor& g) {
    // Dependents still listed would be Running (the withdrawal's cascade
    // took the Pending ones; the terminal ones have left).
    FATAL_UNLESS(g.dependents_.empty(), "goal cleanup: a goal actor with dependents still running");
    if (const GoalState s = g.state(); s != GoalState::Unregistered) {
        --registered_;
        byState_[static_cast<std::size_t>(s)].fetch_sub(1, std::memory_order_relaxed);
        freedTotal_.fetch_add(1, std::memory_order_relaxed);
    }
    g.released_ = true;
}

std::size_t GoalSource::freeReturned(ClientTurn&) {
    std::vector<Returned> batches;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        batches.swap(returned_);
        for (Returned& b : batches)
            for (GoalActor* g : b.actors) release(*g);
    }
    std::size_t n = 0;
    for (Returned& b : batches) {
        for (GoalActor* g : b.actors) b.free(*g), ++n;  // the client's storage, in its turn
        retiredOut_.fetch_sub(1, std::memory_order_acq_rel);
    }
    return n;
}

DispenserNode GoalSource::registerWith(DispenserNode parent) {
    const DispenserNode n = dispenser::registerSource(*this, parent);
    const std::lock_guard<std::mutex> lock(mutex_);
    readvertise();
    return n;
}

void GoalSource::deregister() { dispenser::deregisterSource(*this); }

std::optional<Batch> GoalSource::pullBatch(const Budget& budget) {
    GoalActor* g = random_ ? pullRandom(*random_, budget.eligible)
                           : pull(ranking_ ? ranking_ : [](const GoalActor&) { return 0.0; }, budget.eligible);
    if (!g) return std::nullopt;
    return Batch{g};
}

void GoalSource::returnRemainder(Batch) { fatal("goal source: a remainder returned from a batch of one"); }

void GoalSource::runBatch(Batch& batch) { run(*batch.goal); }

void GoalCleanup::add(GoalActor& g) {
    const GoalState s = g.state();
    FATAL_UNLESS(s == GoalState::Unregistered || g.withdrawn(), "goal cleanup: a goal actor not withdrawn");
    // A running one (free-running workers, v0.2.31) is safe to retire: its
    // grace period can't pass until its worker's turn has ended, and the
    // turn ends it terminal. Not one freed at once.
    FATAL_UNLESS(s != GoalState::Running || (!now_ && dispenser::running()), "goal cleanup: a running goal actor freed at once");
    actors_.push_back(&g);
}

void GoalCleanup::run() {
    if (actors_.empty()) return;
    std::vector<GoalActor*> actors = std::move(actors_);
    actors_.clear();
    if (now_ || !dispenser::running()) {
        // At once: in the client's turn already.
        {
            const std::lock_guard<std::mutex> lock(source_->mutex_);
            for (GoalActor* g : actors) source_->release(*g);
        }
        for (GoalActor* g : actors) free_(*g);
        return;
    }
    // After a grace period (v0.2.24), handed back to the client, which frees
    // them in its next turn (freeReturned; v0.2.31: its storage is its own,
    // single-threaded).
    source_->retiredOut_.fetch_add(1, std::memory_order_acq_rel);
    dispenser::retire([source = source_, free = free_, actors = std::move(actors)]() mutable {
        const std::lock_guard<std::mutex> lock(source->mutex_);
        source->returned_.push_back({std::move(free), std::move(actors)});
    });
}
