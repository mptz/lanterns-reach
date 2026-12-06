#pragma once
// Scratch memory for the noise's batches, internal to the Cartographer:
// grown as needed and never value-initialized (every element is written
// before it is read), so a large grid costs no zeroing. Held per thread and
// kept between calls.

#include <cstddef>
#include <memory>
#include <span>

namespace cartographer {

template <class T>
class ScratchBuffer {
public:
    // At least n elements, contents unspecified.
    std::span<T> take(std::size_t n) {
        if (n > capacity_) {
            data_ = std::make_unique_for_overwrite<T[]>(n);
            capacity_ = n;
        }
        return {data_.get(), n};
    }

private:
    std::unique_ptr<T[]> data_;
    std::size_t capacity_ = 0;
};

}  // namespace cartographer
