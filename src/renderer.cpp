// Renderer per frame: the world mesh upload, timestamps, and recording one
// frame through the render graph. Setup is renderer_setup.cpp.
#include "renderer.h"

#include <algorithm>
#include <cstring>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <stdexcept>

#include <glm/ext/matrix_transform.hpp>
#include <glm/geometric.hpp>

#include <GLFW/glfw3.h>

#include "alloc_count.h"
#include "frustum.h"
#include "block_mesh.h"
#include "profiling.h"
#include "render_graph.h"
#include "renderer_internal.h"
#include "packed_quad.h"
#include "surface_mesh.h"

using namespace renderer_detail;

glm::mat4 Renderer::viewProjection(const Camera& camera) const {
    const vk::Extent2D extent = ctx_.swapchain.extent;
    const float aspect = static_cast<float>(extent.width) / static_cast<float>(extent.height);
    return Camera::projection(Camera::kFovY, aspect, Camera::kNear) * camera.view();
}

bool Renderer::submitMesh(const WorldMesh& mesh, std::uint64_t version, std::uint32_t item) {
    const alloc_count::Scope meshPath;
    return stageMesh(*staging_, descriptors_, item, version, mesh);
}

void Renderer::installMeshes() {
    const alloc_count::Scope meshPath;  // invariant/concurrency/mesh-path-no-allocation
    // Staging first: blocks whose copies have completed, and superseded
    // chains, go back to the pool (one try_lock batch each; kept for next
    // frame if the lock is held); then the pool grows toward what producers
    // asked for, or past its low-water mark, between frames. Ranges and
    // buffers no submission can read any more are freed.
    const std::uint64_t completed = timeline_.getCounterValue();
    blockRelease_.collect(completed, submitted_, [this](std::vector<std::uint32_t> chain) {
        returning_.insert(returning_.end(), chain.begin(), chain.end());
        staging_->recycleChain(std::move(chain));
    });
    rangeRelease_.collect(completed, submitted_, [this](PoolRange r) { pool_->free(r); });
    bufferRelease_.collect(completed, submitted_);
    if (!returning_.empty()) staging_->giveBack(returning_, BlockState::Flight);
    if (!superseded_.empty()) staging_->giveBack(superseded_, BlockState::Handed);
    const std::size_t shortfall = staging_->takeShortfall();
    if (shortfall > 0 || staging_->count(BlockState::Free) < kStagingLowWater)
        staging_->grow(std::max(shortfall, kStagingStartBlocks));

    // New descriptors join the waiting ones: per item the newest wins, and
    // the rest are superseded (their blocks go back).
    if (descriptors_.takeAll(taken_)) {
        for (MeshDescriptor& d : taken_) {
            d.taken = submitted_ + 1;
            auto same = std::find_if(waiting_.begin(), waiting_.end(), [&](const MeshDescriptor& w) { return w.item == d.item; });
            if (same == waiting_.end()) {
                waiting_.push_back(std::move(d));
            } else if (d.version > same->version) {
                superseded_.insert(superseded_.end(), same->chain.begin(), same->chain.end());
                staging_->recycleChain(std::move(same->chain));
                *same = std::move(d);
            } else {
                superseded_.insert(superseded_.end(), d.chain.begin(), d.chain.end());
                staging_->recycleChain(std::move(d.chain));
            }
        }
        taken_.clear();
    }

    // Install, oldest first, within the upload budget: a descriptor that
    // doesn't fit waits for the next frame (one larger than the whole budget
    // goes alone, first in its frame), and so does one the pool has no room
    // for.
    frameCopyBytes_ = 0;
    frameCopies_ = 0;
    // (Tests only: the over-budget fault shrinks the budget to 1 KiB and
    // stops honouring it, so a frame with two copies breaks it.)
    const std::uint64_t budget = fault_ == Fault::OverBudget ? 1024 : kUploadBudget;
    std::size_t kept = 0;
    bool stop = false;
    for (std::size_t i = 0; i < waiting_.size(); ++i) {
        MeshDescriptor& d = waiting_[i];
        if (d.item >= items_.size()) {
            for (std::size_t id = items_.size(); id <= d.item; ++id) markItem(static_cast<std::uint32_t>(id));  // new ids: their entries written
            items_.resize(d.item + 1);
        }
        RenderItem& item = items_[d.item];
        if (d.version <= item.version && fault_ != Fault::OlderDescriptor) {  // outdated
            superseded_.insert(superseded_.end(), d.chain.begin(), d.chain.end());
            staging_->recycleChain(std::move(d.chain));
            continue;
        }
        const std::uint64_t bytes = d.words() * sizeof(std::uint64_t);
        if (!stop && frameCopies_ > 0 && frameCopyBytes_ + bytes > budget && fault_ != Fault::OverBudget) stop = true;
        std::optional<PoolRange> range;
        if (!stop && bytes > 0) {
            range = pool_->allocate(bytes);
            if (!range) stop = true;  // the pool is full: wait
        }
        if (stop) {
            d.deferred = true;
            if (kept != i) waiting_[kept] = std::move(d);
            ++kept;
            continue;
        }
        telemetry::Registry& reg = telemetry::registry();
        reg.record(metrics_.latency, submitted_ + 1 - d.taken);
        if (!d.deferred) reg.record(metrics_.latencyFit, submitted_ + 1 - d.taken);
        reg.add(metrics_.installs);
        FATAL_UNLESS(d.version > item.version, "mesh install: a descriptor not newer than the installed mesh (invariant/concurrency/mesh-never-older)");
        // Every submission so far may read the item's old range: it is freed
        // once the last of them completes.
        if (item.range.valid()) rangeRelease_.retire(submitted_, item.range);
        item = RenderItem{.range = range ? *range : PoolRange{}, .counts = d.counts, .origin = d.origin,
                          .cellLog2 = d.cellLog2, .bounds = d.bounds, .version = d.version, .uploadValue = submitted_ + 1};
        markItem(d.item);
        for (const std::uint32_t b : d.chain) stagingBuffers_[b]->flush(StagingPool::kBlockBytes);
        staging_->inFlight(d.chain);
        if (range) {
            const RangeInfo& info = pool_->info(*range);
            FATAL_UNLESS(info.size == bytes, "mesh install: a range's size isn't its quads' (built-in checks)");
            copies_.push_back({std::move(d), info.buffer, info.offset});
            frameCopyBytes_ += bytes;
            ++frameCopies_;
        } else {  // an empty mesh: nothing to copy, nothing drawn
            blockRelease_.retire(submitted_, std::move(d.chain));
        }
    }
    waiting_.resize(kept);

    // Requested moves, within what is left of the budget: to a new range, by
    // a GPU copy, the old range freed by this frame's value.
    for (const std::uint32_t id : moveRequests_) {
        if (id >= items_.size() || !items_[id].range.valid()) continue;
        RenderItem& item = items_[id];
        if (item.uploadValue == submitted_ + 1) continue;  // installed this frame: its copy is still to come
        const RangeInfo from = pool_->info(item.range);
        if (frameCopies_ > 0 && frameCopyBytes_ + from.size > budget) break;
        const std::optional<PoolRange> to = pool_->allocate(from.size);
        if (!to) break;
        const RangeInfo& info = pool_->info(*to);
        moves_.push_back({from.buffer, info.buffer, from.offset, info.offset, from.size, item.range});
        item.range = *to;
        item.uploadValue = submitted_ + 1;
        markItem(id);
        frameCopyBytes_ += from.size;
        ++frameCopies_;
    }
    moveRequests_.clear();
    FATAL_UNLESS(frameCopyBytes_ <= budget || frameCopies_ == 1, "uploads over the frame's budget (built-in checks)");
    telemetry::Registry& reg = telemetry::registry();
    reg.add(metrics_.overBudget, frameCopyBytes_ > budget ? 1u : 0u);  // one mesh larger than the budget, alone
    reg.record(metrics_.uploadBytes, frameCopyBytes_);
    reg.record(metrics_.waiting, waiting_.size());
    reg.record(metrics_.stagingInUse, staging_->total() - staging_->count(BlockState::Free));
    for (std::size_t s = 0; s < kBlockStates; ++s)
        reg.set(metrics_.staging[s], static_cast<double>(staging_->count(static_cast<BlockState>(s))));
    const std::uint64_t misses = pool_->fragmentationMisses();
    reg.add(metrics_.fragmentationRefusals, misses - metrics_.fragmentationSeen);
    metrics_.fragmentationSeen = misses;
    if (fault_ == Fault::DeadRecord) {  // tests only: a record whose range is freed under it
        for (RenderItem& it : items_)
            if (it.range.valid()) {
                pool_->free(it.range);
                break;
            }
        lastSpotCheck_ = -1.0;  // the spot check, this frame
        fault_ = Fault::None;
    }

    // The static index buffer covers the largest array drawn so far; a
    // bigger one replaces it (the old one is freed by timeline value).
    using U = vk::BufferUsageFlagBits;
    std::uint32_t need = 0;
    for (const RenderItem& it : items_) need = std::max({need, it.counts[0], it.counts[1], it.counts[2]});
    if (need > quadIndexCapacity_) {
        quadIndexCapacity_ = std::max(need, 2 * quadIndexCapacity_);
        std::vector<std::uint32_t> indices;
        indices.reserve(std::size_t{6} * quadIndexCapacity_);
        for (std::uint32_t q = 0; q < quadIndexCapacity_; ++q)
            for (std::uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) indices.push_back(4 * q + i);
        if (quadIndices_) bufferRelease_.retire(submitted_, std::move(quadIndices_));
        quadIndices_ = std::make_shared<HostBuffer>(ctx_, sizeof(std::uint32_t) * indices.size(), U::eIndexBuffer);
        quadIndices_->write(indices.data(), sizeof(std::uint32_t) * indices.size());
    }
    // The appearance table, re-uploaded whole when the state table has grown.
    const std::vector<FacePayload>& payloads = registry_.states().payloads();
    if (payloads.size() != payloadCount_) {
        payloadCount_ = payloads.size();
        std::vector<glm::uvec4> table;
        table.reserve(payloads.size());
        for (const FacePayload& p : payloads) table.emplace_back(p.layer, p.material, p.texInfo, 0u);
        if (payloads_) bufferRelease_.retire(submitted_, std::move(payloads_));
        payloads_ = std::make_shared<HostBuffer>(ctx_, sizeof(glm::uvec4) * std::max<std::size_t>(table.size(), 1),
                                                 U::eStorageBuffer | U::eShaderDeviceAddress);
        payloads_->write(table.data(), sizeof(glm::uvec4) * table.size());
    }
}

