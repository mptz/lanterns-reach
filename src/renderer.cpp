// Renderer per frame: the world mesh upload, timestamps, and recording one
// frame through the render graph. Setup is renderer_setup.cpp.
#include "renderer.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <stdexcept>

#include <glm/ext/matrix_transform.hpp>
#include <glm/geometric.hpp>

#include <GLFW/glfw3.h>

#include "block_mesh.h"
#include "render_graph.h"
#include "renderer_internal.h"

using namespace renderer_detail;

glm::mat4 Renderer::viewProjection(const Camera& camera) const {
    const vk::Extent2D extent = ctx_.swapchain.extent;
    const float aspect = static_cast<float>(extent.width) / static_cast<float>(extent.height);
    return Camera::projection(Camera::kFovY, aspect, Camera::kNear, Camera::kFar) * camera.view();
}

bool Renderer::submitMesh(const WorldMesh& mesh, std::uint64_t version) {
    return stageMesh(*staging_, descriptors_, 0, version, mesh);  // one render item until the soak (step d)
}

void Renderer::installMeshes() {
    // Staging first: blocks whose copies have completed, and superseded
    // chains, go back to the pool (one try_lock batch each; kept for next
    // frame if the lock is held); then the pool grows toward what producers
    // asked for, or past its low-water mark, between frames.
    blockRelease_.collect(timeline_.getCounterValue(), submitted_, [this](std::vector<std::uint32_t> chain) {
        returning_.insert(returning_.end(), chain.begin(), chain.end());
    });
    if (!returning_.empty()) staging_->giveBack(returning_, BlockState::Flight);
    if (!superseded_.empty()) staging_->giveBack(superseded_, BlockState::Handed);
    const std::size_t shortfall = staging_->takeShortfall();
    if (shortfall > 0 || staging_->count(BlockState::Free) < kStagingLowWater)
        staging_->grow(std::max(shortfall, kStagingStartBlocks));
    if (const double now = glfwGetTime(); lastSpotCheck_ < 0.0 || now - lastSpotCheck_ >= 1.0) {
        staging_->spotCheck();  // at most once a second (built-in checks)
        lastSpotCheck_ = now;
    }

    // The newest descriptor wins; older ones, and any not newer than what is
    // installed, are superseded and their blocks returned.
    if (!descriptors_.takeAll(taken_)) return;  // the lock is held: next frame
    MeshDescriptor* newest = nullptr;
    for (MeshDescriptor& d : taken_) {
        if (!newest || d.version > newest->version) {
            if (newest) superseded_.insert(superseded_.end(), newest->chain.begin(), newest->chain.end());
            newest = &d;
        } else {
            superseded_.insert(superseded_.end(), d.chain.begin(), d.chain.end());
        }
    }
    if (!newest) return;
    if (newest->version <= installedVersion_) {
        superseded_.insert(superseded_.end(), newest->chain.begin(), newest->chain.end());
        return;
    }
    MeshDescriptor& d = *newest;
    FATAL_UNLESS(d.version > installedVersion_, "mesh install: a descriptor not newer than the installed mesh (invariant/concurrency/mesh-never-older)");
    installedVersion_ = d.version;

    // The new mesh's device-local buffers, one per array in this step; every
    // submission so far may read the current mesh, which is freed once the
    // last of them completes.
    if (mesh_.quads || mesh_.tQuads || mesh_.cQuads) released_.retire(submitted_, std::move(mesh_));
    mesh_ = GpuMesh{.origin = d.origin};
    using U = vk::BufferUsageFlagBits;
    const auto pulled = U::eStorageBuffer | U::eShaderDeviceAddress | U::eTransferDst;
    std::unique_ptr<DeviceBuffer>* targets[3] = {&mesh_.quads, &mesh_.tQuads, &mesh_.cQuads};
    std::uint32_t* counts[3] = {&mesh_.quadCount, &mesh_.tQuadCount, &mesh_.cQuadCount};
    for (int a = 0; a < 3; ++a) {
        *counts[a] = d.counts[static_cast<std::size_t>(a)];
        if (*counts[a] > 0) *targets[a] = std::make_unique<DeviceBuffer>(ctx_, sizeof(std::uint64_t) * *counts[a], pulled);
    }
    for (const std::uint32_t b : d.chain) stagingBuffers_[b]->flush(StagingPool::kBlockBytes);
    if (!placementReported_) {
        for (const auto* t : targets)
            if (*t) {
                std::fprintf(stderr, "[sandbox] meshes in memory type %u\n", (*t)->memoryType());
                placementReported_ = true;
                break;
            }
    }
    staging_->inFlight(d.chain);
    copies_.push_back(std::move(d));

    // The static index buffer covers the largest mesh drawn so far; a
    // bigger one replaces it (the old one stays with the meshes using it).
    const std::uint32_t need = std::max({mesh_.quadCount, mesh_.tQuadCount, mesh_.cQuadCount});
    if (need > quadIndexCapacity_) {
        quadIndexCapacity_ = std::max(need, 2 * quadIndexCapacity_);
        std::vector<std::uint32_t> indices;
        indices.reserve(std::size_t{6} * quadIndexCapacity_);
        for (std::uint32_t q = 0; q < quadIndexCapacity_; ++q)
            for (std::uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) indices.push_back(4 * q + i);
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
        payloads_ = std::make_shared<HostBuffer>(ctx_, sizeof(glm::uvec4) * std::max<std::size_t>(table.size(), 1),
                                                 U::eStorageBuffer | U::eShaderDeviceAddress);
        payloads_->write(table.data(), sizeof(glm::uvec4) * table.size());
    }
    mesh_.quadIndices = quadIndices_;
    mesh_.payloads = payloads_;
}

