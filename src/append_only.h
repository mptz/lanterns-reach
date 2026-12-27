#pragma once
// An append-only array whose elements, once appended, are read by index
// from any thread while one thread appends (v0.2.31 e: the state table's
// rows, read by workers' meshing while the frame thread interns). Growing
// copies into an array twice the size and publishes it (release; a read
// acquires); the arrays it grew out of are kept until it goes, so a reader
// holding an older one still reads valid elements (at most as much again
// as the current array). An element never changes once appended.
//
// A reader may read index i only if it learnt of i through something that
// happens after the append (the id published by the appending thread, or
// a lock both took).

#include <atomic>
#include <cstddef>
#include <memory>
#include <vector>

template <class T>
class AppendOnlyArray {
public:
    AppendOnlyArray() = default;
    AppendOnlyArray(const AppendOnlyArray&) = delete;
    AppendOnlyArray& operator=(const AppendOnlyArray&) = delete;

    // Any thread (see above).
    const T& operator[](std::size_t i) const { return data_.load(std::memory_order_acquire)[i]; }

    // The appending thread only.
    std::size_t size() const { return size_; }
    std::size_t capacity() const { return capacity_; }
    void push_back(const T& v) {
        if (size_ == capacity_) grow();
        arrays_.back()[size_] = v;
        ++size_;
    }

private:
    void grow() {
        const std::size_t to = capacity_ ? capacity_ * 2 : 64;
        auto next = std::make_unique<T[]>(to);
        for (std::size_t i = 0; i < size_; ++i) next[i] = arrays_.back()[i];
        data_.store(next.get(), std::memory_order_release);
        arrays_.push_back(std::move(next));
        capacity_ = to;
    }
    std::atomic<T*> data_{nullptr};
    std::vector<std::unique_ptr<T[]>> arrays_;  // every array grown, the current last
    std::size_t size_ = 0, capacity_ = 0;
};
