#pragma once
// Deferred release by timeline value (versions.md v0.2.6;
// sim/concurrency-model, "Meshes and the GPU"). The renderer numbers its
// submissions with a timeline semaphore; anything the GPU may still read
// (a replaced mesh's buffers, later staging blocks and pool ranges) is
// retired with the value of the last submission that could read it, and
// freed (destroyed) once the semaphore has reached that value. CPU only, so
// it is tested without a device.
//
// Built-in checks (fatal in every build): values are retired in
// non-decreasing order; the completed value never goes backwards and never
// passes the last submitted one. Nothing is freed before its value
// completes, by construction: collect() frees only what is at or below it.

#include <cstdint>
#include <vector>
#include <utility>

#include "fatal.h"

template <class T>
class ReleaseQueue {
public:
    // Holds `item` until the GPU completes `value`.
    void retire(std::uint64_t value, T item) {
        FATAL_UNLESS(head_ == items_.size() || items_.back().first <= value, "release queue: retired out of timeline order");
        items_.emplace_back(value, std::move(item));
    }
    // Frees everything whose value is at or below `completed`, the
    // semaphore's value read this frame; `submitted` is the last value
    // signalled by a submission.
    void collect(std::uint64_t completed, std::uint64_t submitted) {
        collect(completed, submitted, [](T) {});
    }
    // The same, handing each released item to `release` first (staging
    // blocks go back to their pool rather than being destroyed).
    template <class F>
    void collect(std::uint64_t completed, std::uint64_t submitted, F&& release) {
        FATAL_UNLESS(completed >= completed_, "timeline: the completed value went backwards");
        FATAL_UNLESS(completed <= submitted, "timeline: completed past the last submission");
        completed_ = completed;
        while (head_ < items_.size() && items_[head_].first <= completed) {
            release(std::move(items_[head_].second));
            ++head_;
        }
        // A vector used as a queue: what is released at the front is erased
        // once it is most of the vector, so its capacity settles and steady
        // state allocates nothing.
        if (head_ == items_.size()) {
            items_.clear();
            head_ = 0;
        } else if (head_ > 64 && head_ * 2 > items_.size()) {
            items_.erase(items_.begin(), items_.begin() + static_cast<std::ptrdiff_t>(head_));
            head_ = 0;
        }
    }
    std::size_t size() const { return items_.size() - head_; }
    void reserve(std::size_t n) { items_.reserve(n); }
    // Frees everything (the device is idle).
    void clear() {
        items_.clear();
        head_ = 0;
    }

private:
    std::vector<std::pair<std::uint64_t, T>> items_;
    std::size_t head_ = 0;
    std::uint64_t completed_ = 0;
};
