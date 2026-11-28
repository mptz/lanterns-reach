#include "soak.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include <chrono>

#include "alloc_count.h"
#include "renderer.h"

Soak::Soak(const SoakParams& params) : params_(params), rng_(params.seed), items_(static_cast<std::size_t>(params.copies)) {}

void Soak::build(Item& item, std::uint32_t index, const WorldMesh& world) {
    // A seeded fraction (1/16 to 1, log-uniform) of each array's quads,
    // repeated 2^k times (k 0..6): sizes from about a hundred quads to many
    // times the world's mesh.
    std::uniform_real_distribution<double> unit(0.0, 1.0);
    const double fraction = std::exp2(-4.0 * unit(rng_));
    const int repeats = 1 << static_cast<int>(rng_() % 7);
    // Origins on a square grid of chunks around the world's, side by side at
    // its height (index 0 is the world's own chunk, so items start at 1).
    const int side = static_cast<int>(std::ceil(std::sqrt(static_cast<double>(params_.copies + 1))));
    const int gx = static_cast<int>(index) % side - side / 2, gy = static_cast<int>(index) / side - side / 2;
    item.mesh.origin = world.origin + glm::dvec3(64.0 * gx, 64.0 * gy, 0.0);
    auto fill = [&](std::vector<std::uint64_t>& out, const std::vector<std::uint64_t>& in) {
        out.clear();
        const auto n = static_cast<std::size_t>(std::ceil(fraction * static_cast<double>(in.size())));
        for (int r = 0; r < repeats; ++r) out.insert(out.end(), in.begin(), in.begin() + static_cast<std::ptrdiff_t>(n));
    };
    fill(item.mesh.quads, world.quads);
    fill(item.mesh.translucentQuads, world.translucentQuads);
    fill(item.mesh.cutoutQuads, world.cutoutQuads);
    item.version = nextVersion_++;
    item.pending = true;
}

void Soak::frame(Renderer& renderer, const WorldMesh& world, long frame, double dtMs) {
    if (!started_) {  // every item, once
        for (std::uint32_t i = 0; i < items_.size(); ++i) {
            build(items_[i], i + 1, world);
            items_[i].live = true;
        }
        started_ = true;
    }
    if (frame > warmupFrames_) frameMs_.push_back(dtMs);
    if (frame == warmupFrames_) {
        allocsAtWarmup_ = alloc_count::count();
        growthsAtWarmup_ = alloc_count::growths();
    }
    allocsAtEnd_ = alloc_count::count();
    growthsAtEnd_ = alloc_count::growths();

    // Churn: on average `churn` items a frame get a new size and version, or
    // (one in four) are retired (an empty mesh) or revived.
    churnCarry_ += params_.churn;
    while (churnCarry_ >= 1.0) {
        churnCarry_ -= 1.0;
        const auto i = static_cast<std::uint32_t>(rng_() % items_.size());
        Item& item = items_[i];
        if (rng_() % 4 == 0 && item.live) {
            item.mesh = WorldMesh{.origin = item.mesh.origin};
            item.version = nextVersion_++;
            item.pending = true;
            item.live = false;
        } else {
            build(item, i + 1, world);
            item.live = true;
        }
    }

    // Stage what is pending (a short staging pool leaves it for next frame).
    for (std::uint32_t i = 0; i < items_.size(); ++i) {
        Item& item = items_[i];
        if (!item.pending) continue;
        const auto t0 = std::chrono::steady_clock::now();
        const bool staged = renderer.submitMesh(item.mesh, item.version, i + 1);
        stageMs_ += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        if (staged) {
            item.pending = false;
            ++submitted_;
            stagedBytes_ += (item.mesh.quads.size() + item.mesh.translucentQuads.size() + item.mesh.cutoutQuads.size()) * 8;
        } else {
            ++retries_;
        }
    }

    // Health, sampled every 30 frames (it walks the allocator's statistics);
    // with `compact`, a few moves a frame while it is below the floor.
    if (frame % 30 == 0) {
        const MeshPool::Health h = renderer.poolHealth();
        if (frame > warmupFrames_) {
            contiguityMin_ = std::min(contiguityMin_, h.bufferContiguityMin);
            occupancyMax_ = std::max(occupancyMax_, h.occupancy());
            buffersMax_ = std::max(buffersMax_, h.buffers);
        }
        if (params_.compact && h.bufferContiguityMin < params_.floor)
            for (int k = 0; k < 8; ++k) {
                renderer.requestMove(static_cast<std::uint32_t>(1 + compactCursor_ % items_.size()));
                ++compactCursor_;
                ++moves_;
            }
    }
}

