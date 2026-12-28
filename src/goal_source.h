#pragma once
// GoalSource (engine/goal-source; versions.md v0.2.21 a): goal actors owned
// and registered by their client, each with the goal actors it depends on;
// a goal actor runs once its dependencies have completed, and its data is
// readable once it has. Withdrawing one abandons every dependent not yet
// started, recursively (the cascade). Freeing goes only through a cleanup,
// after the withdrawal.
//
// Threads (v0.2.31): one mutex guards its lists and every transition
// (registration, withdrawal, the pull and its ranking, completion, the
// counts); a goal actor's turn runs outside it. The states are atomics with
// the design's orderings, so a client reads a goal actor's state without
// the lock (Completed, acquire: its data readable). Cleanups retire through
// QSBR while the Dispenser runs (v0.2.24) and hand the goal actors back to
// the client, which frees them in its own turn (freeReturned).
//
// Built-in checks (fatal in every build): a goal actor is registered once,
// after its dependencies; withdrawn exactly once, and only if registered; a
// withdrawn goal actor is never pulled; a cleanup takes only goal actors
// withdrawn (or never registered), and a running one only when it retires
// them through reclamation; a registered goal actor is destroyed only
// by a cleanup.

#include <array>
#include <atomic>
#include <mutex>
#include <cstdint>
#include <functional>
#include <random>
#include <span>
#include <string>
#include <vector>

#include "dispenser_source.h"

enum class GoalState : std::uint8_t { Unregistered, Pending, Running, Completed, Abandoned };
const char* goalStateName(GoalState s);

// Higher runs first. A dependency ranks at least as high as its Pending
// dependents (no priority inversion).
using GoalPriority = DispenserPriority;

class GoalSource;
class GoalCleanup;

// Passkeys. A goal actor's turn is given a GoalTurn, which only GoalSource
// makes; a client's turn (the terrain's: the Surveyor's turn, on the urgent
// worker from v0.2.32) makes its own ClientTurn.
class GoalTurn {
    GoalTurn() = default;
    friend class GoalSource;
};
class ClientTurn {
public:
    ClientTurn() = default;
};

class GoalActor {
public:
    GoalActor(const GoalActor&) = delete;
    GoalActor& operator=(const GoalActor&) = delete;
    // Acquire: Completed means its data is readable.
    GoalState state() const { return state_.load(std::memory_order_acquire); }
    bool withdrawn() const { return withdrawn_.load(std::memory_order_acquire); }
    GoalPriority priority() const { return priority_; }
    virtual std::string describe() const = 0;  // logs, telemetry, replay

protected:
    GoalActor() = default;
    // A registered goal actor may be destroyed only by its cleanup.
    virtual ~GoalActor();
    // Reads its inputs, writes its own data; runs once.
    virtual void runTurn(GoalTurn&) = 0;
    // For a long turn's yield points (relaxed: missing it costs only work).
    bool withdrawn(GoalTurn&) const { return withdrawn_.load(std::memory_order_relaxed); }
    // Ends the turn Abandoned (a failure), whether or not it was withdrawn.
    void abandonTurn(GoalTurn&) { abandonedInTurn_ = true; }

private:
    friend class GoalSource;
    friend class GoalCleanup;
    std::atomic<GoalState> state_{GoalState::Unregistered};
    std::atomic<bool> withdrawn_{false};
    std::uint32_t unmet_ = 0;                  // dependencies not yet completed
    std::vector<GoalActor*> dependencies_;     // until it is terminal
    std::vector<GoalActor*> dependents_;       // those not yet terminal
    GoalPriority priority_ = 0;
    bool abandonedInTurn_ = false;
    bool released_ = false;                    // set by its cleanup
};

// A Dispenser source (v0.2.23 b), privately: only the Dispenser pulls it
// that way. The inline executor's pull and run stay for tests (tests keep an
// inline executor).
class GoalSource : private DispenserSource {
public:
    // Registered as a source under `parent` (the app's terrain, under
    // System); the client's ranking within a class (its cost of each runnable
    // goal actor, against current state), or a seeded random order (tests of
    // order independence, --goal-order). Deregistered before it goes.
    DispenserNode registerWith(DispenserNode parent);
    void deregister();
    void setRanking(std::function<double(const GoalActor&)> cost) { ranking_ = std::move(cost); }
    void setRandomOrder(std::mt19937_64* rng) { random_ = rng; }

    // Registers `g` with its dependencies, each already registered. It is
    // Pending until they complete, then runnable; Abandoned at once if any
    // is abandoned or withdrawn.
    void registerGoal(ClientTurn&, GoalActor& g, std::span<GoalActor* const> deps, GoalPriority priority);
    // Marks each withdrawn; a Pending one is abandoned, and every Pending
    // dependent of each, recursively. A Running one runs to its end and is
    // then abandoned; a Completed one stays Completed (its data readable
    // until freed). After the client's unlink, before its cleanup.
    void withdraw(ClientTurn&, std::span<GoalActor* const> gs);
    void withdraw(ClientTurn& t, GoalActor& g) {
        GoalActor* one[] = {&g};
        withdraw(t, one);
    }

    // The inline executor's side (the Dispenser's pull from v0.2.23):
    // claims the best runnable goal actor (the highest effective priority,
    // then the lowest `cost`, the client's ranking against current state)
    // and marks it Running; nullptr if none is runnable. With `eligible`,
    // only those it accepts are considered (a client's budget for a kind of
    // work, v0.2.22 a); nullptr if none is.
    GoalActor* pull(const std::function<double(const GoalActor&)>& cost,
                    const std::function<bool(const GoalActor&)>& eligible = nullptr);
    // Claims a runnable goal actor chosen at random (for tests of order
    // independence), among those `eligible` accepts if given.
    GoalActor* pullRandom(std::mt19937_64& rng, const std::function<bool(const GoalActor&)>& eligible = nullptr);
    // Runs a pulled goal actor's turn, then ends it: Completed (its
    // dependents' counts drop, those at 0 becoming runnable), or Abandoned if
    // it was withdrawn or abandoned itself.
    void run(GoalActor& g);

