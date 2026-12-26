#pragma once
// A slab with generations (sim/concurrency-model, "Ownership and borrowing";
// versions.md v0.2.21): objects of one type in stable slots, each slot with
// a generation that changes when it is freed, so a stored handle to a freed
// or reused slot is caught, fatally, rather than read. Slots never move
// (a deque of them), so a pointer from get() stays valid until the object is
// freed. Single-threaded; a client frees after a grace period through the
// Dispenser's reclamation where others may hold it (v0.2.24: goal actors).

#include <cstdint>
#include <deque>
#include <optional>
#include <utility>
#include <vector>

#include "fatal.h"

struct SlabHandle {
    std::uint32_t index = UINT32_MAX;
    std::uint32_t generation = 0;
    bool valid() const { return index != UINT32_MAX; }
    friend bool operator==(const SlabHandle&, const SlabHandle&) = default;
};

template <class T>
class Slab {
public:
    // Constructs a T in a free slot and returns its handle.
    template <class... Args>
    SlabHandle emplace(Args&&... args) {
        std::uint32_t i;
        if (!free_.empty()) {
            i = free_.back();
            free_.pop_back();
        } else {
            i = static_cast<std::uint32_t>(slots_.size());
            slots_.emplace_back();
        }
        Slot& s = slots_[i];
        s.value.emplace(std::forward<Args>(args)...);
        ++live_;
        return {i, s.generation};
    }
    // The object a handle names, fatally checked: the slot is live and of
    // the handle's generation.
    T& get(SlabHandle h) {
        FATAL_UNLESS(alive(h), "slab: a handle to a freed or reused slot");
        return *slots_[h.index].value;
    }
    const T& get(SlabHandle h) const {
        FATAL_UNLESS(alive(h), "slab: a handle to a freed or reused slot");
        return *slots_[h.index].value;
    }
    // Whether a handle still names its object.
    bool alive(SlabHandle h) const {
        return h.index < slots_.size() && slots_[h.index].value && slots_[h.index].generation == h.generation;
    }
    // Destroys the object; the slot's generation moves on, so every handle
    // to it is stale.
    void free(SlabHandle h) {
        FATAL_UNLESS(alive(h), "slab: freeing a freed or reused slot");
        Slot& s = slots_[h.index];
        s.value.reset();
        ++s.generation;
        free_.push_back(h.index);
        --live_;
    }
    std::size_t live() const { return live_; }

private:
    struct Slot {
        std::optional<T> value;
        std::uint32_t generation = 0;
    };
    std::deque<Slot> slots_;
    std::vector<std::uint32_t> free_;
    std::size_t live_ = 0;
};
