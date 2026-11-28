#include "mesh_pool.h"

#include <algorithm>

#include "fatal.h"

namespace {
std::uint64_t aligned(std::uint64_t bytes) { return (bytes + MeshPool::kAlignment - 1) / MeshPool::kAlignment * MeshPool::kAlignment; }
}  // namespace

MeshPool::MeshPool(std::uint64_t bufferBytes, std::uint32_t maxBuffers, CreateBuffer create)
    : bufferBytes_(bufferBytes), maxBuffers_(maxBuffers), create_(std::move(create)) {
    FATAL_UNLESS(bufferBytes_ % kAlignment == 0 && maxBuffers_ >= 1, "mesh pool: bad shape");
    blocks_.reserve(maxBuffers_);
    slots_.reserve(kReservedSlots);  // so a new high of live ranges allocates nothing (up to this many)
    freeSlots_.reserve(kReservedSlots);
}

MeshPool::~MeshPool() {
    clear();
    for (VmaVirtualBlock b : blocks_) vmaDestroyVirtualBlock(b);
}

std::optional<PoolRange> MeshPool::allocate(std::uint64_t bytes) {
    FATAL_UNLESS(bytes > 0 && bytes <= bufferBytes_, "mesh pool: a range larger than a pool buffer");
    VmaVirtualAllocationCreateInfo ci{};
    ci.size = aligned(bytes);
    ci.alignment = kAlignment;
    for (std::uint32_t b = 0;; ++b) {
        if (b == blocks_.size()) {
            // Every buffer refused: if one had the bytes free, only
            // fragmentation stopped it.
            for (VmaVirtualBlock vb : blocks_) {
                VmaStatistics st{};
                vmaGetVirtualBlockStatistics(vb, &st);
                if (st.blockBytes - st.allocationBytes >= ci.size) {
                    ++misses_;
                    break;
                }
            }
            if (blocks_.size() == maxBuffers_) return std::nullopt;  // full: the caller waits
            VmaVirtualBlockCreateInfo bci{};
            bci.size = bufferBytes_;
            VmaVirtualBlock block = VK_NULL_HANDLE;
            FATAL_UNLESS(vmaCreateVirtualBlock(&bci, &block) == VK_SUCCESS, "mesh pool: vmaCreateVirtualBlock failed");
            create_(b, bufferBytes_);
            blocks_.push_back(block);
        }
        VmaVirtualAllocation allocation = VK_NULL_HANDLE;
        VkDeviceSize offset = 0;
        if (vmaVirtualAllocate(blocks_[b], &ci, &allocation, &offset) != VK_SUCCESS) continue;
        FATAL_UNLESS(offset % kAlignment == 0 && offset + ci.size <= bufferBytes_, "mesh pool: a range outside its buffer (built-in checks)");
        std::uint32_t s;
        if (freeSlots_.empty()) {
            s = static_cast<std::uint32_t>(slots_.size());
            slots_.emplace_back();
        } else {
            s = freeSlots_.back();
            freeSlots_.pop_back();
        }
        Slot& slot = slots_[s];
        slot.allocation = allocation;
        slot.info = {b, offset, bytes};
        slot.live = true;
        liveBytes_ += ci.size;
        ++liveRanges_;
        return PoolRange{s, slot.generation};
    }
}

const MeshPool::Slot& MeshPool::slot(PoolRange range) const {
    FATAL_UNLESS(range.valid() && range.slot < slots_.size(), "mesh pool: no such range");
    const Slot& s = slots_[range.slot];
    FATAL_UNLESS(s.live && s.generation == range.generation, "mesh pool: a stale range (freed, or another generation's; built-in checks)");
    return s;
}

bool MeshPool::live(PoolRange range) const {
    return range.valid() && range.slot < slots_.size() && slots_[range.slot].live && slots_[range.slot].generation == range.generation;
}

const RangeInfo& MeshPool::info(PoolRange range) const { return slot(range).info; }

void MeshPool::free(PoolRange range) {
    const Slot& checked = slot(range);
    Slot& s = slots_[range.slot];
    (void)checked;
    vmaVirtualFree(blocks_[s.info.buffer], s.allocation);
    liveBytes_ -= aligned(s.info.size);
    --liveRanges_;
    s = Slot{.generation = s.generation + 1};
    freeSlots_.push_back(range.slot);
}

void MeshPool::clear() {
    for (std::uint32_t i = 0; i < slots_.size(); ++i)
        if (slots_[i].live) free(PoolRange{i, slots_[i].generation});
}

MeshPool::Health MeshPool::health() const {
    Health h;
    h.buffers = buffers();
    h.ranges = liveRanges_;
    for (VmaVirtualBlock b : blocks_) {
        VmaDetailedStatistics st{};
        vmaCalculateVirtualBlockStatistics(b, &st);
        h.capacity += st.statistics.blockBytes;
        h.used += st.statistics.allocationBytes;
        const std::uint64_t free = st.statistics.blockBytes - st.statistics.allocationBytes;
        h.free += free;
        // With no unused range VMA leaves the maximum at 0; an empty block is
        // one free range.
        const std::uint64_t largest = st.statistics.allocationCount == 0 ? st.statistics.blockBytes : st.unusedRangeSizeMax;
        h.largestFree = std::max(h.largestFree, largest);
        if (free > 0) h.bufferContiguityMin = std::min(h.bufferContiguityMin, static_cast<double>(largest) / static_cast<double>(free));
    }
    return h;
}

void MeshPool::spotCheck() const {
    std::uint64_t vma = 0;
    for (VmaVirtualBlock b : blocks_) {
        VmaStatistics st{};
        vmaGetVirtualBlockStatistics(b, &st);
        vma += st.allocationBytes;
    }
    FATAL_UNLESS(vma == liveBytes_, "mesh pool: live bytes don't match the allocator's (spot check)");
}
