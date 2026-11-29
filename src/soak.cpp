#include "soak.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include <chrono>

#include "fatal.h"
#include "log.h"
#include "renderer.h"

Soak::Soak(const SoakParams& params) : params_(params), rng_(params.seed), items_(static_cast<std::size_t>(params.copies)) {
    telemetry::Registry& reg = telemetry::registry();
    m_.staged = reg.counter("soak.staged", "count");
    m_.retries = reg.counter("soak.staging_retries", "count");
    m_.moves = reg.counter("soak.moves_requested", "count");
    m_.stagedBytes = reg.counter("soak.staged_bytes", "bytes");
    m_.stageNs = reg.histogram("soak.stage_ns", "ns", kNanosecondsMax, 32);
    m_.contiguity = reg.histogram("pool.contiguity_worst_permille", "per mille", 1000, 1024);
    m_.occupancy = reg.histogram("pool.occupancy_permille", "per mille", 1000, 1024);
    m_.buffers = reg.histogram("pool.buffers_sampled", "count", 64, 16);
}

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

void Soak::frame(Renderer& renderer, const WorldMesh& world, long frame) {
    telemetry::Registry& reg = telemetry::registry();
    if (!started_) {  // every item, once
        for (std::uint32_t i = 0; i < items_.size(); ++i) {
            build(items_[i], i + 1, world);
            items_[i].live = true;
        }
        started_ = true;
    }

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
        reg.record(m_.stageNs, static_cast<std::uint64_t>(
                                   std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count()));
        if (staged) {
            item.pending = false;
            reg.add(m_.staged);
            reg.add(m_.stagedBytes, (item.mesh.quads.size() + item.mesh.translucentQuads.size() + item.mesh.cutoutQuads.size()) * 8);
        } else {
            reg.add(m_.retries);
        }
    }

    // Health, sampled every 30 frames (it walks the allocator's statistics);
    // with `compact`, a few moves a frame while it is below the floor.
    if (frame % 30 == 0) {
        const MeshPool::Health h = renderer.poolHealth();
        reg.record(m_.contiguity, static_cast<std::uint64_t>(std::lround(1000.0 * h.bufferContiguityMin)));
        reg.record(m_.occupancy, static_cast<std::uint64_t>(std::lround(1000.0 * h.occupancy())));
        reg.record(m_.buffers, h.buffers);
        if (params_.compact && h.bufferContiguityMin < params_.floor)
            for (int k = 0; k < 8; ++k) {
                renderer.requestMove(static_cast<std::uint32_t>(1 + compactCursor_ % items_.size()));
                ++compactCursor_;
                reg.add(m_.moves);
            }
    }
}

namespace {
// A metric of the engine's or the renderer's, by name (the report runs once).
telemetry::HistogramId histogramNamed(const char* name) {
    const auto i = telemetry::registry().find(name);
    FATAL_UNLESS(i && telemetry::registry().kind(*i) == telemetry::Kind::Histogram, "soak report: a histogram isn't registered");
    return {*i};
}
telemetry::CounterId counterNamed(const char* name) {
    const auto i = telemetry::registry().find(name);
    FATAL_UNLESS(i && telemetry::registry().kind(*i) == telemetry::Kind::Counter, "soak report: a counter isn't registered");
    return {*i};
}
double ms(std::uint64_t ns) { return static_cast<double>(ns) * 1e-6; }
unsigned long long ull(std::uint64_t v) { return static_cast<unsigned long long>(v); }
}  // namespace