bool Soak::report(const Renderer& renderer) const {
    std::vector<double> ms = frameMs_;
    std::sort(ms.begin(), ms.end());
    auto pct = [&](double p) { return ms.empty() ? 0.0 : ms[std::min(ms.size() - 1, static_cast<std::size_t>(p * static_cast<double>(ms.size())))]; };
    const Renderer::UploadStats& u = renderer.uploadStats();
    const MeshPool::Health h = renderer.poolHealth();
    const std::uint64_t allocs = allocsAtEnd_ - allocsAtWarmup_;
    std::fprintf(stderr, "[sandbox] soak: %d items, churn %.2f a frame, seed %llu, compact %s\n", params_.copies, params_.churn,
                 static_cast<unsigned long long>(params_.seed), params_.compact ? "on" : "off");
    std::fprintf(stderr, "[sandbox] soak: frames %zu after a %ld-frame warm-up; frame time p50 %.2f ms, p99 %.2f ms, max %.2f ms\n",
                 ms.size(), warmupFrames_, pct(0.5), pct(0.99), ms.empty() ? 0.0 : ms.back());
    std::fprintf(stderr, "[sandbox] soak: %llu meshes staged (%llu retries for staging), %llu installed, upload latency mean %.2f max %llu frames\n",
                 static_cast<unsigned long long>(submitted_), static_cast<unsigned long long>(retries_),
                 static_cast<unsigned long long>(u.installs), u.installs ? static_cast<double>(u.latencySum) / static_cast<double>(u.installs) : 0.0,
                 static_cast<unsigned long long>(u.latencyMax));
    std::fprintf(stderr, "[sandbox] soak: uploads mean %.1f KiB, max %.1f KiB a frame; %llu frame(s) over the budget (one oversize mesh each); %llu waiting at most\n",
                 u.frames ? static_cast<double>(u.bytesSum) / static_cast<double>(u.frames) / 1024.0 : 0.0,
                 static_cast<double>(u.bytesMax) / 1024.0, static_cast<unsigned long long>(u.overBudget),
                 static_cast<unsigned long long>(u.waitingMax));
    std::fprintf(stderr, "[sandbox] soak: frames-in-flight waits %.1f ms in all, longest %.2f ms; staging high-water %llu blocks\n", u.waitMs,
                 u.waitMaxMs, static_cast<unsigned long long>(u.stagingHigh));
    std::fprintf(stderr, "[sandbox] soak: staging %.1f MiB took %.1f ms on the producer (%.2f GB/s); installing and records %.3f ms a frame on average, %.2f ms at most\n",
                 static_cast<double>(stagedBytes_) / 1048576.0, stageMs_,
                 stageMs_ > 0 ? static_cast<double>(stagedBytes_) / (stageMs_ * 1e6) : 0.0, u.frames ? u.installMs / static_cast<double>(u.frames) : 0.0,
                 u.installMaxMs);
    std::fprintf(stderr, "[sandbox] soak: pool now %u ranges in %u buffer(s), %.1f%% full, contiguity %.3f overall, %.3f in its worst buffer; over the run: worst-buffer contiguity min %.3f, occupancy max %.1f%%, buffers max %u; %llu moves requested\n",
                 h.ranges, h.buffers, 100.0 * h.occupancy(), h.contiguity(), h.bufferContiguityMin, contiguityMin_, 100.0 * occupancyMax_,
                 buffersMax_, static_cast<unsigned long long>(moves_));
    std::fprintf(stderr, "[sandbox] soak: %llu allocation(s) refused for fragmentation alone (the free space was there, not in one range)\n",
                 static_cast<unsigned long long>(renderer.poolFragmentationMisses()));
    std::fprintf(stderr, "[sandbox] soak: health: worst-buffer contiguity %s its floor of %.2f%s\n",
                 contiguityMin_ >= params_.floor ? "stayed above" : "fell below", params_.floor,
                 params_.compact ? " (compacting)" : " (no compaction)");
    std::fprintf(stderr, "[sandbox] soak: %llu allocation(s) on the mesh path after the warm-up, besides %llu growth event(s) (a pool buffer or staging blocks added)\n",
                 static_cast<unsigned long long>(allocs), static_cast<unsigned long long>(growthsAtEnd_ - growthsAtWarmup_));
    std::fprintf(stderr, "[sandbox] soak: meshes not held back by the budget or the pool: latency max %llu frame(s)\n",
                 static_cast<unsigned long long>(u.latencyFitMax));
    // The criteria (versions.md v0.2.6, 5): no allocation in steady state;
    // a mesh the budget had room for is drawn the frame it arrives or the
    // next. The health metric against its floor is reported, not judged
    // here (the criterion records how far it falls).
    const bool ok = allocs == 0 && u.latencyFitMax <= 1;
    std::fprintf(stderr, "[sandbox] soak: %s\n", ok ? "PASS" : "FAIL");
    return ok;
}