void Renderer::recordCopies(vk::CommandBuffer cmd) {
    // Not counted: it only records commands, and the driver's command
    // recording allocates as it likes (lavapipe's does).
    if (copies_.empty() && moves_.empty()) return;
    // A staged mesh's chain holds its three arrays one after another, as its
    // range does: one region per block.
    for (const StagingCopy& c : copies_) {
        const std::uint64_t bytes = c.d.words() * sizeof(std::uint64_t);
        for (std::size_t i = 0; i < c.d.chain.size(); ++i) {
            const std::uint64_t at = i * StagingPool::kBlockBytes;
            const std::uint64_t n = std::min<std::uint64_t>(StagingPool::kBlockBytes, bytes - at);
            FATAL_UNLESS(c.offset + at + n <= pool_->bufferBytes(), "mesh copy: past its pool buffer (built-in checks)");
            cmd.copyBuffer(stagingBuffers_[c.d.chain[i]]->get(), poolBuffers_[c.buffer].get(),
                           vk::BufferCopy{.srcOffset = 0, .dstOffset = c.offset + at, .size = n});
        }
    }
    for (const MoveCopy& m : moves_)
        cmd.copyBuffer(poolBuffers_[m.srcBuffer].get(), poolBuffers_[m.dstBuffer].get(),
                       vk::BufferCopy{.srcOffset = m.srcOffset, .dstOffset = m.dstOffset, .size = m.size});
    // The copies before any shader reads the quads, this frame.
    const vk::MemoryBarrier2 barrier{.srcStageMask = vk::PipelineStageFlagBits2::eCopy,
                                     .srcAccessMask = vk::AccessFlagBits2::eTransferWrite,
                                     .dstStageMask = vk::PipelineStageFlagBits2::eVertexShader,
                                     .dstAccessMask = vk::AccessFlagBits2::eShaderStorageRead};
    cmd.pipelineBarrier2(vk::DependencyInfo{.memoryBarrierCount = 1, .pMemoryBarriers = &barrier});
}

CameraCell splitIntoCell(const WorldPos& p, int w, float fw) {
    const CellPos c = cellContaining(p);
    return CameraCell{glm::ivec4(static_cast<int>(c.x), static_cast<int>(c.y), static_cast<int>(c.z), w),
                      glm::vec4(static_cast<float>(p.x - static_cast<double>(c.x)), static_cast<float>(p.y - static_cast<double>(c.y)),
                                static_cast<float>(p.z - static_cast<double>(c.z)), fw)};
}

MeshBounds Renderer::cullBox(const RenderItem& it) {
    if (it.bounds.empty()) return {glm::vec3(0.0f), glm::vec3(0.0f)};
    const glm::vec3 pad(std::ldexp(1.0f, it.cellLog2));
    return {it.bounds.lo - pad, it.bounds.hi + pad};
}

GpuItem Renderer::tableEntry(std::uint32_t id) const {
    GpuItem e;
    if (id >= items_.size()) return e;
    const RenderItem& it = items_[id];
    if (!it.range.valid() || (id < hidden_.size() && hidden_[id])) return e;  // not drawable
    const WorldPos origin = it.origin;
    const std::uint8_t signal = id < signal_.size() ? signal_[id] : std::uint8_t{0};
    const int slopes = quad::slopeNormals(it.cellLog2) ? 1 << 9 : 0;  // the quads carry slope normals (packed_quad.h)
    const CameraCell o = splitIntoCell(origin, (signal << 2) | slopes, std::ldexp(1.0f, it.cellLog2));
    e.cell = o.cell;
    e.frac = o.frac;
    const RangeInfo& info = pool_->info(it.range);
    const std::uint64_t base = poolBuffers_[info.buffer].address() + info.offset;
    const std::array<std::uint64_t, 7> words = meshWordOffsets(it.counts);
    for (std::size_t a = 0; a < 6; ++a) e.address[a] = base + words[a] * 8;
    e.counts[0] = it.counts[0];
    e.counts[1] = it.counts[1];
    e.counts[2] = it.counts[2];
    e.counts[3] = it.counts[5];
    e.surfaceVertices = it.counts[4];
    e.firstIndex = static_cast<std::uint32_t>((info.offset + words[5] * 8) / 2);
    e.surfaceVertexOffset = static_cast<std::int32_t>((info.offset + words[4] * 8) / 8);
    e.buffer = info.buffer;
    const std::uint8_t kind = id < kind_.size() ? kind_[id] : std::uint8_t{0};
    e.flags = 1u | ((signal & 1u) != 0 ? 2u : 0u) | (static_cast<std::uint32_t>(kind) << 2);
    const MeshBounds box = cullBox(it);  // as the wireframe's test (buildRecords)
    e.boxLo = glm::vec4(box.lo, 0.0f);
    e.boxHi = glm::vec4(box.hi, 0.0f);
    return e;
}

void Renderer::recordTableChanges(Frame& frame, vk::CommandBuffer cmd) {
    // This frame's staging: no submission still reading it (its slot's last
    // value has completed; invariant/concurrency/record-buffer-not-shared).
    // (Against the value this thread last waited for: querying the timeline
    // costs about 0.25 ms a frame under the validation layers.)
    FATAL_UNLESS(frame.value == 0 || waited_ >= frame.value, "item table: staged while the GPU may read it");
    FATAL_UNLESS(items_.size() <= kMaxItems, "item table: more render items than it holds");
    if (itemShadow_.size() < items_.size()) itemShadow_.resize(items_.size());
    auto* staged = static_cast<GpuItem*>(frame.itemChanges->mapped());
    tableCopies_.clear();
    auto kinds = [](const GpuItem& e) {
        const bool d = (e.flags & 1u) != 0;
        return std::array<std::uint32_t, 4>{d && e.counts[0] > 0, d && e.counts[1] > 0, d && e.counts[2] > 0, d && e.counts[3] > 0};
    };
    for (const std::uint32_t id : dirtyItems_) {
        itemDirty_[id] = 0;
        if (id >= items_.size()) continue;
        const GpuItem e = tableEntry(id);
        const auto was = kinds(itemShadow_[id]), now = kinds(e);
        for (std::size_t k = 0; k < 4; ++k) kindCount_[k] = kindCount_[k] - was[k] + now[k];
        itemShadow_[id] = e;
        const std::size_t n = tableCopies_.size();
        staged[n] = e;
        tableCopies_.push_back({.srcOffset = n * sizeof(GpuItem), .dstOffset = vk::DeviceSize{id} * sizeof(GpuItem), .size = sizeof(GpuItem)});
    }
    dirtyItems_.clear();
    if (tableCopies_.empty()) return;
    frame.itemChanges->flush(tableCopies_.size() * sizeof(GpuItem));
    cmd.copyBuffer(frame.itemChanges->get(), itemTable_->get(), tableCopies_);
}

void Renderer::readDrawStats(Frame& f) {
    if (!f.drawStatsWritten) return;
    std::uint32_t s[kDrawStats] = {};
    f.drawStats->read(s, sizeof s);  // the slot's fence has signalled
    telemetry::Registry& reg = telemetry::registry();
    reg.set(metrics_.recordsDrawn, s[0]);
    reg.set(metrics_.items3D, s[1]);
    reg.set(metrics_.quads3D, s[2]);
    reg.set(metrics_.itemsOther, s[3]);
    reg.set(metrics_.quadsOther, s[4]);
    reg.set(metrics_.itemsSurface, s[5]);
    reg.set(metrics_.surfaceTriangles, s[6] / 3.0);
    reg.set(metrics_.surfaceVertices, s[7]);
    reg.set(metrics_.recordsCulled, s[8]);
    reg.set(metrics_.occludedItems, s[9]);
    reg.set(metrics_.occludedQuads, s[10]);
    reg.set(metrics_.occludedSurfaceTriangles, s[11] / 3.0);
    reg.set(metrics_.itemsSecondPass, s[12]);
}

void Renderer::readFragments(Frame& f) {
    if (f.fragmentQueries == 0 || f.fragmentPixels == 0) return;
    // The frame's fence has signalled; only the queries begun are read.
    for (std::uint32_t q = 0; q < kFragmentQueries; ++q) {
        if (!(f.fragmentQueries >> q & 1u)) continue;
        const auto [result, n] = f.fragments.getResult<std::uint64_t>(q, 1, sizeof(std::uint64_t),
                                                                       vk::QueryResultFlagBits::e64 | vk::QueryResultFlagBits::eWait);
        if (result == vk::Result::eSuccess) telemetry::registry().record(metrics_.fragments[q], n * 1000 / f.fragmentPixels);
    }
    f.fragmentQueries = 0;
}

void Renderer::readVisibility(Frame& f) {
    if (!f.visibilityWritten) return;
    visible_.resize(kMaxItems / 32);
    f.visibility->read(visible_.data(), kVisibilityBytes);  // the slot's fence has signalled
    visibleSubmission_ = f.value;
    f.visibilityWritten = false;
}

