#include "staging.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <cstring>

#include <glm/common.hpp>

#include "fatal.h"
#include "packed_quad.h"
#include "surface_mesh.h"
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
    // ever regrows (4 KB at the 1,024-block cap).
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

std::array<std::uint64_t, kMeshArrays + 1> meshWordOffsets(const std::array<std::uint32_t, kMeshArrays>& counts) {
    std::array<std::uint64_t, kMeshArrays + 1> at{};
    const std::uint64_t perWord[kMeshArrays] = {1, 1, 1, 2, 1, 4, 1};  // items an 8-byte word holds, by array
    for (std::size_t a = 0; a < kMeshArrays; ++a) at[a + 1] = at[a] + (std::uint64_t{counts[a]} + perWord[a] - 1) / perWord[a];
    return at;
}

std::uint64_t MeshDescriptor::words() const { return meshWordOffsets(counts)[kMeshArrays]; }

MeshBounds meshBounds(const WorldMesh& mesh) {
    // In the mesh's cells, then scaled: integers and powers of two, exact.
    glm::ivec3 lo{std::numeric_limits<int>::max()}, hi{std::numeric_limits<int>::min()};
    bool any = false;
    for (const std::vector<std::uint64_t>* quads : {&mesh.quads, &mesh.translucentQuads, &mesh.cutoutQuads})
        for (const std::uint64_t packed : *quads) {
            // A quad spans its size along its bit and row axes from its
            // minimum cell, and lies on its cell's face: the far one for a
            // positive direction (quadCorner).
            const quad::Quad q = quad::unpack(packed);
            const int f = static_cast<int>(q.face), n = f / 2;
            glm::ivec3 a = q.cell, b = q.cell;
            b[quad::kBitAxis[f]] += q.w;
            b[quad::kRowAxis[f]] += q.h;
            if ((f & 1) == 0) a[n] = b[n] = q.cell[n] + 1;
            lo = glm::min(lo, a);
            hi = glm::max(hi, b);
            any = true;
        }
    MeshBounds out;
    const float cell = std::ldexp(1.0f, mesh.cellLog2);
    if (any) out = {glm::vec3(lo) * cell, glm::vec3(hi) * cell};
    // A far surface: x and y in cells, heights in steps (surface.glsl).
    for (const std::uint64_t packed : mesh.surfaceVertices) {
        const surface::Vertex v = surface::unpack(packed);
        const glm::vec3 p{static_cast<float>(v.x) * cell, static_cast<float>(v.y) * cell,
                          static_cast<float>(static_cast<double>(v.height) * surface::kHeightStep)};
        if (out.empty()) out = {p, p};
        out.lo = glm::min(out.lo, p);
        out.hi = glm::max(out.hi, p);
    }
    return out;
}

bool stageMesh(StagingPool& pool, DescriptorQueue& queue, std::uint32_t item, std::uint64_t version, const WorldMesh& mesh) {
    MeshDescriptor d{.item = item,
                     .version = version,
                     .counts = {static_cast<std::uint32_t>(mesh.quads.size()), static_cast<std::uint32_t>(mesh.translucentQuads.size()),
                                static_cast<std::uint32_t>(mesh.cutoutQuads.size()),
                                static_cast<std::uint32_t>(mesh.surfaceAppearances.size()),
                                static_cast<std::uint32_t>(mesh.surfaceVertices.size()),
                                static_cast<std::uint32_t>(mesh.surfaceIndices.size()),
                                static_cast<std::uint32_t>(mesh.ao.size())},
                     .origin = mesh.origin,
                     .cellLog2 = mesh.cellLog2,
                     .bounds = meshBounds(mesh)};
    d.chain = pool.spareChain();
    const std::array<std::uint64_t, kMeshArrays + 1> words = meshWordOffsets(d.counts);
    const std::size_t blocks = static_cast<std::size_t>((words[kMeshArrays] + StagingPool::kQuadsPerBlock - 1) / StagingPool::kQuadsPerBlock);
    if (!pool.take(blocks, d.chain)) {
        pool.recycleChain(std::move(d.chain));
        return false;
    }
    // The arrays one after another, each from its first word (the gap
    // before it zeroed), written sequentially, block by block.
    const std::span<const std::byte> arrays[kMeshArrays] = {std::as_bytes(std::span(mesh.quads)), std::as_bytes(std::span(mesh.translucentQuads)),
                                                            std::as_bytes(std::span(mesh.cutoutQuads)),
                                                            std::as_bytes(std::span(mesh.surfaceAppearances)),
                                                            std::as_bytes(std::span(mesh.surfaceVertices)),
                                                            std::as_bytes(std::span(mesh.surfaceIndices)),
                                                            std::as_bytes(std::span(mesh.ao))};
    std::uint64_t at = 0;  // bytes
    auto write = [&](const std::byte* src, std::size_t bytes) {
        for (std::size_t done = 0; done < bytes;) {
            const std::size_t block = static_cast<std::size_t>(at / StagingPool::kBlockBytes);
            const std::size_t offset = static_cast<std::size_t>(at % StagingPool::kBlockBytes);
            const std::size_t n = std::min(bytes - done, StagingPool::kBlockBytes - offset);
            if (src) std::memcpy(pool.data(d.chain[block]) + offset, src + done, n);
            else std::memset(pool.data(d.chain[block]) + offset, 0, n);
            done += n;
            at += n;
        }
    };
    for (std::size_t a = 0; a < kMeshArrays; ++a) {
        write(nullptr, static_cast<std::size_t>(words[a] * sizeof(std::uint64_t) - at));
        write(arrays[a].data(), arrays[a].size());
    }
    write(nullptr, static_cast<std::size_t>(words[kMeshArrays] * sizeof(std::uint64_t) - at));
    pool.handOff(d.chain);
    queue.push(std::move(d));
    return true;
}
