#pragma once
// Global quiescent-state-based reclamation (design/dispenser.md,
// "Reclamation"; model/QSBR.tla, checked in model/QSBR-RESULTS.md;
// versions.md v0.2.24): what an owner unlinks and retires is freed only once
// every thread that might still hold it has passed a quiescent point.
//
// - One grace-period counter G (64-bit, monotonic, from 1) and one word a
//   participating thread: a copy of G, or 0 while offline (one word, so a
//   scan never sees a counter and an offline flag out of step).
// - A quiescent point (a worker's turn's end, the frame's end): the thread
//   holds nothing borrowed; G copied with a full fence before (its reads of
//   shared objects are done) and after.
// - Offline (before a wait that may block), after a quiescent point: 0
//   stored. Online: G copied (not the old value: the model shows a stale
//   copy is safe but not live), with a full fence before any shared read.
// - retire(cleanup) after the owner has unlinked what it frees: a full
//   fence, then the tag t = G + 1 read after the unlink (t = G, or G read
//   before the unlink, is a use-after-free: the model's variants a and b).
// - An attempt (a worker asking for its next batch, while cleanups are
//   pending): G advanced one step by a compare-and-swap if a pending tag
//   exceeds it (a lost race scans anyway), then each online word read once,
//   and every cleanup pending when the attempt began whose tag every online
//   word has reached is run, here. A cleanup normally takes two attempts.
//
// While every worker sleeps, grace periods move by the frame thread's attempt
// each frame (dispenser::frameQuiescent; decided at v0.2.30 in place of a
// ticker).

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <vector>

class Qsbr {
public:
    // A participating thread's word (the Qsbr outlives it).
    class Participant {
        friend class Qsbr;
        std::atomic<std::uint64_t> word_{0};

    public:
        Participant() = default;
        Participant(const Participant&) = delete;
        Participant& operator=(const Participant&) = delete;
        bool online() const { return word_.load(std::memory_order_relaxed) != 0; }
    };

    Qsbr() = default;
    Qsbr(const Qsbr&) = delete;
    Qsbr& operator=(const Qsbr&) = delete;
    ~Qsbr();  // fatal with a cleanup still pending (it would never run)

    // A thread joins online (its word a copy of G); it leaves offline.
    Participant& join();
    void leave(Participant& p);

    void quiescent(Participant& p);
    void offline(Participant& p);
    void online(Participant& p);

    // After the unlink: freed by `cleanup`, run by a later attempt.
    void retire(std::function<void()> cleanup);
    // An attempt; returns how many cleanups it ran.
    std::size_t attempt();
    // Every pending cleanup run, with no participant online (a shutdown,
    // once the threads are offline or gone; tests). Fatal if one is online.
    void drain();

    std::uint64_t grace() const { return g_.load(std::memory_order_acquire); }
    std::size_t pending() const { return pendingCount_.load(std::memory_order_acquire); }
    // Counts (telemetry, tests): retired, freed, the most pending at once.
    std::uint64_t retired() const { return retired_.load(std::memory_order_relaxed); }
    std::uint64_t freed() const { return freed_.load(std::memory_order_relaxed); }
    std::size_t mostPending() const { return mostPending_.load(std::memory_order_relaxed); }
    // The oldest pending cleanup (v0.2.25 c; telemetry): its tag and when it
    // was retired (steady clock); none while nothing is pending. Kept at each
    // retire and each attempt's end, so a reader never waits on an attempt.
    struct Oldest {
        std::uint64_t tag = 0;
        std::chrono::steady_clock::time_point retiredAt{};
    };
    std::optional<Oldest> oldest() const;

private:
    struct Pending {
        std::uint64_t tag;
        std::function<void()> cleanup;
        std::int64_t retiredAtNs;  // the steady clock's
    };
    void keepOldest();  // under pendingMutex_: the least tag pending, and its time
    std::atomic<std::uint64_t> g_{1};
    std::mutex participantsMutex_;
    std::deque<Participant> participants_;  // stable addresses
    std::vector<Participant*> live_;
    std::mutex pendingMutex_;
    std::vector<Pending> pending_;
    std::atomic<std::size_t> pendingCount_{0}, mostPending_{0};
    std::atomic<std::uint64_t> retired_{0}, freed_{0};
    std::atomic<std::uint64_t> oldestTag_{0};  // 0: none pending
    std::atomic<std::int64_t> oldestAtNs_{0};
};