void Renderer::recordCopies(vk::CommandBuffer cmd) {
    if (copies_.empty()) return;
    // Each descriptor's chain holds its three arrays one after another; each
    // block's share of an array is one copy region.
    for (const MeshDescriptor& d : copies_) {
        const DeviceBuffer* targets[3] = {mesh_.quads.get(), mesh_.tQuads.get(), mesh_.cQuads.get()};
        std::uint64_t at = 0;  // quads into the chain
        for (std::size_t a = 0; a < 3; ++a) {
            const std::uint64_t n = d.counts[a];
            FATAL_UNLESS(n == 0 || (targets[a] && targets[a]->size() == n * sizeof(std::uint64_t)),
                         "mesh copy: an array's quad count doesn't match its buffer (built-in checks)");
            for (std::uint64_t done = 0; done < n;) {
                const std::uint64_t block = at / StagingPool::kQuadsPerBlock, offset = at % StagingPool::kQuadsPerBlock;
                const std::uint64_t k = std::min(n - done, StagingPool::kQuadsPerBlock - offset);
                FATAL_UNLESS(block < d.chain.size(), "mesh copy: past the end of its staging chain (built-in checks)");
                const vk::BufferCopy region{.srcOffset = offset * sizeof(std::uint64_t), .dstOffset = done * sizeof(std::uint64_t),
                                            .size = k * sizeof(std::uint64_t)};
                cmd.copyBuffer(stagingBuffers_[d.chain[static_cast<std::size_t>(block)]]->get(), targets[a]->get(), region);
                done += k;
                at += k;
            }
        }
    }
    // The copies before any shader reads the quads, this frame.
    const vk::MemoryBarrier2 barrier{.srcStageMask = vk::PipelineStageFlagBits2::eCopy,
                                     .srcAccessMask = vk::AccessFlagBits2::eTransferWrite,
                                     .dstStageMask = vk::PipelineStageFlagBits2::eVertexShader,
                                     .dstAccessMask = vk::AccessFlagBits2::eShaderStorageRead};
    cmd.pipelineBarrier2(vk::DependencyInfo{.memoryBarrierCount = 1, .pMemoryBarriers = &barrier});
}