void Renderer::noteSamples(const std::vector<gap::Sample>& samples, std::uint64_t frame) {
    lastSeen_.resize(kMaxItems, 0);
    visibleSince_.resize(kMaxItems, 0);
    delayRecorded_.resize(kMaxItems, 0);
    auto& reg = telemetry::registry();
    // The box test's visible set this frame (the same frame's bits, read
    // just before): when each item turned visible.
    if (visibleSubmission_ == frame)
        for (std::uint32_t item = 0; item < kMaxItems; ++item) {
            const bool on = (visible_[item >> 5] >> (item & 31u) & 1u) != 0;
            if (!on) visibleSince_[item] = 0, delayRecorded_[item] = 0;
            else if (visibleSince_[item] == 0) visibleSince_[item] = frame;
        }
    std::uint64_t fresh = 0;
    for (const gap::Sample& s : samples) {
        if (s.item == 0 || s.item > kMaxItems) continue;
        const std::uint32_t item = s.item - 1;
        if (lastSeen_[item] == 0 || frame - lastSeen_[item] > 60) ++fresh;
        lastSeen_[item] = frame;
        if (visibleSince_[item] != 0 && !delayRecorded_[item]) {
            reg.record(metrics_.seenDelay, frame - visibleSince_[item]);
            delayRecorded_[item] = 1;
        }
    }
    reg.record(metrics_.seenNew, fresh);
    std::uint64_t recent = 0;
    for (const std::uint64_t at : lastSeen_) recent += at != 0 && frame - at <= 60 ? 1 : 0;
    reg.set(metrics_.seenRecent, static_cast<double>(recent));
}

bool Renderer::itemVisible(std::uint32_t item) const {
    FATAL_UNLESS(visibleSubmission_ != 0, "visibility bits: read before any frame's were read back");
    FATAL_UNLESS(item < kMaxItems, "visibility bits: an item id past the table");
    return (visible_[item >> 5] >> (item & 31u) & 1u) != 0;
}

void Renderer::buildRecords(bool spotCheck, const Camera& camera, bool cull, bool lines) {
    const alloc_count::Scope meshPath;  // invariant/concurrency/mesh-path-no-allocation
    records_.clear();
    // The drawable items' ranges live, and uploaded (built-in checks: at most
    // once a second).
    if (spotCheck)
        for (std::size_t id = 0; id < items_.size(); ++id) {
            const RenderItem& it = items_[id];
            if (!it.range.valid() || (id < hidden_.size() && hidden_[id])) continue;
            FATAL_UNLESS(pool_->live(it.range) && it.uploadValue <= submitted_ + 1,
                         "record list: a record naming a dead range, or one not yet uploaded (spot check)");
        }
    // Since v0.2.16 c2 the GPU builds the draw list; this list is only the
    // debug lines' (wireframe), drawn per item, with the frustum test.
    if (!lines) return;
    const Frustum frustum = frustumOf(viewProjection(camera));
    for (std::size_t id = 0; id < items_.size(); ++id) {
        const RenderItem& it = items_[id];
        if (!it.range.valid() || (id < hidden_.size() && hidden_[id])) continue;
        const WorldPos origin = it.origin;
        if (cull) {
            const glm::vec3 at = rebase(origin, camera.position).v;
            const MeshBounds box = cullBox(it);
            if (outsideFrustum(frustum, at + box.lo, at + box.hi)) continue;
        }
        const RangeInfo& info = pool_->info(it.range);
        const std::uint64_t base = poolBuffers_[info.buffer].address() + info.offset;
        const std::array<std::uint64_t, 7> words = meshWordOffsets(it.counts);
        DrawRecord r{.counts = it.counts, .buffer = info.buffer, .indexOffset = info.offset + words[5] * 8,
                     .origin = origin, .cellLog2 = it.cellLog2,
                     .signal = id < signal_.size() ? signal_[id] : std::uint8_t{0}};
        for (std::size_t a = 0; a < 6; ++a) r.address[a] = base + words[a] * 8;
        if (records_.size() < kMaxRecords) records_.push_back(r);
    }
}

void Renderer::waitTimeline(std::uint64_t value) {
    if (value == 0) return;  // nothing submitted from this slot yet
    const VkSemaphore sem = *timeline_;
    const VkSemaphoreWaitInfo info{.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, .semaphoreCount = 1,
                                   .pSemaphores = &sem, .pValues = &value};
    const double t0 = glfwGetTime();
    const VkResult r = vkWaitSemaphores(*ctx_.device, &info, kWaitTimeoutNs);
    telemetry::registry().record(metrics_.waitUs, telemetry::microseconds(glfwGetTime() - t0));
    if (r == VK_SUCCESS) {
        waited_ = std::max(waited_, value);
        return;
    }
    if (r == VK_ERROR_DEVICE_LOST) ctx_.reportDeviceFault();
    // A missing signal or a hung GPU: a report, not a frozen window (built-in checks).
    std::uint64_t completed = 0;
    vkGetSemaphoreCounterValue(*ctx_.device, sem, &completed);
    char what[200];
    std::snprintf(what, sizeof what, "timeline wait %s: awaited %llu, completed %llu, last submitted %llu",
                  r == VK_TIMEOUT ? "timed out" : vk::to_string(static_cast<vk::Result>(r)).c_str(),
                  static_cast<unsigned long long>(value), static_cast<unsigned long long>(completed),
                  static_cast<unsigned long long>(submitted_));
    fatal(what);
}

telemetry::HistogramId Renderer::gpuPassMetric(const std::string& pass) {
    for (const auto& [name, id] : gpuPassMetrics_)
        if (name == pass) return id;
    // A pass seen for the first time (the first frames; registering allocates).
    const std::string metric = "render.gpu." + pass + "_us";
    gpuPassMetrics_.emplace_back(pass, telemetry::registry().histogram(metric.c_str(), "us", telemetry::kMicrosecondsMax, 16));
    return gpuPassMetrics_.back().second;
}

void Renderer::readTimestamps(Frame& f) {
    if (f.timedPasses.empty()) return;
    const auto n = static_cast<std::uint32_t>(f.timedPasses.size());
    // The frame's fence has signalled, so every query is available.
    const auto [result, ticks] = f.timestamps.getResults<std::uint64_t>(
        0, 2 * n, 2 * n * sizeof(std::uint64_t), sizeof(std::uint64_t),
        vk::QueryResultFlagBits::e64 | vk::QueryResultFlagBits::eWait);
    if (result == vk::Result::eSuccess) {
        const std::uint64_t mask = ctx_.timestampBits >= 64 ? ~0ull : (1ull << ctx_.timestampBits) - 1;
        // Each pass, the haze's blur passes as one (owner, 2026-12-09:
        // render.gpu.blur_us, not one metric per blur pass), and the sum of
        // every pass.
        double all = 0.0, blur = 0.0;
        for (std::uint32_t i = 0; i < n; ++i) {
            const std::uint64_t dt = (ticks[2 * i + 1] - ticks[2 * i]) & mask;
            const double seconds = static_cast<double>(dt) * ctx_.timestampPeriod * 1e-9;
            all += seconds;
            if (f.timedPasses[i].rfind("blur", 0) == 0) blur += seconds;
            else telemetry::registry().record(gpuPassMetric(f.timedPasses[i]), telemetry::microseconds(seconds));
        }
        telemetry::registry().record(metrics_.gpuTotal, telemetry::microseconds(all));
        if (blur > 0.0) telemetry::registry().record(metrics_.gpuBlur, telemetry::microseconds(blur));
    }
    f.timedPasses.clear();
}

