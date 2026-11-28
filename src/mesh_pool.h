#pragma once
// The device mesh pool's range bookkeeping (versions.md v0.2.6 step c;
// sim/concurrency-model, "Range management in the device mesh pool"): a few
// large pool buffers, each with a VMA virtual block (TLSF) tracking which
// byte ranges hold meshes. Pure CPU bookkeeping, owned by the frame thread:
// the buffers themselves come from a callback (device-local VMA buffers in
// the renderer; nothing in tests), so it is tested without a device.
//
// A range is named by a handle (slot, generation); freeing a slot bumps its
// generation, so a stale handle (a double free, a record or move of a freed
// range) is fatal, in every build. Every allocation is checked to lie inside
// its buffer. spotCheck() compares the live bytes with VMA's own count.

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include <vk_mem_alloc.h>

struct PoolRange {
    static constexpr std::uint32_t kNone = 0xFFFFFFFFu;
    std::uint32_t slot = kNone;
    std::uint32_t generation = 0;
    bool valid() const { return slot != kNone; }
};

struct RangeInfo {
    std::uint32_t buffer = 0;  // which pool buffer
    std::uint64_t offset = 0;  // bytes into it
    std::uint64_t size = 0;    // bytes (as asked, before alignment)
};

class MeshPool {
public:
    static constexpr std::uint64_t kAlignment = 16;  // quads are 8 bytes; 16 for any later record
    static constexpr std::size_t kReservedSlots = 4096;  // live ranges held without allocating

    // Creates pool buffer `index` of `bytes` (frame thread only).
    using CreateBuffer = std::function<void(std::uint32_t index, std::uint64_t bytes)>;

    MeshPool(std::uint64_t bufferBytes, std::uint32_t maxBuffers, CreateBuffer create);
    ~MeshPool();
    MeshPool(const MeshPool&) = delete;
    MeshPool& operator=(const MeshPool&) = delete;

    // A range of `bytes`, in the first buffer with room, else a new buffer
    // (up to the cap); nothing if every buffer is full and the cap reached
    // (the caller waits). Fatal for more than a whole buffer.
    std::optional<PoolRange> allocate(std::uint64_t bytes);
    void free(PoolRange range);
    const RangeInfo& info(PoolRange range) const;  // fatal if stale
    bool live(PoolRange range) const;
    // Frees every live range (shutdown, the device idle).
    void clear();

    struct Health {
        std::uint64_t capacity = 0, used = 0, free = 0, largestFree = 0;
        std::uint32_t buffers = 0, ranges = 0;
        // Per buffer: the lowest contiguity of any buffer with free space (a
        // range must fit in one buffer, so this is what fragmentation costs;
        // the overall figure also falls when free space is split between
        // buffers, which costs nothing).
        double bufferContiguityMin = 1.0;
        // The health metric: the largest free range over all free space (1
        // when free space is one range; low when it is in scraps), and
        // occupancy, live bytes over capacity.
        double contiguity() const { return free ? static_cast<double>(largestFree) / static_cast<double>(free) : 1.0; }
        double occupancy() const { return capacity ? static_cast<double>(used) / static_cast<double>(capacity) : 0.0; }
    };
    Health health() const;  // walks VMA's statistics: not per frame
    // Live bytes, by our own count, against VMA's: fatal on a mismatch.
    void spotCheck() const;

    std::uint64_t bufferBytes() const { return bufferBytes_; }
    std::uint32_t buffers() const { return static_cast<std::uint32_t>(blocks_.size()); }
    // Allocations refused although the free space added up to enough: what
    // fragmentation has actually cost (a buffer added at the cap, or a mesh
    // made to wait).
    std::uint64_t fragmentationMisses() const { return misses_; }

private:
    friend struct MeshPoolTestAccess;
    struct Slot {
        VmaVirtualAllocation allocation = VK_NULL_HANDLE;
        RangeInfo info;
        std::uint32_t generation = 0;
        bool live = false;
    };
    const Slot& slot(PoolRange range) const;

    std::uint64_t bufferBytes_;
    std::uint32_t maxBuffers_;
    CreateBuffer create_;
    std::vector<VmaVirtualBlock> blocks_;
    std::vector<Slot> slots_;
    std::vector<std::uint32_t> freeSlots_;
    std::uint64_t liveBytes_ = 0;  // aligned sizes, as VMA counts them
    std::uint32_t liveRanges_ = 0;
    std::uint64_t misses_ = 0;
};
