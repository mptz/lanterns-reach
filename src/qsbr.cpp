#include "qsbr.h"

#include <algorithm>
#include <limits>

#include "fatal.h"

Qsbr::~Qsbr() { FATAL_UNLESS(pendingCount_.load() == 0, "QSBR destroyed with cleanups pending"); }

Qsbr::Participant& Qsbr::join() {
    const std::lock_guard<std::mutex> lock(participantsMutex_);
    Participant& p = participants_.emplace_back();
    live_.push_back(&p);
    online(p);
    return p;
}

void Qsbr::leave(Participant& p) {
    offline(p);
    const std::lock_guard<std::mutex> lock(participantsMutex_);
    std::erase(live_, &p);
}

void Qsbr::quiescent(Participant& p) {
    // Its reads of shared objects done before the copy; the copy seen
    // before anything it reads after.
    std::atomic_thread_fence(std::memory_order_seq_cst);
    p.word_.store(g_.load(std::memory_order_seq_cst), std::memory_order_seq_cst);
    std::atomic_thread_fence(std::memory_order_seq_cst);
}

void Qsbr::offline(Participant& p) {
    std::atomic_thread_fence(std::memory_order_seq_cst);
    p.word_.store(0, std::memory_order_seq_cst);
    std::atomic_thread_fence(std::memory_order_seq_cst);
}

void Qsbr::online(Participant& p) {
    // A copy of G, not the old value (live, not only safe); before any
    // shared read.
    p.word_.store(g_.load(std::memory_order_seq_cst), std::memory_order_seq_cst);
    std::atomic_thread_fence(std::memory_order_seq_cst);
}

void Qsbr::retire(std::function<void()> cleanup) {
    // The unlink's stores before the load of G: t = G + 1, read after it.
    std::atomic_thread_fence(std::memory_order_seq_cst);
    const std::uint64_t tag = g_.load(std::memory_order_seq_cst) + 1;
    const std::int64_t at = std::chrono::steady_clock::now().time_since_epoch() / std::chrono::nanoseconds(1);
    const std::lock_guard<std::mutex> lock(pendingMutex_);
    pending_.push_back({tag, std::move(cleanup), at});
    if (oldestTag_.load(std::memory_order_relaxed) == 0) {  // else an older one (an attempt's end recounts)
        oldestAtNs_.store(at, std::memory_order_relaxed);
        oldestTag_.store(tag, std::memory_order_relaxed);
    }
    const std::size_t n = pendingCount_.fetch_add(1, std::memory_order_acq_rel) + 1;
    retired_.fetch_add(1, std::memory_order_relaxed);
    std::size_t most = mostPending_.load(std::memory_order_relaxed);
    while (n > most && !mostPending_.compare_exchange_weak(most, n, std::memory_order_relaxed)) {
    }
}

std::size_t Qsbr::attempt() {
    if (pendingCount_.load(std::memory_order_acquire) == 0) return 0;
    // The cleanups pending as the attempt begins (others wait for the next).
    std::vector<Pending> now;
    {
        const std::lock_guard<std::mutex> lock(pendingMutex_);
        now.swap(pending_);
    }
    std::uint64_t maxTag = 0;
    for (const Pending& c : now) maxTag = std::max(maxTag, c.tag);
    // One step, if a tag exceeds G; a lost race scans anyway.
    std::uint64_t g = g_.load(std::memory_order_seq_cst);
    if (maxTag > g) (void)g_.compare_exchange_strong(g, g + 1, std::memory_order_seq_cst);
    // Each online word once, in any order: the least of them bounds what
    // every thread has reached.
    std::uint64_t least = std::numeric_limits<std::uint64_t>::max();
    {
        const std::lock_guard<std::mutex> lock(participantsMutex_);
        for (const Participant* p : live_) {
            const std::uint64_t w = p->word_.load(std::memory_order_seq_cst);
            if (w != 0) least = std::min(least, w);
        }
    }
    std::vector<Pending> left;
    std::size_t ran = 0;
    for (Pending& c : now) {
        if (c.tag <= least) {
            c.cleanup();
            ++ran;
        } else {
            left.push_back(std::move(c));
        }
    }
    {
        const std::lock_guard<std::mutex> lock(pendingMutex_);
        for (Pending& c : left) pending_.push_back(std::move(c));
        keepOldest();
    }
    pendingCount_.fetch_sub(ran, std::memory_order_acq_rel);
    freed_.fetch_add(ran, std::memory_order_relaxed);
    return ran;
}

void Qsbr::drain() {
    {
        const std::lock_guard<std::mutex> lock(participantsMutex_);
        for (const Participant* p : live_) FATAL_UNLESS(p->word_.load() == 0, "QSBR drained with a participant online");
    }
    std::vector<Pending> now;
    {
        const std::lock_guard<std::mutex> lock(pendingMutex_);
        now.swap(pending_);
    }
    for (Pending& c : now) c.cleanup();
    {
        const std::lock_guard<std::mutex> lock(pendingMutex_);
        keepOldest();
    }
    pendingCount_.fetch_sub(now.size(), std::memory_order_acq_rel);
    freed_.fetch_add(now.size(), std::memory_order_relaxed);
}

void Qsbr::keepOldest() {
    const Pending* o = nullptr;
    for (const Pending& c : pending_)
        if (!o || c.tag < o->tag || (c.tag == o->tag && c.retiredAtNs < o->retiredAtNs)) o = &c;
    oldestAtNs_.store(o ? o->retiredAtNs : 0, std::memory_order_relaxed);
    oldestTag_.store(o ? o->tag : 0, std::memory_order_relaxed);
}

std::optional<Qsbr::Oldest> Qsbr::oldest() const {
    const std::uint64_t tag = oldestTag_.load(std::memory_order_relaxed);
    if (tag == 0) return std::nullopt;
    // Two loads: a reader racing an attempt may pair one cleanup's tag with
    // another's time, for a moment (telemetry only).
    const std::chrono::nanoseconds at(oldestAtNs_.load(std::memory_order_relaxed));
    return Oldest{tag, std::chrono::steady_clock::time_point(std::chrono::duration_cast<std::chrono::steady_clock::duration>(at))};
}