void Renderer::drawFrame(const Camera& camera, const FrameOptions& options, const std::vector<PointLight>& lights,
                         const std::vector<DebugLine>& debugLines, const std::vector<GhostCell>& ghosts) {
    devUi_->endFrame();  // even if this frame is skipped below

    Frame& f = frames_[frameIndex_];
    {
        ZoneScopedN("frames-in-flight wait");
        waitTimeline(f.value);  // this slot's previous frame has completed
    }
    readTimestamps(f);
    readDrawStats(f);
    readFragments(f);
    readVisibility(f);
    // Readbacks recorded into this frame are complete now.
    if (f.captureBuffer) {
        const vk::Extent2D e = f.captureExtent;
        std::vector<std::uint8_t> raw(static_cast<std::size_t>(e.width) * e.height * 4);
        f.captureBuffer->read(raw.data(), raw.size());
        const bool bgr = f.captureFormat == vk::Format::eB8G8R8A8Srgb || f.captureFormat == vk::Format::eB8G8R8A8Unorm;
        Capture c{e.width, e.height, std::vector<std::uint8_t>(static_cast<std::size_t>(e.width) * e.height * 3)};
        for (std::size_t i = 0; i < static_cast<std::size_t>(e.width) * e.height; ++i)
            for (std::size_t ch = 0; ch < 3; ++ch) c.rgb[3 * i + ch] = raw[4 * i + (bgr ? 2 - ch : ch)];
        capture_ = std::move(c);
        f.captureBuffer.reset();
    }
    {
        // The gap candidates and picks its last frame made (gap_picks.h;
        // v0.2.13 steps b, c), then the buffer reset for this one: a new
        // seed, no picks, and the latest picks to show.
        auto* words = static_cast<std::uint32_t*>(f.gaps->mapped());
        std::uint32_t* pick = words + gap::kHeaderWords;
        std::uint32_t* shown = pick + gap::kGapTiles;
        auto* seen = reinterpret_cast<std::uint64_t*>(static_cast<std::uint8_t*>(f.gaps->mapped()) + gap::kSampleOffset);
        if (f.gapsWritten) {
            f.gaps->invalidate(gap::kBufferBytes);
            const std::uint32_t tw = words[2], th = words[3], scramble = gap::scramble(words[1]);
            GapPicks picks{f.gapCamera, f.gapInvViewProj, f.gapWidth, f.gapHeight, {}};
            for (std::uint32_t t = 0; tw > 0 && th > 0 && t < gap::kGapTiles; ++t) {
                gapShown_[t] = 0;
                if (!pick[t]) continue;
                const gap::Pick p = gap::unpack(pick[t], t, tw, th, scramble);
                picks.picks.push_back(p);
                gapShown_[t] = (p.x + 1) | (p.y << 16);  // the view's form: a pixel, 0 none
            }
            for (std::uint32_t s = 0; tw > 0 && th > 0 && s < gap::kSamples; ++s)
                if (seen[s] != 0) picks.samples.push_back(gap::unpackSample(seen[s], s / gap::kSamplesPerTile, tw, th, scramble));
            noteSamples(picks.samples, f.value);
            picks.frame = f.value;
            telemetry::registry().set(metrics_.gapCandidates, static_cast<double>(words[0]));
            telemetry::registry().record(metrics_.gapCandidatesFrame, words[0]);
            telemetry::registry().set(metrics_.gapPicks, static_cast<double>(picks.picks.size()));
            gapPicks_ = std::move(picks);
        }
        const vk::Extent2D e = ctx_.swapchain.extent;
        words[0] = 0;
        words[1] = ++gapSeed_;
        words[2] = gap::tileWidth(e.width);
        words[3] = gap::tileHeight(e.height);
        for (std::uint32_t t = 0; t < gap::kGapTiles; ++t) {
            pick[t] = 0;
            shown[t] = gapShown_[t];
        }
        for (std::uint32_t s = 0; s < gap::kSamples; ++s) seen[s] = 0;  // none until a drawn pixel offers a key
        f.gaps->flush(gap::kBufferBytes);
        f.gapsWritten = true;
        f.gapCamera = camera.position;
        f.gapInvViewProj = glm::inverse(viewProjection(camera));
        f.gapWidth = e.width;
        f.gapHeight = e.height;
    }
    if (f.probeBuffer) {
        glm::vec4 texel;
        f.probeBuffer->read(&texel, sizeof texel);
        probe_ = texel;
        f.probeBuffer.reset();
    }
    // What no submission can still read is freed in installMeshes, after a
    // successful acquire (one read of the counter a frame).

    auto recreate = [&] {
        ctx_.device.waitIdle();
        ctx_.recreateSwapchain();
        recreateSwapchainResources();
        resized_ = false;
    };

    std::uint32_t imageIndex = 0;
    const VkResult acq = vkAcquireNextImageKHR(*ctx_.device, *ctx_.swapchain.handle, UINT64_MAX,
                                               *f.imageAvailable, VK_NULL_HANDLE, &imageIndex);
    if (acq == VK_ERROR_OUT_OF_DATE_KHR) {
        recreate();
        return;
    }
    if (acq != VK_SUCCESS && acq != VK_SUBOPTIMAL_KHR)
        throw std::runtime_error("vkAcquireNextImageKHR: " + vk::to_string(static_cast<vk::Result>(acq)));

    const double installStart = glfwGetTime();
    {
        ZoneScopedN("install");
        installMeshes();  // after a successful acquire, so what it installs is recorded this frame
    }
    const double now = glfwGetTime();
    const bool spot = lastSpotCheck_ < 0.0 || now - lastSpotCheck_ >= 1.0;  // at most once a second
    if (spot) {
        staging_->spotCheck();
        pool_->spotCheck();
        lastSpotCheck_ = now;
    }
    {
        ZoneScopedN("record list");
        buildRecords(spot, camera, options.cull, options.wireframe);
    }
    telemetry::registry().record(metrics_.installUs, telemetry::microseconds(glfwGetTime() - installStart));
    f.pool.reset();
    vk::CommandBuffer cmd = *f.cmd;
    {
        ZoneScopedN("recording");
        cmd.begin(vk::CommandBufferBeginInfo{.flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
        if (gpuProfiler_) {
            TracyVkCollect(gpuProfiler_, static_cast<VkCommandBuffer>(cmd))
        }
        {
            TracyVkNamedZone(gpuProfiler_, uploadsZone, static_cast<VkCommandBuffer>(cmd), "uploads", gpuProfiler_ != nullptr);
            recordCopies(cmd);
        }
        record(f, imageIndex, camera, options, lights, debugLines, ghosts);
        // Shader writes the host reads after the fence (the gap count).
        const vk::MemoryBarrier2 toHost{.srcStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
                                        .srcAccessMask = vk::AccessFlagBits2::eShaderStorageWrite,
                                        .dstStageMask = vk::PipelineStageFlagBits2::eHost,
                                        .dstAccessMask = vk::AccessFlagBits2::eHostRead};
        cmd.pipelineBarrier2(vk::DependencyInfo{.memoryBarrierCount = 1, .pMemoryBarriers = &toHost});
        cmd.end();
    }

    const vk::SemaphoreSubmitInfo wait{
        .semaphore = *f.imageAvailable, .stageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput};
    // Signals the swapchain image's binary semaphore for present, and the
    // timeline's next value: each submission's value is the previous plus one.
    const std::uint64_t value = submitted_ + 1;
    FATAL_UNLESS(value > f.value, "timeline: a frame slot's value didn't increase");
    const vk::SemaphoreSubmitInfo signals[] = {
        {.semaphore = *renderFinished_[imageIndex], .stageMask = vk::PipelineStageFlagBits2::eAllCommands},
        {.semaphore = *timeline_, .value = value, .stageMask = vk::PipelineStageFlagBits2::eAllCommands},
    };
    const vk::CommandBufferSubmitInfo cmdInfo{.commandBuffer = cmd};
    {
        ZoneScopedN("submit");
        ctx_.queue.submit2(vk::SubmitInfo2{
            .waitSemaphoreInfoCount = 1, .pWaitSemaphoreInfos = &wait,
            .commandBufferInfoCount = 1, .pCommandBufferInfos = &cmdInfo,
            .signalSemaphoreInfoCount = 2, .pSignalSemaphoreInfos = signals});
    }
    submitted_ = value;
    f.value = value;
    {
        const alloc_count::Scope meshPath;
        // This frame's copies read their staging chains, and its moves their
        // old ranges: both are freed once it completes.
        for (StagingCopy& c : copies_) blockRelease_.retire(value, std::move(c.d.chain));
        copies_.clear();
        for (const MoveCopy& m : moves_) rangeRelease_.retire(value, m.old);
        moves_.clear();
    }

    const VkSemaphore renderDone = *renderFinished_[imageIndex];
    const VkSwapchainKHR swap = *ctx_.swapchain.handle;
    const VkPresentInfoKHR pi{.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
                              .waitSemaphoreCount = 1, .pWaitSemaphores = &renderDone,
                              .swapchainCount = 1, .pSwapchains = &swap, .pImageIndices = &imageIndex};
    VkResult pres = VK_SUCCESS;
    {
        ZoneScopedN("present");
        pres = vkQueuePresentKHR(*ctx_.queue, &pi);
    }
    frameIndex_ = (frameIndex_ + 1) % kFramesInFlight;

    if (pres == VK_ERROR_OUT_OF_DATE_KHR || pres == VK_SUBOPTIMAL_KHR || resized_) {
        recreate();
    } else if (pres != VK_SUCCESS) {
        throw std::runtime_error("vkQueuePresentKHR: " + vk::to_string(static_cast<vk::Result>(pres)));
    }
}

void Renderer::record(Frame& frame, std::uint32_t imageIndex, const Camera& camera, const FrameOptions& options,
                      const std::vector<PointLight>& pointLights, const std::vector<DebugLine>& debugLines,
                      const std::vector<GhostCell>& ghosts) {
    const vk::CommandBuffer cmd = *frame.cmd;
    const vk::Extent2D extent = ctx_.swapchain.extent;
    GBuffer& gb = *gbuffer_;

    // The camera is the render origin: the mesh origin (and every light and
    // debug line) is rebased against it in f64, then the f32 matrices built.
    const glm::mat4 viewProj = viewProjection(camera);
    // Per record, for the debug lines: its origin rebased against the camera.
    // (The meshes' draws take each item's origin cell instead, below: the
    // fragment shader hashes variant cells and edges from it plus the
    // mesh-relative position, with 32-bit wrap, as on the CPU,
    // block_mesh.cpp resolvePositional.)
    const int viewFlags = (options.view == DebugView::Variant ? 1 : 0) | (options.variants ? 0 : 2);
    const std::uint64_t payloadsAddress = payloads_ ? payloads_->address() : 0;
    // A position split into its cell and the offset within it (v0.2.16 c1).
    auto splitCell = [](const WorldPos& p, int w, float fw) { return splitIntoCell(p, w, fw); };
    auto meshRelOf = [&](const DrawRecord& r) { return rebase(r.origin, camera.position).v; };
    const bool drawEdges = options.wireframe && !records_.empty();

    std::vector<LineVertex> lines;
    for (const DebugLine& l : debugLines) {
        lines.push_back({rebase(l.a, camera.position).v, l.color});
        lines.push_back({rebase(l.b, camera.position).v, l.color});
    }

    // Point lights: rebased like everything else, then uploaded for this
    // frame (its fence has signalled, so the buffer is free).
    const LightingSettings& ls = options.light;
    std::vector<GpuLight> gpuLights;
    for (const PointLight& l : pointLights) {
        if (gpuLights.size() == kMaxPointLights) break;
        const RenderPos rel = rebase(l.pos, camera.position);
        gpuLights.push_back({glm::vec4(rel.v, l.radius), glm::vec4(l.color * (l.intensity * ls.pointScale), 0.0f)});
        if (options.lightGizmos) {
            // A small cross at the light, and its radius sphere as three
            // great circles, in the light's color.
            const glm::vec3 c = glm::min(l.color, glm::vec3(1.0f));
            for (int axis = 0; axis < 3; ++axis) {
                glm::vec3 d(0.0f);
                d[axis] = 0.15f;
                lines.push_back({rel.v - d, c});
                lines.push_back({rel.v + d, c});
            }
            for (int plane = 0; plane < 3; ++plane)
                for (int i = 0; i < kSphereSegments; ++i) {
                    auto point = [&](int k) {
                        const float a = 6.2831853f * static_cast<float>(k) / kSphereSegments;
                        glm::vec3 p(0.0f);
                        p[plane] = std::cos(a) * l.radius;
                        p[(plane + 1) % 3] = std::sin(a) * l.radius;
                        return rel.v + p;
                    };
                    lines.push_back({point(i), c});
                    lines.push_back({point(i + 1), c});
                }
        }
    }
    if (!gpuLights.empty()) frame.lights->write(gpuLights.data(), sizeof(GpuLight) * gpuLights.size());

    if (lines.size() > kMaxLineVertices) lines.resize(kMaxLineVertices);
    if (!lines.empty()) frame.lines->write(lines.data(), sizeof(LineVertex) * lines.size());

    // Sun radiance π·E, so a white Lambert face facing it reflects exactly E.
    const LightingPush lightPush{glm::inverse(viewProj),
                                 glm::vec4(-kLightDir, 0.0f),
                                 glm::vec4(glm::vec3(kPi * ls.sun), 0.0f),
                                 glm::vec4(kBackground, 1.0f),
                                 ls.ambient,
                                 static_cast<std::uint32_t>(gpuLights.size()),
                                 (options.gaps ? 1u : 0u) | (options.heatmap ? 2u : 0u),
                                 options.gapSlope};
    const HazeSettings& haze = options.haze;
    const float tanHalfY = std::tan(0.5f * Camera::kFovY);
    const float aspectRatio = static_cast<float>(extent.width) / static_cast<float>(extent.height);
    const PresentPush presentPush{static_cast<std::int32_t>(options.view),
                                  Camera::kNear,  // no far plane (reverse-Z, infinite)
                                  kDepthVisRange,
                                  std::exp2(ls.exposureEv),
                                  options.oit.view,
                                  {kBackground.r, kBackground.g, kBackground.b},
                                  std::max(haze.scale, 1.0f),
                                  std::max(haze.full, 1.0f),
                                  haze.tint,
                                  haze.blur,
                                  glm::vec2(tanHalfY * aspectRatio, tanHalfY)};
    const OitSettings& oit = options.oit;
    const TranslucentFrame translucentFrame{glm::vec4(-kLightDir, oit.momentBias),
                                            glm::vec4(glm::vec3(kPi * ls.sun), oit.overestimation),
                                            glm::vec4(Camera::kNear, 0.0f, static_cast<float>(gpuLights.size()),
                                                      oit.glassFrames ? 1.0f : 0.0f)};
    frame.translucentFrame->write(&translucentFrame, sizeof translucentFrame);
    // Preview ghosts: one group (a ghost cell next to another shares no
    // face), mesh-relative to the first ghost's corner, rebased like the world.
    std::vector<MeshVertex> ghostVerts;
    std::vector<std::uint32_t> ghostIdx;
    const WorldPos ghostOrigin = ghosts.empty() ? WorldPos{} : cellCorner(ghosts.front().cell);
    {
        auto isGhost = [&](const CellPos& c) {
            return std::any_of(ghosts.begin(), ghosts.end(), [&](const GhostCell& g) { return g.cell == c; });
        };
        for (std::size_t i = 0; i < ghosts.size() && i < kMaxGhostCells; ++i) {
            const GhostCell& g = ghosts[i];
            const glm::vec3 corner(rebase(cellCorner(g.cell), ghostOrigin).v);  // small offsets: exact
            for (int w = 0; w < orient::kFaceCount; ++w) {
                const auto face = static_cast<orient::Face>(w);
                if (ghosts.size() > 1 && isGhost(g.cell + orient::faceNormal(face))) continue;
                // Ghost faces are single cells: a random or matched tile is
                // chosen here, with the shader's own code (variants.glsl), so
                // the ghost shows the tile the placed block will.
                const FaceTexture tex = resolvePositional(faceTexture(registry_.states(), g.state, face), g.cell, face);
                appendFace(ghostVerts, ghostIdx, tex, face, corner, ghostMaterialId(registry_.states().type(g.state)), kGhostInflate);
            }
        }
    }
    if (!ghostIdx.empty()) {
        frame.ghostVertices->write(ghostVerts.data(), sizeof(MeshVertex) * ghostVerts.size());
        frame.ghostIndices->write(ghostIdx.data(), sizeof(std::uint32_t) * ghostIdx.size());
    }
    const auto ghostIndexCount = static_cast<std::uint32_t>(ghostIdx.size());
    // The frame's draw items and indirect commands (v0.2.16 c1): an item per
    // record (and one for the preview ghosts' origin), each array's
    // commands naming it by firstInstance, so a pass records one draw a
    // kind (far surfaces: one per pool buffer, whose indices it binds).
    const CameraCell cam = splitCell(camera.position, viewFlags, 0.0f);
    // The preview ghosts' origin: an item of its own, this frame's.
    {
        const CameraCell o = splitCell(ghostOrigin, 0, 1.0f);
        const GpuItem ghost{glm::ivec4(o.cell.x, o.cell.y, o.cell.z, 0), o.frac};
        frame.ghostItem->write(&ghost, sizeof ghost);
    }
    // The draw list's counters zeroed by the host (owner, 2026-12-09: the
    // buffer is host-visible, so no Vulkan command for it; its slot's fence
    // has signalled, and the submit makes the write visible).
    std::memset(frame.drawStats->mapped(), 0, sizeof(std::uint32_t) * kDrawStats);
    frame.drawStats->flush(sizeof(std::uint32_t) * kDrawStats);
    // And the occlusion test's visibility bits (v0.2.16 c4a), likewise.
    std::memset(frame.visibility->mapped(), 0, kVisibilityBytes);
    frame.visibility->flush(kVisibilityBytes);
    // The draw list (v0.2.16 c2; compacted, octree tuning): each array's
    // commands appended by the compute passes in no fixed order, drawn by
    // one indirect draw with its count from the counters (far surfaces: one
    // per pool buffer, whose indices it binds).
    const auto itemCount = static_cast<std::uint32_t>(items_.size());
    constexpr auto kStride = static_cast<std::uint32_t>(sizeof(vk::DrawIndexedIndirectCommand));
    // An array's distance band: its commands, and its command count for a
    // G-buffer pass (0 or 1) in the counters.
    auto arrayOffset = [](std::size_t array, std::size_t band) {
        return vk::DeviceSize{region(array, band)} * kMaxItems * sizeof(vk::DrawIndexedIndirectCommand);
    };
    auto countOffset = [](std::uint32_t pass, std::size_t array, std::size_t band) {
        return vk::DeviceSize{(kDrawCountBase + pass * kCommandRegions + region(array, band)) * sizeof(std::uint32_t)};
    };
    // Each band of an array, nearest first; one (band 0) for an unbanded
    // array and in the second pass, whose few newly visible items gain
    // nothing from an order.
    auto drawBands = [&](vk::CommandBuffer c, std::uint32_t pass, std::size_t array) {
        for (std::size_t band = 0; band < (banded(array) && pass == 0 ? kDistanceBands : 1); ++band)
            c.drawIndexedIndirectCount(drawCommands_->get(), arrayOffset(array, band), frame.drawStats->get(),
                                       countOffset(pass, array, band), itemCount, kStride);
    };
    const bool anyOpaque = kindCount_[0] > 0, anyTranslucent = kindCount_[1] > 0, anyCutout = kindCount_[2] > 0, anySurface = kindCount_[3] > 0;
    const bool hasMesh = itemCount > 0 && ((quadIndices_ && (anyOpaque || anyCutout)) || anySurface);
    const TranslucentPush translucentPush{viewProj, cam.cell, glm::vec4(glm::vec3(cam.frac), ls.ambient), frame.ghostItem->address(),
                                          payloadsAddress};
    const bool hasTranslucent = (anyTranslucent && quadIndices_ != nullptr) || ghostIndexCount > 0;
    const LinesPush linesPush{viewProj, glm::vec4(0.0f, 0.0f, 0.0f, kLineBias)};  // already camera-relative


    // Swapchain contents are discarded every frame; the acquire semaphore
    // wait is at COLOR_ATTACHMENT_OUTPUT, so the first barrier chains off it.
    ImageState& swapState = swapchainStates_[imageIndex];
    swapState = {vk::PipelineStageFlagBits2::eColorAttachmentOutput, vk::AccessFlagBits2::eNone,
                 vk::ImageLayout::eUndefined};

    RenderGraph graph;
    graph.profileWith(gpuProfiler_);
    const ResourceId swap = graph.importImage(
        {"swapchain", ctx_.swapchain.images[imageIndex], *ctx_.swapchain.views[imageIndex],
         vk::ImageAspectFlagBits::eColor, &swapState},
        FinalUse::Present);
    const ResourceId gb0 = graph.importImage(gb.gb0.graphImage());
    const ResourceId gb1 = graph.importImage(gb.gb1.graphImage());
    const ResourceId gb2 = graph.importImage(gb.gb2.graphImage());
    const ResourceId gb3 = graph.importImage(gb.gb3.graphImage());
    const ResourceId depth = graph.importImage(gb.depth.graphImage());
    const ResourceId hdr = graph.importImage(gb.hdr.graphImage());
    const ResourceId textures = graph.importImage(textures_.image.graphImage());
    const ResourceId oitB0 = graph.importImage(gb.oitB0.graphImage());
    const ResourceId oitMoments = graph.importImage(gb.oitMoments.graphImage());
    const ResourceId oitAccum = graph.importImage(gb.oitAccum.graphImage());
    const ResourceId hiZ = graph.importImage(gb.hiZ.graphImage());

    // Buffer barriers, naming the buffers they order (cheaper for
    // synchronization validation to track than global ones, the same on the
    // GPU).
    using S2 = vk::PipelineStageFlagBits2;
    using A2 = vk::AccessFlagBits2;
    auto barrier = [](vk::Buffer buffer, vk::PipelineStageFlags2 srcStage, vk::AccessFlags2 srcAccess, vk::PipelineStageFlags2 dstStage,
                      vk::AccessFlags2 dstAccess) {
        return vk::BufferMemoryBarrier2{.srcStageMask = srcStage, .srcAccessMask = srcAccess, .dstStageMask = dstStage,
                                        .dstAccessMask = dstAccess, .buffer = buffer, .offset = 0, .size = VK_WHOLE_SIZE};
    };
    // The frame's view for both compute passes (v0.2.16 c3, c4): relative
    // to the camera's cell. The planes are camera-relative, so each plane's
    // w takes the camera's fraction, n·(p − f) + w = n·p + (w − n·f); the
    // matrix subtracts it first.
    FATAL_UNLESS(extent.width < (1u << 15) && extent.height < (1u << 15),
                 "depth pyramid and occlusion test: an extent past 2^15 (their integer footprints)");
    {
        CullFrame cf{.viewProj = viewProj * glm::translate(glm::mat4(1.0f), -glm::vec3(cam.frac)),
                     .cameraCell = glm::ivec4(cam.cell.x, cam.cell.y, cam.cell.z, options.cull ? 1 : 0),
                     .extent = glm::uvec4(extent.width, extent.height, 0, 0)};
        const Frustum frustum = frustumOf(viewProj);
        FATAL_UNLESS(frustum.count <= 5, "draw list: more frustum planes than it holds");
        for (int k = 0; k < 5; ++k) {
            const glm::vec4 p = k < frustum.count ? frustum.planes[static_cast<std::size_t>(k)] : glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
            cf.planes[k] = glm::vec4(glm::vec3(p), p.w - glm::dot(glm::vec3(p), glm::vec3(cam.frac)));
        }
        frame.cullFrame->write(&cf, sizeof cf);  // its slot's fence has signalled
    }
    const CullPush cullPush{.frame = frame.cullFrame->address(), .items = itemTable_->address(),
                            .commands = drawCommands_->address(), .stats = frame.drawStats->address(),
                            .states = itemStates_->address(), .visible = frame.visibility->address(),
                            .itemCount = itemCount, .poolBuffers = static_cast<std::uint32_t>(poolBuffers_.size())};

    // The first draw list (v0.2.16 c2-c4b): the table's changes copied in,
    // then the compute pass writes the G-buffer arrays' slots for the items
    // in the frustum that were visible last frame; the first G-buffer pass
    // reads them as indirect commands, the vertex fetch the table.
    graph.addPass(PassDesc{
        .name = "draws",
        .record = [&](vk::CommandBuffer c) {
            // Earlier frames' reads of the commands (and, when entries
            // change, of the table) before this frame's writes, and the last
            // frame's states before they are read: a barrier's first scope is
            // every earlier command.
            const bool changes = !dirtyItems_.empty();
            {
                vk::BufferMemoryBarrier2 before[3];
                std::uint32_t n = 0;
                before[n++] = barrier(drawCommands_->get(), S2::eDrawIndirect | S2::eComputeShader, A2::eNone, S2::eComputeShader,
                                      A2::eShaderStorageWrite);
                before[n++] = barrier(itemStates_->get(), S2::eComputeShader, A2::eShaderStorageWrite, S2::eComputeShader | S2::eClear,
                                      A2::eShaderStorageRead | A2::eShaderStorageWrite | A2::eTransferWrite);
                if (changes)
                    before[n++] = barrier(itemTable_->get(), S2::eVertexAttributeInput | S2::eComputeShader, A2::eNone, S2::eCopy,
                                          A2::eTransferWrite);
                c.pipelineBarrier2(vk::DependencyInfo{.bufferMemoryBarrierCount = n, .pBufferMemoryBarriers = before});
            }
            if (!statesCleared_) {
                // Once: no item visible before the first frame (the same
                // first frame every run: determinism).
                c.fillBuffer(itemStates_->get(), 0, VK_WHOLE_SIZE, 0);
                const vk::BufferMemoryBarrier2 cleared =
                    barrier(itemStates_->get(), S2::eClear, A2::eTransferWrite, S2::eComputeShader, A2::eShaderStorageRead | A2::eShaderStorageWrite);
                c.pipelineBarrier2(vk::DependencyInfo{.bufferMemoryBarrierCount = 1, .pBufferMemoryBarriers = &cleared});
                statesCleared_ = true;
            }
            recordTableChanges(frame, c);
            if (!tableCopies_.empty()) {
                const vk::BufferMemoryBarrier2 copied =
                    barrier(itemTable_->get(), S2::eCopy, A2::eTransferWrite, S2::eComputeShader | S2::eVertexAttributeInput,
                            A2::eShaderStorageRead | A2::eVertexAttributeRead);
                c.pipelineBarrier2(vk::DependencyInfo{.bufferMemoryBarrierCount = 1, .pBufferMemoryBarriers = &copied});
            }
            frame.drawStatsWritten = itemCount > 0;
            if (itemCount == 0) return;
            c.bindPipeline(vk::PipelineBindPoint::eCompute, *drawListPipeline_);
            c.pushConstants(*drawListLayout_, vk::ShaderStageFlagBits::eCompute, 0, sizeof(CullPush), &cullPush);
            c.dispatch((itemCount + 63) / 64, 1, 1);
            // The commands to the first G-buffer pass; the states and the
            // counters to the occlusion test.
            const vk::BufferMemoryBarrier2 after[3] = {
                barrier(drawCommands_->get(), S2::eComputeShader, A2::eShaderStorageWrite, S2::eDrawIndirect, A2::eIndirectCommandRead),
                barrier(itemStates_->get(), S2::eComputeShader, A2::eShaderStorageWrite, S2::eComputeShader,
                        A2::eShaderStorageRead | A2::eShaderStorageWrite),
                barrier(frame.drawStats->get(), S2::eComputeShader, A2::eShaderStorageWrite, S2::eComputeShader | S2::eDrawIndirect,
                        A2::eShaderStorageRead | A2::eShaderStorageWrite | A2::eIndirectCommandRead),
            };
            c.pipelineBarrier2(vk::DependencyInfo{.bufferMemoryBarrierCount = 3, .pBufferMemoryBarriers = after});
        },
    });
    // Both G-buffer passes (v0.2.16 c4b) record the same draws over the same
    // arrays, which the compute passes fill differently for each.
    // --count-fragments: each draw group's fragment shader invocations, a
    // query each (the first pass's, then the second's).
    std::uint32_t gbufferPass = 0;
    frame.fragmentQueries = 0;
    frame.fragmentPixels = extent.width * extent.height;
    auto counted = [&](vk::CommandBuffer c, std::size_t group, auto&& draw) {
        const auto q = static_cast<std::uint32_t>((gbufferPass - 1) * kFragmentGroups + group);  // recordGBuffer's pass
        if (!*frame.fragments) return draw();
        c.beginQuery(*frame.fragments, q, {});
        draw();
        c.endQuery(*frame.fragments, q);
        frame.fragmentQueries |= 1u << q;
    };
    auto recordGBuffer = [&](vk::CommandBuffer c) {
        const std::uint32_t pass = gbufferPass++;
        c.bindPipeline(vk::PipelineBindPoint::eGraphics, *gbufferPipeline_);
        if (!hasMesh) return;
        c.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, *gbufferPipelineLayout_, 0, *gbufferSet_, {});
        c.bindVertexBuffers(0, itemTable_->get(), vk::DeviceSize{0});  // the items, per instance
        const auto stages = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment;
        // The draw list's arrays (v0.2.16 c2): opaque faces, then cutout
        // faces, alpha-tested (the same items, their other quads).
        GBufferPush push{viewProj, cam.cell, cam.frac, 0, payloadsAddress, glm::vec2(options.light.slopeStart, options.light.slopeEnd), 0};
        if (quadIndices_ && (anyOpaque || anyCutout)) {
            // Profiling builds time the pass's two parts apart (Tracy GPU
            // zones: the quads, the far surfaces).
            TracyVkNamedZone(gpuProfiler_, quadsZone, static_cast<VkCommandBuffer>(c), "gbuffer quads", gpuProfiler_ != nullptr);
            c.bindIndexBuffer(quadIndices_->get(), 0, vk::IndexType::eUint32);
            // The 3D first, writing the stencil, then the 2D's blocks, only
            // where it is still clear (octree step 6a; item_table.glsl's
            // arrays: 0 and 1 the 3D's, 3 and 4 the 2D's).
            const std::tuple<vk::Pipeline, std::size_t, std::size_t> draws[] = {
                {*gbufferPipeline_, 0, 0}, {*cutoutPipeline_, 1, 1}, {*gbuffer2DPipeline_, 3, 2}, {*cutout2DPipeline_, 4, 3}};
            for (const auto& [pipeline, array, group] : draws) {
                const bool cutout = array == 1 || array == 4;
                if (!(cutout ? anyCutout : anyOpaque)) continue;
                c.bindPipeline(vk::PipelineBindPoint::eGraphics, pipeline);
                push.quadArray = cutout ? 2 : 0;
                c.pushConstants(*gbufferPipelineLayout_, stages, 0, sizeof(GBufferPush), &push);
                counted(c, group, [&] { drawBands(c, pass, array); });
            }
        }
        // Far surfaces last (v0.2.15 step c): mostly behind what is
        // already drawn, so early depth testing rejects them; the 2D, so
        // stencil-tested too (octree step 6a). One
        // indirect draw per pool buffer, its indices bound.
        if (anySurface) {
            TracyVkNamedZone(gpuProfiler_, surfacesZone, static_cast<VkCommandBuffer>(c), "gbuffer surfaces", gpuProfiler_ != nullptr);
            c.bindPipeline(vk::PipelineBindPoint::eGraphics, *surfacePipeline_);
            c.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, *surfacePipelineLayout_, 0, *gbufferSet_, {});
            SurfacePush sp{viewProj, cam.cell, glm::vec4(glm::vec3(cam.frac), static_cast<float>(surface::kHeightStep)), 0, payloadsAddress, 0};
            counted(c, 4, [&] {
                for (std::size_t b = 0; b < poolBuffers_.size(); ++b) {
                    sp.vertices = poolBuffers_[b].address();
                    c.pushConstants(*surfacePipelineLayout_, vk::ShaderStageFlagBits::eVertex, 0, sizeof(SurfacePush), &sp);
                    c.bindIndexBuffer(poolBuffers_[b].get(), 0, vk::IndexType::eUint16);
                    drawBands(c, pass, 5 + b);
                }
            });
        }
    };
    // The first G-buffer pass: the items visible last frame.
    graph.addPass(PassDesc{
        .name = "gbuffer",
        .colors = {{.id = gb0, .clear = vk::ClearColorValue{0.0f, 0.0f, 0.0f, 0.0f}},
                   {.id = gb1, .clear = vk::ClearColorValue{0.5f, 0.5f, 0.0f, 0.0f}},
                   {.id = gb2, .clear = vk::ClearColorValue{0.0f, 0.0f, 0.0f, 0.0f}},
                   {.id = gb3, .clear = vk::ClearColorValue{std::array<std::uint32_t, 4>{0, 0, 0, 0}}}},
        .depth = DepthAttachment{.id = depth, .clearDepth = 0.0f},  // reverse-Z: 0 is infinitely far
        .renderArea = extent,
        .sampled = {textures},
        .record = recordGBuffer,
    });
    // The depth pyramid (v0.2.16 c4), from the first pass's depth: one
    // dispatch a level, each reading the one below.
    graph.addPass(PassDesc{
        .name = "hiz",
        .computeSampled = {depth},
        .computeStorage = {hiZ},
        .record = [&](vk::CommandBuffer c) {
            c.bindPipeline(vk::PipelineBindPoint::eCompute, *hizPipeline_);
            for (std::size_t l = 0; l < gb.hiZExtent.size(); ++l) {
                if (l > 0) {
                    // The level below written before it is read.
                    const vk::ImageMemoryBarrier2 below{
                        .srcStageMask = S2::eComputeShader, .srcAccessMask = A2::eShaderStorageWrite,
                        .dstStageMask = S2::eComputeShader, .dstAccessMask = A2::eShaderSampledRead,
                        .oldLayout = vk::ImageLayout::eGeneral, .newLayout = vk::ImageLayout::eGeneral,
                        .srcQueueFamilyIndex = vk::QueueFamilyIgnored, .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
                        .image = gb.hiZ.image(),
                        .subresourceRange = {vk::ImageAspectFlagBits::eColor, static_cast<std::uint32_t>(l - 1), 1, 0, 1}};
                    c.pipelineBarrier2(vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &below});
                }
                c.bindDescriptorSets(vk::PipelineBindPoint::eCompute, *hizPipelineLayout_, 0, *hizSets_[l], {});
                c.dispatch((gb.hiZExtent[l].width + 7) / 8, (gb.hiZExtent[l].height + 7) / 8, 1);
            }
            // (The last level is ordered before the occlusion test by the
            // graph: the pyramid is that pass's storage image too.)
        },
    });
    // The occlusion test and the second draw list (v0.2.16 c4b): each item
    // in the frustum, its box against the pyramid; the visible set for next
    // frame (and the bits read back), the second pass's commands for those
    // not drawn in the first, and the translucent commands.
    graph.addPass(PassDesc{
        .name = "occlusion",
        .computeStorage = {hiZ},
        .record = [&](vk::CommandBuffer c) {
            frame.visibilityWritten = itemCount > 0;
            if (itemCount == 0) return;
            // The first G-buffer pass's reads of the commands and their
            // counts before they are rewritten.
            const vk::BufferMemoryBarrier2 before[2] = {
                barrier(drawCommands_->get(), S2::eDrawIndirect, A2::eNone, S2::eComputeShader, A2::eShaderStorageWrite),
                barrier(frame.drawStats->get(), S2::eDrawIndirect, A2::eNone, S2::eComputeShader, A2::eShaderStorageWrite)};
            c.pipelineBarrier2(vk::DependencyInfo{.bufferMemoryBarrierCount = 2, .pBufferMemoryBarriers = before});
            c.bindPipeline(vk::PipelineBindPoint::eCompute, *occlusionPipeline_);
            c.bindDescriptorSets(vk::PipelineBindPoint::eCompute, *occlusionPipelineLayout_, 0, *occlusionSet_, {});
            c.pushConstants(*occlusionPipelineLayout_, vk::ShaderStageFlagBits::eCompute, 0, sizeof(CullPush), &cullPush);
            c.dispatch((itemCount + 63) / 64, 1, 1);
            // The commands to the second G-buffer pass and the translucency
            // passes; the counters and the bits to the host. (The states:
            // next frame's barrier.)
            const vk::BufferMemoryBarrier2 after[3] = {
                barrier(drawCommands_->get(), S2::eComputeShader, A2::eShaderStorageWrite, S2::eDrawIndirect, A2::eIndirectCommandRead),
                barrier(frame.drawStats->get(), S2::eComputeShader, A2::eShaderStorageWrite, S2::eHost | S2::eDrawIndirect,
                        A2::eHostRead | A2::eIndirectCommandRead),
                barrier(frame.visibility->get(), S2::eComputeShader, A2::eShaderStorageWrite, S2::eHost, A2::eHostRead),
            };
            c.pipelineBarrier2(vk::DependencyInfo{.bufferMemoryBarrierCount = 3, .pBufferMemoryBarriers = after});
        },
    });
    // The second G-buffer pass: the items newly visible, over the first's
    // targets and depth.
    graph.addPass(PassDesc{
        .name = "gbuffer2",
        .colors = {{.id = gb0, .load = vk::AttachmentLoadOp::eLoad},
                   {.id = gb1, .load = vk::AttachmentLoadOp::eLoad},
                   {.id = gb2, .load = vk::AttachmentLoadOp::eLoad},
                   {.id = gb3, .load = vk::AttachmentLoadOp::eLoad}},
        .depth = DepthAttachment{.id = depth, .load = true},
        .renderArea = extent,
        .sampled = {textures},
        .record = recordGBuffer,
    });
    graph.addPass(PassDesc{
        .name = "lighting",
        .colors = {{.id = hdr, .load = vk::AttachmentLoadOp::eDontCare}},  // every pixel written: emission + lighting
        .renderArea = extent,
        .sampled = {gb0, gb1, gb2, depth, gb3},
        .record = [&](vk::CommandBuffer c) {
            c.bindPipeline(vk::PipelineBindPoint::eGraphics, *lightingPipeline_);
            c.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, *lightingPipelineLayout_, 0,
                                 {*lightingSet_, *frame.lightSet}, {});
            c.pushConstants(*lightingPipelineLayout_, vk::ShaderStageFlagBits::eFragment, 0, sizeof(lightPush),
                            &lightPush);
            c.draw(3, 1, 0, 0);
        },
    });
    // Both translucency passes draw the same geometry: the world's translucent
    // mesh, then the preview ghosts (order doesn't matter: both passes sum).
    auto drawTranslucent = [&](vk::CommandBuffer c, vk::PipelineLayout layout, vk::Pipeline world, vk::Pipeline ghost) {
        const auto stages = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment;
        if (anyTranslucent && quadIndices_) {
            c.bindPipeline(vk::PipelineBindPoint::eGraphics, world);
            c.bindIndexBuffer(quadIndices_->get(), 0, vk::IndexType::eUint32);
            c.bindVertexBuffers(0, itemTable_->get(), vk::DeviceSize{0});  // the items, per instance
            c.pushConstants(layout, stages, 0, sizeof(TranslucentPush), &translucentPush);
            drawBands(c, 1, 2);
        }
        if (ghostIndexCount > 0) {
            c.bindPipeline(vk::PipelineBindPoint::eGraphics, ghost);
            c.bindVertexBuffers(0, frame.ghostVertices->get(), vk::DeviceSize{0});
            c.bindIndexBuffer(frame.ghostIndices->get(), 0, vk::IndexType::eUint32);
            c.pushConstants(layout, stages, 0, sizeof(TranslucentPush), &translucentPush);
            c.drawIndexed(ghostIndexCount, 1, 0, 0, 0);  // the ghosts' origin: their own item (push items)
        }
    };

    // Moment-based OIT, pass 1: total absorbance + moments as boundary
    // integrals (render/transparency). The targets are cleared even with no
    // translucent geometry, since present reads them.
    graph.addPass(PassDesc{
        .name = "absorbance",
        .colors = {{.id = oitB0, .clear = vk::ClearColorValue{0.0f, 0.0f, 0.0f, 0.0f}},
                   {.id = oitMoments, .clear = vk::ClearColorValue{0.0f, 0.0f, 0.0f, 0.0f}}},
        .renderArea = extent,
        .sampled = {depth, textures},
        .record = [&](vk::CommandBuffer c) {
            if (!hasTranslucent) return;
            c.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, *absorbancePipelineLayout_, 0,
                                 {*absorbanceSet_, *frame.lightSet}, {});
            drawTranslucent(c, *absorbancePipelineLayout_, *absorbancePipeline_, *ghostAbsorbancePipeline_);
        },
    });
    // Pass 2: shade camera-facing translucent faces, attenuated by the
    // transmittance reconstructed from the moments, added up.
    graph.addPass(PassDesc{
        .name = "translucent",
        .colors = {{.id = oitAccum, .clear = vk::ClearColorValue{0.0f, 0.0f, 0.0f, 0.0f}}},
        .renderArea = extent,
        .sampled = {depth, oitB0, oitMoments, textures},
        .record = [&](vk::CommandBuffer c) {
            if (!hasTranslucent) return;
            c.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, *translucentPipelineLayout_, 0,
                                 {*translucentSet_, *frame.lightSet}, {});
            drawTranslucent(c, *translucentPipelineLayout_, *translucentPipeline_, *ghostTranslucentPipeline_);
        },
    });
    // The haze's blur (v0.2.15 step a): HDR, dual-Kawase down to ½, ¼ and up
    // to ½ (owner, 2026-12-05: no ⅛ level, the blur was stronger than
    // needed); none when the blur strength is 0 (present then doesn't
    // read it). Translucency is left out: it is only drawn within kOitFar
    // (384), where the haze is about 0.
    const std::array<ResourceId, 2> hazeImg{graph.importImage(gb.haze[0].graphImage()), graph.importImage(gb.haze[1].graphImage())};
    struct BlurStep {
        const char* name;
        ResourceId source, target;
        vk::Extent2D sourceExtent, targetExtent;
        bool up;
    };
    const BlurStep blurSteps[] = {
        {"blur down 1/2", hdr, hazeImg[0], extent, gb.hazeExtent[0], false},
        {"blur down 1/4", hazeImg[0], hazeImg[1], gb.hazeExtent[0], gb.hazeExtent[1], false},
        {"blur up 1/2", hazeImg[1], hazeImg[0], gb.hazeExtent[1], gb.hazeExtent[0], true},
    };
    for (std::size_t i = 0; i < (haze.blur > 0.0f ? std::size(blurSteps) : 0); ++i) {
        const BlurStep& b = blurSteps[i];
        const BlurPush push{glm::vec2(1.0f / static_cast<float>(b.sourceExtent.width), 1.0f / static_cast<float>(b.sourceExtent.height))};
        graph.addPass(PassDesc{
            .name = b.name,
            .colors = {{.id = b.target, .load = vk::AttachmentLoadOp::eDontCare}},
            .renderArea = b.targetExtent,
            .sampled = {b.source},
            .record = [&, i, push](vk::CommandBuffer c) {
                c.bindPipeline(vk::PipelineBindPoint::eGraphics, blurSteps[i].up ? *blurUpPipeline_ : *blurDownPipeline_);
                c.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, *blurPipelineLayout_, 0, *blurSets_[i], {});
                c.pushConstants(*blurPipelineLayout_, vk::ShaderStageFlagBits::eFragment, 0, sizeof(BlurPush), &push);
                c.draw(3, 1, 0, 0);
            },
        });
    }
    graph.addPass(PassDesc{
        .name = "present",
        .colors = {{.id = swap, .load = vk::AttachmentLoadOp::eDontCare}},
        .renderArea = extent,
        .sampled = {hdr, gb0, gb1, depth, gb3, gb2, oitB0, oitMoments, oitAccum, hazeImg[0]},
        .record = [&](vk::CommandBuffer c) {
            c.bindPipeline(vk::PipelineBindPoint::eGraphics, *presentPipeline_);
            c.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, *presentPipelineLayout_, 0, *presentSet_, {});
            c.pushConstants(*presentPipelineLayout_, vk::ShaderStageFlagBits::eFragment, 0, sizeof(presentPush),
                            &presentPush);
            c.draw(3, 1, 0, 0);
        },
    });
    if (!lines.empty() || drawEdges) {
        // Caller lines (the Right Alt overlays) + light gizmos + the wireframe,
        // over the final image.
        graph.addPass(PassDesc{
            .name = "lines",
            .colors = {{.id = swap, .load = vk::AttachmentLoadOp::eLoad}},
            .renderArea = extent,
            .sampled = {depth},
            .record = [&](vk::CommandBuffer c) {
                c.bindPipeline(vk::PipelineBindPoint::eGraphics, *linesPipeline_);
                c.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, *linesPipelineLayout_, 0, *linesSet_, {});
                if (!lines.empty()) {
                    c.bindVertexBuffers(0, frame.lines->get(), vk::DeviceSize{0});
                    c.pushConstants(*linesPipelineLayout_, vk::ShaderStageFlagBits::eVertex, 0, sizeof(LinesPush),
                                    &linesPush);
                    c.draw(static_cast<std::uint32_t>(lines.size()), 1, 0, 0);
                }
                if (drawEdges) {
                    // Every quad's outline, opaque, translucent then cutout, from the quads themselves.
                    c.bindPipeline(vk::PipelineBindPoint::eGraphics, *quadLinesPipeline_);
                    c.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, *quadLinesPipelineLayout_, 0, *linesSet_, {});
                    for (const DrawRecord& r : records_)
                    for (std::size_t a = 0; a < 3; ++a) {
                        const std::uint32_t count = r.counts[a];
                        if (count == 0) continue;
                        const QuadLinesPush edgesPush{viewProj, glm::vec4(meshRelOf(r), kLineBias), glm::vec4(kWireColor, 1.0f),
                                                      glm::vec4(std::ldexp(1.0f, r.cellLog2), 0.0f, 0.0f, 0.0f),
                                                      r.address[a]};  // mesh-relative
                        c.pushConstants(*quadLinesPipelineLayout_, vk::ShaderStageFlagBits::eVertex, 0,
                                        sizeof(QuadLinesPush), &edgesPush);
                        c.draw(8 * count, 1, 0, 0);
                    }
                    // Every far surface triangle's edges.
                    c.bindPipeline(vk::PipelineBindPoint::eGraphics, *surfaceLinesPipeline_);
                    c.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, *surfaceLinesPipelineLayout_, 0, *linesSet_, {});
                    for (const DrawRecord& r : records_) {
                        if (r.counts[5] == 0) continue;
                        const SurfaceLinesPush edgesPush{viewProj, glm::vec4(meshRelOf(r), kLineBias), glm::vec4(kWireColor, 1.0f),
                                                         glm::vec4(std::ldexp(1.0f, r.cellLog2), static_cast<float>(surface::kHeightStep), 0.0f, 0.0f),
                                                         r.address[4], r.address[5]};
                        c.pushConstants(*surfaceLinesPipelineLayout_, vk::ShaderStageFlagBits::eVertex, 0,
                                        sizeof(SurfaceLinesPush), &edgesPush);
                        c.draw(2 * r.counts[5], 1, 0, 0);
                    }
                }
            },
        });
    }
    // Dev UI last (render/dev-ui): after tonemap, at native resolution.
    graph.addPass(PassDesc{
        .name = "ui",
        .colors = {{.id = swap, .load = vk::AttachmentLoadOp::eLoad}},
        .renderArea = extent,
        .record = [&](vk::CommandBuffer c) { devUi_->record(c); },
    });

    // Readbacks for headless checks: the final image (--capture) and one OIT
    // absorbance texel (--check-absorbance), copied into host buffers that
    // drawFrame reads after this frame's fence.
    if (wantCapture_) {
        wantCapture_ = false;
        frame.captureExtent = extent;
        frame.captureFormat = ctx_.swapchain.format;
        frame.captureBuffer = std::make_unique<HostBuffer>(
            ctx_, static_cast<vk::DeviceSize>(extent.width) * extent.height * 4, vk::BufferUsageFlagBits::eTransferDst);
        graph.addPass(PassDesc{
            .name = "capture",
            .transferSrc = {swap},
            .record = [&](vk::CommandBuffer c) {
                c.copyImageToBuffer(ctx_.swapchain.images[imageIndex], vk::ImageLayout::eTransferSrcOptimal,
                                    frame.captureBuffer->get(),
                                    vk::BufferImageCopy{.imageSubresource = {vk::ImageAspectFlagBits::eColor, 0, 0, 1},
                                                        .imageExtent = {extent.width, extent.height, 1}});
            },
        });
    }
    if (wantProbe_) {
        const glm::ivec2 px = glm::clamp(*wantProbe_, glm::ivec2(0),
                                         glm::ivec2(static_cast<int>(extent.width) - 1, static_cast<int>(extent.height) - 1));
        wantProbe_.reset();
        frame.probeBuffer = std::make_unique<HostBuffer>(ctx_, sizeof(glm::vec4), vk::BufferUsageFlagBits::eTransferDst);
        graph.addPass(PassDesc{
            .name = "probe",
            .transferSrc = {oitB0},
            .record = [&, px](vk::CommandBuffer c) {
                c.copyImageToBuffer(gb.oitB0.image(), vk::ImageLayout::eTransferSrcOptimal, frame.probeBuffer->get(),
                                    vk::BufferImageCopy{.imageSubresource = {vk::ImageAspectFlagBits::eColor, 0, 0, 1},
                                                        .imageOffset = {px.x, px.y, 0},
                                                        .imageExtent = {1, 1, 1}});
            },
        });
    }

    if (*frame.timestamps && graph.passCount() <= kMaxTimedPasses) {
        graph.timePasses(*frame.timestamps);
        for (std::size_t i = 0; i < graph.passCount(); ++i) frame.timedPasses.push_back(graph.passName(i));
    }
    if (*frame.fragments) cmd.resetQueryPool(*frame.fragments, 0, kFragmentQueries);  // outside any pass
    graph.execute(cmd);
}
