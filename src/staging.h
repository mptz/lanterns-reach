#pragma once
// Mesh staging (versions.md v0.2.6 step b; sim/concurrency-model, "Meshes
// and the GPU"): a shared pool of fixed-size host-visible blocks that
// producers write meshes into, one mesh per chain of blocks, and the
// descriptor vector that hands a finished chain to the frame thread, which
// copies it into device-local memory and returns the blocks once the copy's
// timeline value has completed.
//
// CPU only: the block memory comes from a callback (the renderer's mapped
// VMA buffers; plain memory in tests), so the bookkeeping is tested without
// a device. Built for concurrent producers already; today the main thread is
// the only one.
//
// A block's lifecycle, one owner at each stage
// (invariant/concurrency/staging-block-one-owner):
//   free -> filling     a producer takes it (take)
//   filling -> free     the producer abandons its mesh (abandon)
//   filling -> handed   the producer commits its chain in a descriptor (handOff)
//   handed -> flight    the frame thread records its copy (inFlight)
//   handed -> free      the descriptor was superseded (giveBack)
//   flight -> free      its copy's timeline value has completed (giveBack)
// Every transition checks the state it leaves, fatally, in every build: one
// byte per block. (The states and counts are plain, not atomic: each block
// has one owner at a time, and the counts become per-owner when producers
// go concurrent, v0.2.33.) Block storage is reserved for the cap, so growing
// never moves what a producer is writing. Counts per state are kept as it goes, and spotCheck()
// recounts them (at most once a second, versions.md v0.2.6).

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <span>
#include <vector>

#include "coords.h"
#include "profiling.h"
#include "world_query.h"

enum class BlockState : std::uint8_t { Free, Filling, Handed, Flight };
struct StagingTestAccess;
inline constexpr std::size_t kBlockStates = 4;

class StagingPool {
public:
    static constexpr std::size_t kBlockBytes = 64 * 1024;  // a placeholder
    static constexpr std::size_t kQuadsPerBlock = kBlockBytes / sizeof(std::uint64_t);
    static constexpr std::size_t kReservedChains = 4096;  // spare chain vectors held without allocating

    // Creates block `index` and returns its mapped memory (kBlockBytes,
    // sequential-write). Called by the frame thread only.
    using Allocate = std::function<std::byte*(std::uint32_t index)>;

    StagingPool(std::size_t capBlocks, Allocate allocate);

    // --- The frame thread ---
    // Adds blocks (between frames), up to the cap; returns how many were added.
    std::size_t grow(std::size_t blocks);
    // Blocks a producer asked for and didn't get, since the last call (the
    // frame thread grows the pool toward it).
    std::size_t takeShortfall();
    // Records that a descriptor's chain is being copied.
    void inFlight(std::span<const std::uint32_t> chain);
    // Returns blocks to the free stack, from `from` (Handed: superseded;
    // Flight: copy complete), in one batch; if the stack's lock is held,
    // keeps them in `pending` for next frame and returns false (never waits).
    bool giveBack(std::vector<std::uint32_t>& pending, BlockState from);
    // Recounts every block's state against the running counts: fatal on a
    // mismatch. O(blocks).
    void spotCheck() const;

    // --- A producer ---
    // Takes `n` blocks into `chain` (all or none: a shortage takes none and
    // records the shortfall). Fatal if `n` exceeds the cap: such a mesh
    // could never be staged.
    bool take(std::size_t n, std::vector<std::uint32_t>& chain);
    std::byte* data(std::uint32_t block) const { return memory_[block]; }
    // Chain vectors are recycled, so steady state allocates none: a producer
    // takes a spare (empty, with capacity) for its descriptor, and whoever
    // ends a chain's life hands its vector back.
    std::vector<std::uint32_t> spareChain();
    void recycleChain(std::vector<std::uint32_t>&& chain);
    void abandon(std::span<const std::uint32_t> chain);
    void handOff(std::span<const std::uint32_t> chain);

    std::size_t total() const { return memory_.size(); }
    std::size_t count(BlockState s) const { return counts_[static_cast<std::size_t>(s)]; }

private:
    friend struct StagingTestAccess;
    void move(std::uint32_t block, BlockState from, BlockState to);

    std::size_t cap_;
    Allocate allocate_;
    std::vector<std::byte*> memory_;    // per block; grown by the frame thread only
    std::vector<BlockState> state_;     // per block
    std::array<std::size_t, kBlockStates> counts_{};
    mutable TracyLockable(std::mutex, mutex_);  // guards free_ and shortfall_ (a Tracy lockable: contention shows)
    std::vector<std::uint32_t> free_;   // a stack of free block indices
    std::vector<std::vector<std::uint32_t>> spareChains_;  // guarded by mutex_
    std::size_t shortfall_ = 0;
};

// A finished mesh, handed to the frame thread: which render item, its
// content version (latest wins), its quads in a block chain (the opaque,
// translucent and cutout arrays one after another), and its origin.
inline constexpr std::size_t kMeshArrays = 7;  // a mesh's arrays in its range (meshWordOffsets)
struct MeshDescriptor {
    std::uint32_t item = 0;
    std::uint64_t version = 0;
    std::vector<std::uint32_t> chain;
    // Opaque, translucent and cutout quads; a far surface's appearances,
    // vertices and indices (surface_mesh.h); voxel AO's masks' words
    // (render/voxel-ao).
    std::array<std::uint32_t, kMeshArrays> counts{};
    WorldPos origin;
    int cellLog2 = 0;         // WorldMesh::cellLog2
    MeshBounds bounds;        // meshBounds: its geometry's extent from its origin
    std::uint64_t taken = 0;  // the frame (timeline value) that took it from the queue (upload latency)
    bool deferred = false;    // held back a frame by the budget or a full pool
    // Its 8-byte words, as its staging chain and its pool range lay them out.
    std::uint64_t words() const;
};

// Where each of a mesh's arrays starts, in 8-byte words from the start of
// its range, and (at [kMeshArrays]) the words in all: the three quad
// arrays, then a far surface's appearances (two a word), vertices (one a
// word) and indices (four a word), then voxel AO's masks (one a word), each
// array starting on a word.
std::array<std::uint64_t, kMeshArrays + 1> meshWordOffsets(const std::array<std::uint32_t, kMeshArrays>& counts);

// The mutex-guarded descriptor vector: producers push; the frame thread
// swaps the whole vector out once a frame with try_lock, never waiting.
class DescriptorQueue {
public:
    void push(MeshDescriptor d);
    // Swaps the queued descriptors into `out` (emptied first); false, and
    // nothing taken, if the lock is held.
    bool takeAll(std::vector<MeshDescriptor>& out);
    std::size_t size() const;

private:
    mutable TracyLockable(std::mutex, mutex_);
    std::vector<MeshDescriptor> queued_;
};

// A producer's whole path: copies `mesh`'s quads into a block chain and
// hands it off. False if the pool is short (the mesh stays the producer's,
// to retry); nothing waits.
bool stageMesh(StagingPool& pool, DescriptorQueue& queue, std::uint32_t item, std::uint64_t version, const WorldMesh& mesh);
