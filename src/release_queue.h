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
#include <deque>
#include <utility>

#include "fatal.h"

template <class T>
class ReleaseQueue {
public:
    // Holds `item` until the GPU completes `value`.
    void retire(std::uint64_t value, T item) {
        FATAL_UNLESS(items_.empty() || items_.back().first <= value, "release queue: retired out of timeline order");
        items_.emplace_back(value, std::move(item));
    }
    // Frees everything whose value is at or below `completed`, the
    // semaphore's value read this frame; `submitted` is the last value
    // signalled by a submission.
    void collect(std::uint64_t completed, std::uint64_t submitted) {
        FATAL_UNLESS(completed >= completed_, "timeline: the completed value went backwards");
        FATAL_UNLESS(completed <= submitted, "timeline: completed past the last submission");
        completed_ = completed;
        while (!items_.empty() && items_.front().first <= completed) items_.pop_front();
    }
    // The same, handing each released item to `release` first (staging
    // blocks go back to their pool rather than being destroyed).
    template <class F>
    void collect(std::uint64_t completed, std::uint64_t submitted, F&& release) {
        FATAL_UNLESS(completed >= completed_, "timeline: the completed value went backwards");
        FATAL_UNLESS(completed <= submitted, "timeline: completed past the last submission");
        completed_ = completed;
        while (!items_.empty() && items_.front().first <= completed) {
            release(std::move(items_.front().second));
            items_.pop_front();
        }
    }
    std::size_t size() const { return items_.size(); }
    // Frees everything (the device is idle).
    void clear() { items_.clear(); }

private:
    std::deque<std::pair<std::uint64_t, T>> items_;
    std::uint64_t completed_ = 0;
};