void Renderer::waitTimeline(std::uint64_t value) {
    if (value == 0) return;  // nothing submitted from this slot yet
    const VkSemaphore sem = *timeline_;
    const VkSemaphoreWaitInfo info{.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, .semaphoreCount = 1,
                                   .pSemaphores = &sem, .pValues = &value};
    const VkResult r = vkWaitSemaphores(*ctx_.device, &info, kWaitTimeoutNs);
    if (r == VK_SUCCESS) return;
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

void Renderer::readTimestamps(Frame& f) {
    if (f.timedPasses.empty()) return;
    const auto n = static_cast<std::uint32_t>(f.timedPasses.size());
    // The frame's fence has signalled, so every query is available.
    const auto [result, ticks] = f.timestamps.getResults<std::uint64_t>(
        0, 2 * n, 2 * n * sizeof(std::uint64_t), sizeof(std::uint64_t),
        vk::QueryResultFlagBits::e64 | vk::QueryResultFlagBits::eWait);
    if (result == vk::Result::eSuccess) {
        const std::uint64_t mask = ctx_.timestampBits >= 64 ? ~0ull : (1ull << ctx_.timestampBits) - 1;
        gpuTimes_.clear();
        for (std::uint32_t i = 0; i < n; ++i) {
            const std::uint64_t dt = (ticks[2 * i + 1] - ticks[2 * i]) & mask;
            gpuTimes_.push_back({f.timedPasses[i], static_cast<double>(dt) * ctx_.timestampPeriod * 1e-6});
        }
    }
    f.timedPasses.clear();
}

void Renderer::drawFrame(const Camera& camera, const FrameOptions& options, const std::vector<PointLight>& lights,
                         const std::vector<DebugLine>& debugLines, const std::vector<GhostCell>& ghosts) {
    devUi_->endFrame();  // even if this frame is skipped below

    Frame& f = frames_[frameIndex_];
    waitTimeline(f.value);  // this slot's previous frame has completed
    readTimestamps(f);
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
    if (f.probeBuffer) {
        glm::vec4 texel;
        f.probeBuffer->read(&texel, sizeof texel);
        probe_ = texel;
        f.probeBuffer.reset();
    }
    // Free what no submission can still read: one read of the counter a frame.
    released_.collect(timeline_.getCounterValue(), submitted_);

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

    installMeshes();  // after a successful acquire, so what it installs is recorded this frame
    f.pool.reset();
    vk::CommandBuffer cmd = *f.cmd;
    cmd.begin(vk::CommandBufferBeginInfo{.flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
    recordCopies(cmd);
    record(f, imageIndex, camera, options, lights, debugLines, ghosts);
    cmd.end();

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
    ctx_.queue.submit2(vk::SubmitInfo2{
        .waitSemaphoreInfoCount = 1, .pWaitSemaphoreInfos = &wait,
        .commandBufferInfoCount = 1, .pCommandBufferInfos = &cmdInfo,
        .signalSemaphoreInfoCount = 2, .pSignalSemaphoreInfos = signals});
    submitted_ = value;
    f.value = value;
    // This frame's copies read their staging chains: the blocks return once it completes.
    for (MeshDescriptor& d : copies_) blockRelease_.retire(value, std::move(d.chain));
    copies_.clear();

    const VkSemaphore renderDone = *renderFinished_[imageIndex];
    const VkSwapchainKHR swap = *ctx_.swapchain.handle;
    const VkPresentInfoKHR pi{.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
                              .waitSemaphoreCount = 1, .pWaitSemaphores = &renderDone,
                              .swapchainCount = 1, .pSwapchains = &swap, .pImageIndices = &imageIndex};
    const VkResult pres = vkQueuePresentKHR(*ctx_.queue, &pi);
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
    const glm::vec3 meshRel = rebase(mesh_.origin, camera.position).v;
    // Mesh origins lie on the lattice; the fragment shader hashes variant
    // cells and edges from this cell plus the mesh-relative position (32-bit
    // wrap, as on the CPU, block_mesh.cpp resolvePositional).
    const CellPos originCell = cellContaining(mesh_.origin);
    const GBufferPush meshPush{viewProj * glm::translate(glm::mat4(1.0f), meshRel),
                               glm::ivec4(static_cast<int>(originCell.x), static_cast<int>(originCell.y),
                                          static_cast<int>(originCell.z), (options.view == DebugView::Variant ? 1 : 0) | (options.variants ? 0 : 2))};
    const bool hasMesh = mesh_.quadCount > 0 || mesh_.cQuadCount > 0;
    const bool drawEdges = options.wireframe && (hasMesh || mesh_.tQuadCount > 0);
    const std::uint64_t payloadsAddress = mesh_.payloads ? mesh_.payloads->address() : 0;
    GBufferPush meshPushPulled = meshPush;
    meshPushPulled.quads = mesh_.quads ? mesh_.quads->address() : 0;
    meshPushPulled.payloads = payloadsAddress;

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
        if (options.lighting && ls.gizmos) {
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
                                 static_cast<std::uint32_t>(gpuLights.size())};
    const PresentPush presentPush{static_cast<std::int32_t>(options.view),
                                  Camera::kNear,
                                  Camera::kFar,
                                  kDepthVisRange,
                                  std::exp2(ls.exposureEv),
                                  options.lighting && ls.heatmap ? 1 : 0,
                                  static_cast<float>(kMaxPointLights),
                                  options.oit.view};
    const OitSettings& oit = options.oit;
    const TranslucentPush translucentPush{viewProj,  // the vertex shader adds meshRel itself
                                          glm::vec4(meshRel, ls.ambient), meshPush.originCell,
                                          mesh_.tQuads ? mesh_.tQuads->address() : 0, payloadsAddress};
    const TranslucentFrame translucentFrame{glm::vec4(-kLightDir, oit.momentBias),
                                            glm::vec4(glm::vec3(kPi * ls.sun), oit.overestimation),
                                            glm::vec4(Camera::kNear, Camera::kFar, static_cast<float>(gpuLights.size()),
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
    TranslucentPush ghostPush = translucentPush;
    ghostPush.meshRel = glm::vec4(rebase(ghostOrigin, camera.position).v, ls.ambient);
    ghostPush.quads = 0;
    const bool hasTranslucent = mesh_.tQuadCount > 0 || ghostIndexCount > 0;
    const LinesPush linesPush{viewProj, glm::vec4(0.0f, 0.0f, 0.0f, kLineBias)};  // already camera-relative
    QuadLinesPush edgesPush{viewProj, glm::vec4(meshRel, kLineBias), glm::vec4(kWireColor, 1.0f)};  // mesh-relative

    // Swapchain contents are discarded every frame; the acquire semaphore
    // wait is at COLOR_ATTACHMENT_OUTPUT, so the first barrier chains off it.
    ImageState& swapState = swapchainStates_[imageIndex];
    swapState = {vk::PipelineStageFlagBits2::eColorAttachmentOutput, vk::AccessFlagBits2::eNone,
                 vk::ImageLayout::eUndefined};

    RenderGraph graph;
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

    graph.addPass(PassDesc{
        .name = "gbuffer",
        .colors = {{.id = gb0, .clear = vk::ClearColorValue{0.0f, 0.0f, 0.0f, 0.0f}},
                   {.id = gb1, .clear = vk::ClearColorValue{0.5f, 0.5f, 0.0f, 0.0f}},
                   {.id = gb2, .clear = vk::ClearColorValue{0.0f, 0.0f, 0.0f, 0.0f}},
                   {.id = gb3, .clear = vk::ClearColorValue{std::array<std::uint32_t, 4>{0, 0, 0, 0}}}},
        .depth = DepthAttachment{.id = depth, .clearDepth = 1.0f},
        .renderArea = extent,
        .sampled = {textures},
        .record = [&](vk::CommandBuffer c) {
            c.bindPipeline(vk::PipelineBindPoint::eGraphics, *gbufferPipeline_);
            if (!hasMesh) return;
            c.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, *gbufferPipelineLayout_, 0, *gbufferSet_, {});
            c.bindIndexBuffer(mesh_.quadIndices->get(), 0, vk::IndexType::eUint32);
            const auto stages = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment;
            if (mesh_.quadCount > 0) {  // one draw for the whole world's opaque faces
                c.pushConstants(*gbufferPipelineLayout_, stages, 0, sizeof(GBufferPush), &meshPushPulled);
                c.drawIndexed(6 * mesh_.quadCount, 1, 0, 0, 0);
            }
            if (mesh_.cQuadCount > 0) {  // and one for its cutout faces, alpha-tested
                GBufferPush cutoutPush = meshPushPulled;
                cutoutPush.quads = mesh_.cQuads->address();
                c.bindPipeline(vk::PipelineBindPoint::eGraphics, *cutoutPipeline_);
                c.pushConstants(*gbufferPipelineLayout_, stages, 0, sizeof(GBufferPush), &cutoutPush);
                c.drawIndexed(6 * mesh_.cQuadCount, 1, 0, 0, 0);
            }
        },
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
        if (mesh_.tQuadCount > 0) {
            c.bindPipeline(vk::PipelineBindPoint::eGraphics, world);
            c.bindIndexBuffer(mesh_.quadIndices->get(), 0, vk::IndexType::eUint32);
            c.pushConstants(layout, stages, 0, sizeof(TranslucentPush), &translucentPush);
            c.drawIndexed(6 * mesh_.tQuadCount, 1, 0, 0, 0);
        }
        if (ghostIndexCount > 0) {
            c.bindPipeline(vk::PipelineBindPoint::eGraphics, ghost);
            c.bindVertexBuffers(0, frame.ghostVertices->get(), vk::DeviceSize{0});
            c.bindIndexBuffer(frame.ghostIndices->get(), 0, vk::IndexType::eUint32);
            c.pushConstants(layout, stages, 0, sizeof(TranslucentPush), &ghostPush);
            c.drawIndexed(ghostIndexCount, 1, 0, 0, 0);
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
    graph.addPass(PassDesc{
        .name = "present",
        .colors = {{.id = swap, .load = vk::AttachmentLoadOp::eDontCare}},
        .renderArea = extent,
        .sampled = {hdr, gb0, gb1, depth, gb3, gb2, oitB0, oitMoments, oitAccum},
        .record = [&](vk::CommandBuffer c) {
            c.bindPipeline(vk::PipelineBindPoint::eGraphics, *presentPipeline_);
            c.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, *presentPipelineLayout_, 0, *presentSet_, {});
            c.pushConstants(*presentPipelineLayout_, vk::ShaderStageFlagBits::eFragment, 0, sizeof(presentPush),
                            &presentPush);
            c.draw(3, 1, 0, 0);
        },
    });
    if (!lines.empty() || drawEdges) {
        // Caller lines (F4/F6/F10) + F5 light gizmos + the F3 face outlines,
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
                    for (const auto& [buffer, count] : {std::pair{mesh_.quads.get(), mesh_.quadCount},
                                                        std::pair{mesh_.tQuads.get(), mesh_.tQuadCount},
                                                        std::pair{mesh_.cQuads.get(), mesh_.cQuadCount}}) {
                        if (count == 0) continue;
                        edgesPush.quads = buffer->address();
                        c.pushConstants(*quadLinesPipelineLayout_, vk::ShaderStageFlagBits::eVertex, 0,
                                        sizeof(QuadLinesPush), &edgesPush);
                        c.draw(8 * count, 1, 0, 0);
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
    graph.execute(cmd);
}