bool Soak::report(const Renderer& renderer) const {
    using telemetry::Window;
    const telemetry::Registry& reg = telemetry::registry();
    const telemetry::Histogram& frame = reg.window(histogramNamed("engine.frame_ns"), Window::Run);
    const telemetry::Histogram& latency = reg.window(histogramNamed("mesh.upload.latency_frames"), Window::Run);
    const telemetry::Histogram& latencyFit = reg.window(histogramNamed("mesh.upload.latency_fit_frames"), Window::Run);
    const telemetry::Histogram& bytes = reg.window(histogramNamed("mesh.upload.bytes"), Window::Run);
    const telemetry::Histogram& waiting = reg.window(histogramNamed("mesh.upload.waiting"), Window::Run);
    const telemetry::Histogram& wait = reg.window(histogramNamed("render.wait_ns"), Window::Run);
    const telemetry::Histogram& inUse = reg.window(histogramNamed("mesh.staging.in_use_blocks"), Window::Run);
    const telemetry::Histogram& install = reg.window(histogramNamed("render.install_ns"), Window::Run);
    const telemetry::Histogram& stage = reg.window(m_.stageNs, Window::Run);
    const telemetry::Histogram& contiguity = reg.window(m_.contiguity, Window::Run);
    const telemetry::Histogram& occupancy = reg.window(m_.occupancy, Window::Run);
    const telemetry::Histogram& buffers = reg.window(m_.buffers, Window::Run);
    const std::uint64_t allocs = reg.value(counterNamed("mesh.alloc.count")), growths = reg.value(counterNamed("mesh.alloc.growth"));
    const std::uint64_t stagedBytes = reg.value(m_.stagedBytes);
    const MeshPool::Health h = renderer.poolHealth();
    LOG_INFO(Mesh, "soak: %d items, churn %.2f a frame, seed %llu, compact %s", params_.copies, params_.churn,
             ull(params_.seed), params_.compact ? "on" : "off");
    LOG_INFO(Mesh, "soak: frames %llu after a %ld-frame warm-up; frame time p50 %.2f ms, p99 %.2f ms, max %.2f ms",
             ull(frame.count()), telemetry::kRunWarmupFrames, ms(frame.valueAt(0.5)), ms(frame.valueAt(0.99)), ms(frame.max()));
    LOG_INFO(Mesh, "soak: %llu meshes staged (%llu retries for staging), %llu installed, upload latency mean %.2f max %llu frames",
             ull(reg.value(m_.staged)), ull(reg.value(m_.retries)), ull(latency.count()), latency.mean(), ull(latency.max()));
    LOG_INFO(Mesh, "soak: uploads mean %.1f KiB, max %.1f KiB a frame; %llu frame(s) over the budget (one oversize mesh each); %llu waiting at most",
             bytes.mean() / 1024.0, static_cast<double>(bytes.max()) / 1024.0,
             ull(reg.value(counterNamed("mesh.upload.over_budget_frames"))), ull(waiting.max()));
    LOG_INFO(Mesh, "soak: frames-in-flight waits %.1f ms in all, longest %.2f ms; staging high-water %llu blocks", ms(wait.sum()),
             ms(wait.max()), ull(inUse.max()));
    LOG_INFO(Mesh, "soak: staging %.1f MiB took %.1f ms on the producer (%.2f GB/s); installing and records %.3f ms a frame on average, %.2f ms at most",
             static_cast<double>(stagedBytes) / 1048576.0, ms(stage.sum()),
             stage.sum() > 0 ? static_cast<double>(stagedBytes) / static_cast<double>(stage.sum()) : 0.0, install.mean() * 1e-6,
             ms(install.max()));
    LOG_INFO(Mesh, "soak: pool now %u ranges in %u buffer(s), %.1f%% full, contiguity %.3f overall, %.3f in its worst buffer; over the run: worst-buffer contiguity min %.3f, occupancy max %.1f%%, buffers max %llu; %llu moves requested",
             h.ranges, h.buffers, 100.0 * h.occupancy(), h.contiguity(), h.bufferContiguityMin,
             static_cast<double>(contiguity.min()) / 1000.0, static_cast<double>(occupancy.max()) / 10.0, ull(buffers.max()),
             ull(reg.value(m_.moves)));
    LOG_INFO(Mesh, "soak: %llu allocation(s) refused for fragmentation alone (the free space was there, not in one range)",
             ull(reg.total(counterNamed("pool.fragmentation_refusals"))));
    const bool above = static_cast<double>(contiguity.min()) / 1000.0 >= params_.floor;
    LOG_INFO(Mesh, "soak: health: worst-buffer contiguity %s its floor of %.2f%s", above ? "stayed above" : "fell below",
             params_.floor, params_.compact ? " (compacting)" : " (no compaction)");
    LOG_INFO(Mesh, "soak: %llu allocation(s) on the mesh path after the warm-up, besides %llu growth event(s) (a pool buffer or staging blocks added)",
             ull(allocs), ull(growths));
    LOG_INFO(Mesh, "soak: meshes not held back by the budget or the pool: latency max %llu frame(s)", ull(latencyFit.max()));
    // The criteria (versions.md v0.2.6, 5): no allocation in steady state;
    // a mesh the budget had room for is drawn the frame it arrives or the
    // next. The health metric against its floor is reported, not judged
    // here (the criterion records how far it falls).
    const bool ok = allocs == 0 && latencyFit.max() <= 1;
    LOG_INFO(Mesh, "soak: %s", ok ? "PASS" : "FAIL");
    return ok;
}
