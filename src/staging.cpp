#include "staging.h"

#include <algorithm>
#include <cstring>

#include "fatal.h"
#include "world_query.h"

StagingPool::StagingPool(std::size_t capBlocks, Allocate allocate) : cap_(capBlocks), allocate_(std::move(allocate)) {
    memory_.reserve(cap_);
    state_.reserve(cap_);
    free_.reserve(cap_);
    spareChains_.reserve(kReservedChains);
}

std::size_t StagingPool::grow(std::size_t blocks) {
    const std::size_t n = std::min(blocks, cap_ - memory_.size());
    for (std::size_t i = 0; i < n; ++i) {
        const auto index = static_cast<std::uint32_t>(memory_.size());
        memory_.push_back(allocate_(index));
        state_.push_back(BlockState::Free);
        ++counts_[static_cast<std::size_t>(BlockState::Free)];
        const std::lock_guard lock(mutex_);
        free_.push_back(index);
    }
    return n;
}

std::size_t StagingPool::takeShortfall() {
    const std::lock_guard lock(mutex_);
    return std::exchange(shortfall_, 0);
}

void StagingPool::move(std::uint32_t block, BlockState from, BlockState to) {
    FATAL_UNLESS(block < state_.size(), "staging: no such block");
    FATAL_UNLESS(state_[block] == from, "staging: a block left a state it wasn't in (invariant/concurrency/staging-block-one-owner)");
    state_[block] = to;
    --counts_[static_cast<std::size_t>(from)];
    ++counts_[static_cast<std::size_t>(to)];
}

bool StagingPool::take(std::size_t n, std::vector<std::uint32_t>& chain) {
    FATAL_UNLESS(n <= cap_, "staging: a mesh larger than the whole staging cap");
    chain.clear();
    {
        const std::lock_guard lock(mutex_);
        if (free_.size() < n) {
            shortfall_ = std::max(shortfall_, n - free_.size());
            return false;
        }
        chain.assign(free_.end() - static_cast<std::ptrdiff_t>(n), free_.end());
        free_.resize(free_.size() - n);
    }
    for (const std::uint32_t b : chain) move(b, BlockState::Free, BlockState::Filling);
    return true;
}

std::vector<std::uint32_t> StagingPool::spareChain() {
    {
        const std::lock_guard lock(mutex_);
        if (!spareChains_.empty()) {
            std::vector<std::uint32_t> c = std::move(spareChains_.back());
            spareChains_.pop_back();
            return c;
        }
    }
    // A new chain vector holds the longest chain there can be, so no chain
    // ever regrows (1 KB at the 256-block cap).
    std::vector<std::uint32_t> c;
    c.reserve(cap_);
    return c;
}

void StagingPool::recycleChain(std::vector<std::uint32_t>&& chain) {
    chain.clear();
    if (chain.capacity() == 0) return;
    const std::lock_guard lock(mutex_);
    spareChains_.push_back(std::move(chain));
}

void StagingPool::abandon(std::span<const std::uint32_t> chain) {
    for (const std::uint32_t b : chain) move(b, BlockState::Filling, BlockState::Free);
    const std::lock_guard lock(mutex_);
    free_.insert(free_.end(), chain.begin(), chain.end());
}

void StagingPool::handOff(std::span<const std::uint32_t> chain) {
    for (const std::uint32_t b : chain) move(b, BlockState::Filling, BlockState::Handed);
}

void StagingPool::inFlight(std::span<const std::uint32_t> chain) {
    for (const std::uint32_t b : chain) move(b, BlockState::Handed, BlockState::Flight);
}

bool StagingPool::giveBack(std::vector<std::uint32_t>& pending, BlockState from) {
    FATAL_UNLESS(from == BlockState::Handed || from == BlockState::Flight, "staging: only handed or in-flight blocks are given back");
    std::unique_lock lock(mutex_, std::try_to_lock);
    if (!lock.owns_lock()) return false;
    for (const std::uint32_t b : pending) move(b, from, BlockState::Free);
    free_.insert(free_.end(), pending.begin(), pending.end());
    pending.clear();
    return true;
}

void StagingPool::spotCheck() const {
    std::array<std::size_t, kBlockStates> recount{};
    for (const BlockState s : state_) ++recount[static_cast<std::size_t>(s)];
    FATAL_UNLESS(recount == counts_, "staging: block counts by state don't add up (spot check)");
    const std::lock_guard lock(mutex_);
    FATAL_UNLESS(free_.size() == counts_[static_cast<std::size_t>(BlockState::Free)],
                 "staging: the free stack doesn't hold every free block (spot check)");
}

void DescriptorQueue::push(MeshDescriptor d) {
    const std::lock_guard lock(mutex_);
    queued_.push_back(std::move(d));
}

bool DescriptorQueue::takeAll(std::vector<MeshDescriptor>& out) {
    out.clear();
    std::unique_lock lock(mutex_, std::try_to_lock);
    if (!lock.owns_lock()) return false;
    std::swap(out, queued_);
    return true;
}

std::size_t DescriptorQueue::size() const {
    const std::lock_guard lock(mutex_);
    return queued_.size();
}

bool stageMesh(StagingPool& pool, DescriptorQueue& queue, std::uint32_t item, std::uint64_t version, const WorldMesh& mesh) {
    MeshDescriptor d{.item = item,
                     .version = version,
                     .counts = {static_cast<std::uint32_t>(mesh.quads.size()), static_cast<std::uint32_t>(mesh.translucentQuads.size()),
                                static_cast<std::uint32_t>(mesh.cutoutQuads.size())},
                     .origin = mesh.origin,
                     .cellLog2 = mesh.cellLog2};
    d.chain = pool.spareChain();
    const std::uint64_t quads = d.quads();
    const std::size_t blocks = static_cast<std::size_t>((quads + StagingPool::kQuadsPerBlock - 1) / StagingPool::kQuadsPerBlock);
    if (!pool.take(blocks, d.chain)) {
        pool.recycleChain(std::move(d.chain));
        return false;
    }
    // The three arrays one after another, written sequentially, block by block.
    std::uint64_t at = 0;
    for (const auto* array : {&mesh.quads, &mesh.translucentQuads, &mesh.cutoutQuads})
        for (std::size_t done = 0; done < array->size();) {
            const std::size_t block = static_cast<std::size_t>(at / StagingPool::kQuadsPerBlock);
            const std::size_t offset = static_cast<std::size_t>(at % StagingPool::kQuadsPerBlock);
            const std::size_t n = std::min(array->size() - done, StagingPool::kQuadsPerBlock - offset);
            std::memcpy(pool.data(d.chain[block]) + offset * sizeof(std::uint64_t), array->data() + done, n * sizeof(std::uint64_t));
            done += n;
            at += n;
        }
    pool.handOff(d.chain);
    queue.push(std::move(d));
    return true;
}