    std::size_t runnable() const {
        const std::lock_guard<std::mutex> lock(mutex_);
        return runnable_.size();
    }
    std::size_t registered() const {
        const std::lock_guard<std::mutex> lock(mutex_);
        return registered_;
    }
    // Whether a goal actor not yet terminal depends on `g` (its client retires
    // it only once none does: withdrawing it would abandon them).
    bool hasDependents(const GoalActor& g) const {
        const std::lock_guard<std::mutex> lock(mutex_);
        return !g.dependents_.empty();
    }
    // What the ranking reads changes (the client's viewpoint, a goal actor's
    // rank): `f` runs under the mutex, so no pull ranks against a half-made
    // change, and the source readvertises after it.
    void update(ClientTurn&, const std::function<void()>& f);
    // Goal actors whose cleanups' grace periods have passed, freed now, in
    // the client's turn (its storage is the client's; v0.2.31: frees by the
    // owner). Returns how many were freed.
    std::size_t freeReturned(ClientTurn&);

    // Counts (v0.2.25 a; telemetry, the goals tab): goal actors by state,
    // registered and not yet freed (Unregistered unused), kept as states
    // change; and totals since the start. Relaxed: counts, not
    // synchronisation.
    struct Totals {
        std::uint64_t registered = 0, run = 0, completed = 0;
        std::uint64_t abandonedUnrun = 0;  // withdrawn while Pending, or by the cascade (or dead at registration)
        std::uint64_t abandonedRun = 0;    // withdrawn while Running, or a failed turn
        std::uint64_t freed = 0;
    };
    std::size_t count(GoalState s) const { return byState_[static_cast<std::size_t>(s)].load(std::memory_order_relaxed); }
    // The counts by state, the runnable and the registered, taken under the
    // mutex with `f` (a client's read of its goal actors' states): no
    // transition falls between them, so they agree however workers run
    // (v0.2.31: the client's validation).
    struct Counts {
        std::array<std::size_t, 5> byState{};
        std::size_t runnable = 0, registered = 0;
    };
    Counts countsWith(const std::function<void()>& f) const;
    Totals totals() const;
    // Cleanups retired and not yet freed (v0.2.24; freed by freeReturned from
    // v0.2.31): a client waits for them (dispenser::reclaim, then
    // freeReturned) before its goal actors' storage goes.
    int retiredOut() const { return retiredOut_.load(std::memory_order_acquire); }

private:
    void abandon(GoalActor& g);   // Pending → Abandoned, with the cascade
    void cascade(GoalActor& g);   // abandons g's Pending dependents
    void detach(GoalActor& g);    // a terminal goal actor leaves its dependencies' lists
    void makeRunnable(GoalActor& g);
    void unrun(GoalActor& g);     // leaves the runnable set
    GoalPriority effective(const GoalActor& g) const;
    void setState(GoalActor& g, GoalState s);  // the store, and the counts by state
    GoalActor* claim(GoalActor* g);            // under the mutex: Runnable → Running
    void release(GoalActor& g);                // under the mutex: a freed goal actor out of the counts
    mutable std::mutex mutex_;
    // Cleanups past their grace period, waiting for the client's turn: each
    // with the client's free function (v0.2.31).
    struct Returned {
        std::function<void(GoalActor&)> free;
        std::vector<GoalActor*> actors;
    };
    std::vector<Returned> returned_;  // under mutex_
    std::vector<GoalActor*> runnable_;
    std::size_t registered_ = 0;  // registered and not yet freed
    std::array<std::atomic<std::size_t>, 5> byState_{};
    std::atomic<std::uint64_t> registeredTotal_{0}, runTotal_{0}, completedTotal_{0}, abandonedUnrun_{0}, abandonedRun_{0}, freedTotal_{0};
    std::atomic<int> retiredOut_{0};
    // DispenserSource: a pull by the ranking (or the random order) within
    // the budget's filter; a batch of one, so nothing to return; the turn.
    std::optional<Batch> pullBatch(const Budget& budget) override;
    void returnRemainder(Batch remainder) override;
    void runBatch(Batch& batch) override;
    void readvertise();  // whenever the runnable set may have changed
    std::function<double(const GoalActor&)> ranking_;
    std::mt19937_64* random_ = nullptr;
    friend class GoalCleanup;
};

// Frees goal actors once withdrawn: the only way a registered goal actor is
// destroyed. One per client turn carries everything that turn withdrew.
// `free` destroys the object (the client's slab); run() retires it through the
// Dispenser's reclamation, freed after a grace period (v0.2.24), or frees at
// once (no Dispenser; or `now`, a source being destroyed).
class GoalCleanup {
public:
    // `now`: freed at once (a source being destroyed: nothing of it in
    // flight; or no Dispenser running, the tests' inline executor); else
    // retired through the Dispenser's reclamation (v0.2.24), freed after a
    // grace period.
    GoalCleanup(GoalSource& source, std::function<void(GoalActor&)> free, bool now = false)
        : source_(&source), free_(std::move(free)), now_(now) {}
    GoalCleanup(const GoalCleanup&) = delete;
    GoalCleanup& operator=(const GoalCleanup&) = delete;
    ~GoalCleanup() { run(); }
    void add(GoalActor& g);
    void run();
    std::size_t size() const { return actors_.size(); }

private:
    GoalSource* source_;
    std::function<void(GoalActor&)> free_;
    std::vector<GoalActor*> actors_;
    bool now_ = false;
};
