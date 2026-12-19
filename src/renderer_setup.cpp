// Renderer setup: shaders, descriptor layouts and pools, pipelines, the
// material table, per-frame resources and the swapchain-sized targets. The
// per-frame work is renderer.cpp.
#include "renderer.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <span>
#include <string>

#include "alloc_count.h"
#include "block_mesh.h"
#include "log.h"
#include "render_graph.h"
#include "renderer_internal.h"

namespace {

using namespace renderer_detail;

// SPIR-V compiled at build time (glslc -mfmt=num).
const std::uint32_t kDrawListComp[] = {
#include "draw_list.comp.spv.inc"
};
const std::uint32_t kHiZComp[] = {
#include "hiz.comp.spv.inc"
};
const std::uint32_t kOcclusionComp[] = {
#include "occlusion.comp.spv.inc"
};
const std::uint32_t kGBufferVert[] = {
#include "gbuffer.vert.spv.inc"
};
const std::uint32_t kGBufferFrag[] = {
#include "gbuffer.frag.spv.inc"
};
const std::uint32_t kGBufferCutoutFrag[] = {
#include "gbuffer_cutout.frag.spv.inc"
};
const std::uint32_t kFullscreenVert[] = {
#include "fullscreen.vert.spv.inc"
};
const std::uint32_t kLightingFrag[] = {
#include "lighting.frag.spv.inc"
};
const std::uint32_t kPresentFrag[] = {
#include "present.frag.spv.inc"
};
const std::uint32_t kBlurDownFrag[] = {
#include "blur_down.frag.spv.inc"
};
const std::uint32_t kBlurUpFrag[] = {
#include "blur_up.frag.spv.inc"
};
const std::uint32_t kLinesVert[] = {
#include "lines.vert.spv.inc"
};
const std::uint32_t kLinesFrag[] = {
#include "lines.frag.spv.inc"
};
const std::uint32_t kTranslucentVert[] = {
#include "translucent.vert.spv.inc"
};
const std::uint32_t kGhostVert[] = {
#include "ghost.vert.spv.inc"
};
const std::uint32_t kQuadLinesVert[] = {
#include "quad_lines.vert.spv.inc"
};
const std::uint32_t kSurfaceVert[] = {
#include "surface.vert.spv.inc"
};
const std::uint32_t kSurfaceFrag[] = {
#include "surface.frag.spv.inc"
};
const std::uint32_t kSurfaceLinesVert[] = {
#include "surface_lines.vert.spv.inc"
};
const std::uint32_t kAbsorbanceFrag[] = {
#include "absorbance.frag.spv.inc"
};
const std::uint32_t kTranslucentFrag[] = {
#include "translucent.frag.spv.inc"
};


vk::raii::ShaderModule makeShader(const vk::raii::Device& device, std::span<const std::uint32_t> code) {
    return vk::raii::ShaderModule(device, vk::ShaderModuleCreateInfo{
        .codeSize = code.size_bytes(), .pCode = code.data()});
}

using Bindings = std::vector<vk::DescriptorSetLayoutBinding>;

// Fragment-stage bindings 0, 1, … of the given types.
Bindings fragmentBindings(std::initializer_list<vk::DescriptorType> types) {
    Bindings b;
    for (vk::DescriptorType t : types)
        b.push_back({.binding = static_cast<std::uint32_t>(b.size()), .descriptorType = t, .descriptorCount = 1,
                     .stageFlags = vk::ShaderStageFlagBits::eFragment});
    return b;
}

Bindings samplerBindings(std::uint32_t count) {
    Bindings b;
    for (std::uint32_t i = 0; i < count; ++i)
        b.push_back({.binding = i, .descriptorType = vk::DescriptorType::eCombinedImageSampler, .descriptorCount = 1,
                     .stageFlags = vk::ShaderStageFlagBits::eFragment});
    return b;
}

vk::raii::DescriptorSetLayout makeSetLayout(const vk::raii::Device& device, const Bindings& bindings) {
    return vk::raii::DescriptorSetLayout(device, vk::DescriptorSetLayoutCreateInfo{}.setBindings(bindings));
}

// A descriptor pool sized from the layouts it will serve: every set to be
// allocated, with its bindings. One source, so a new binding can't outgrow
// the pool (drivers enforce pool sizes; lavapipe doesn't — REVIEW Q10).
vk::raii::DescriptorPool makePool(const vk::raii::Device& device,
                                  std::initializer_list<std::pair<const Bindings*, std::uint32_t>> sets) {
    std::map<vk::DescriptorType, std::uint32_t> counts;
    std::uint32_t maxSets = 0;
    for (const auto& [bindings, n] : sets) {
        maxSets += n;
        for (const vk::DescriptorSetLayoutBinding& b : *bindings) counts[b.descriptorType] += b.descriptorCount * n;
    }
    std::vector<vk::DescriptorPoolSize> sizes;
    for (const auto& [type, count] : counts) sizes.push_back({.type = type, .descriptorCount = count});
    return vk::raii::DescriptorPool(device, vk::DescriptorPoolCreateInfo{
        .flags = vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet, .maxSets = maxSets}.setPoolSizes(sizes));
}

template <typename Push>
vk::raii::PipelineLayout makePipelineLayout(const vk::raii::Device& device,
                                            std::initializer_list<vk::DescriptorSetLayout> sets,
                                            vk::ShaderStageFlags pushStages) {
    const vk::PushConstantRange range{.stageFlags = pushStages, .offset = 0, .size = sizeof(Push)};
    return vk::raii::PipelineLayout(device, vk::PipelineLayoutCreateInfo{
        .setLayoutCount = static_cast<std::uint32_t>(sets.size()), .pSetLayouts = sets.begin(),
        .pushConstantRangeCount = 1, .pPushConstantRanges = &range});
}

enum class Geometry {
    Fullscreen,  // fullscreen triangle, no vertex buffer
    Mesh,        // mesh triangles pulled from packed quads, no vertex input; back-face culled unless the desc says
    Ghost,       // preview ghost triangles (MeshVertex); cull per desc
    Lines,       // debug lines: position, color; line list
    QuadLines,   // wireframe outlines pulled from packed quads, no vertex input; line list
};

// The stencil, with the G-buffer's depth (octree step 6a): the 3D writes 1
// where it draws; the 2D draws only where it is still 0.
enum class Stencil : std::uint8_t { None, Write, Clear };

struct PipelineDesc {
    std::span<const std::uint32_t> vert, frag;
    vk::PipelineLayout layout;
    std::vector<vk::Format> colorFormats;
    vk::Format depthFormat = vk::Format::eUndefined;
    Geometry geometry = Geometry::Fullscreen;
    bool additive = false;  // blend ONE + ONE onto every attachment (OIT accumulation)
    std::optional<vk::CullModeFlags> cull;  // default: back for Mesh, none otherwise
    Stencil stencil = Stencil::None;
    // The per-item attribute locations the vertex shader reads (Mesh): one bit
    // a location, as itemLocations(). An attribute it doesn't read is left out
    // (the validation layer warns of one declared and not consumed).
    std::uint32_t itemLocations = 0;
};

constexpr std::uint32_t itemLocations(std::initializer_list<std::uint32_t> locations) {
    std::uint32_t mask = 0;
    for (std::uint32_t l : locations) mask |= 1u << l;
    return mask;
}
// Each vertex shader's item attributes: the cell and fraction (8, 9), then its
// quad addresses (gbuffer.vert 12 and 13, translucent.vert 10) or the surface
// appearances (surface.vert 11).
constexpr std::uint32_t kGBufferItemLocations = itemLocations({8, 9, 12, 13});
constexpr std::uint32_t kSurfaceItemLocations = itemLocations({8, 9, 11});
constexpr std::uint32_t kTranslucentItemLocations = itemLocations({8, 9, 10});

bool hasStencil(vk::Format f) {
    return f == vk::Format::eD32SfloatS8Uint || f == vk::Format::eD24UnormS8Uint || f == vk::Format::eD16UnormS8Uint;
}

vk::raii::Pipeline makePipeline(const vk::raii::Device& device, const PipelineDesc& d) {
    const vk::raii::ShaderModule vs = makeShader(device, d.vert);
    const vk::raii::ShaderModule fs = makeShader(device, d.frag);
    const vk::PipelineShaderStageCreateInfo stages[] = {
        {.stage = vk::ShaderStageFlagBits::eVertex, .module = *vs, .pName = "main"},
        {.stage = vk::ShaderStageFlagBits::eFragment, .module = *fs, .pName = "main"},
    };

    using F = vk::Format;
    const vk::VertexInputBindingDescription meshBinding{
        .binding = 0, .stride = sizeof(MeshVertex), .inputRate = vk::VertexInputRate::eVertex};
    const vk::VertexInputAttributeDescription meshAttrs[] = {
        {.location = 0, .binding = 0, .format = F::eR32G32B32Sfloat, .offset = offsetof(MeshVertex, pos)},
        {.location = 1, .binding = 0, .format = F::eR32G32B32Sfloat, .offset = offsetof(MeshVertex, normal)},
        {.location = 2, .binding = 0, .format = F::eR32Uint, .offset = offsetof(MeshVertex, layer)},
        {.location = 3, .binding = 0, .format = F::eR32Uint, .offset = offsetof(MeshVertex, material)},
        {.location = 4, .binding = 0, .format = F::eR32Uint, .offset = offsetof(MeshVertex, texInfo)},
    };
    const vk::VertexInputBindingDescription lineBinding{
        .binding = 0, .stride = sizeof(LineVertex), .inputRate = vk::VertexInputRate::eVertex};
    const vk::VertexInputAttributeDescription lineAttrs[] = {
        {.location = 0, .binding = 0, .format = vk::Format::eR32G32B32Sfloat, .offset = offsetof(LineVertex, pos)},
        {.location = 1, .binding = 0, .format = vk::Format::eR32G32B32Sfloat, .offset = offsetof(LineVertex, color)},
    };
    // The draw items as per-instance attributes (v0.2.16 c1): each indirect
    // command's firstInstance selects its item, fetched by the vertex
    // fetch, not loaded by the shader.
    const vk::VertexInputBindingDescription itemBinding{
        .binding = 0, .stride = sizeof(GpuItem), .inputRate = vk::VertexInputRate::eInstance};
    const vk::VertexInputAttributeDescription itemAttrs[] = {
        {.location = 8, .binding = 0, .format = F::eR32G32B32A32Sint, .offset = offsetof(GpuItem, cell)},
        {.location = 9, .binding = 0, .format = F::eR32G32B32A32Sfloat, .offset = offsetof(GpuItem, frac)},
        {.location = 10, .binding = 0, .format = F::eR32G32Uint, .offset = offsetof(GpuItem, address) + 1 * 8},  // translucent quads
        {.location = 11, .binding = 0, .format = F::eR32G32Uint, .offset = offsetof(GpuItem, address) + 3 * 8},  // surface appearances
        {.location = 12, .binding = 0, .format = F::eR32G32Uint, .offset = offsetof(GpuItem, address) + 0 * 8},  // opaque quads
        {.location = 13, .binding = 0, .format = F::eR32G32Uint, .offset = offsetof(GpuItem, address) + 2 * 8},  // cutout quads
    };
    vk::PipelineVertexInputStateCreateInfo vertexInput{};
    std::vector<vk::VertexInputAttributeDescription> usedItemAttrs;
    if (d.geometry == Geometry::Mesh) {
        for (const vk::VertexInputAttributeDescription& a : itemAttrs)
            if ((d.itemLocations >> a.location & 1u) != 0) usedItemAttrs.push_back(a);
        vertexInput.setVertexBindingDescriptions(itemBinding);
        vertexInput.setVertexAttributeDescriptions(usedItemAttrs);
    } else if (d.geometry == Geometry::Ghost) {
        vertexInput.setVertexBindingDescriptions(meshBinding);
        vertexInput.setVertexAttributeDescriptions(meshAttrs);
    } else if (d.geometry == Geometry::Lines) {
        vertexInput.setVertexBindingDescriptions(lineBinding);
        vertexInput.setVertexAttributeDescriptions(lineAttrs);
    }
    const vk::PipelineInputAssemblyStateCreateInfo inputAssembly{
        .topology = d.geometry == Geometry::Lines || d.geometry == Geometry::QuadLines ? vk::PrimitiveTopology::eLineList
                                                  : vk::PrimitiveTopology::eTriangleList};
    const vk::PipelineViewportStateCreateInfo viewport{.viewportCount = 1, .scissorCount = 1};

    // The world→view basis change is a proper rotation (both frames are
    // right-handed) and the projection keeps view +y = clip +y (down), so
    // outward-CCW world triangles stay CCW in Vulkan framebuffer space. Block
    // rotations are proper too (no mirrors), so they never flip winding.
    const vk::PipelineRasterizationStateCreateInfo raster{
        .polygonMode = vk::PolygonMode::eFill,
        .cullMode = d.cull ? *d.cull
                           : (d.geometry == Geometry::Mesh ? vk::CullModeFlagBits::eBack : vk::CullModeFlagBits::eNone),
        .frontFace = vk::FrontFace::eCounterClockwise,
        .lineWidth = 1.0f,
    };
    const vk::PipelineMultisampleStateCreateInfo multisample{.rasterizationSamples = vk::SampleCountFlagBits::e1};
    const bool hasDepth = d.depthFormat != vk::Format::eUndefined;
    using SO = vk::StencilOp;
    const vk::StencilOpState write{.failOp = SO::eKeep, .passOp = SO::eReplace, .depthFailOp = SO::eKeep,
                                   .compareOp = vk::CompareOp::eAlways, .compareMask = 1, .writeMask = 1, .reference = 1};
    const vk::StencilOpState clear{.failOp = SO::eKeep, .passOp = SO::eKeep, .depthFailOp = SO::eKeep,
                                   .compareOp = vk::CompareOp::eEqual, .compareMask = 1, .writeMask = 0, .reference = 0};
    const vk::StencilOpState stencil = d.stencil == Stencil::Write ? write : clear;
    const vk::PipelineDepthStencilStateCreateInfo depth{
        .depthTestEnable = hasDepth,
        .depthWriteEnable = hasDepth,
        .depthCompareOp = vk::CompareOp::eGreater,  // reverse-Z (camera.h)
        .stencilTestEnable = d.stencil != Stencil::None,
        .front = stencil,
        .back = stencil,
    };
    using B = vk::BlendFactor;
    const std::vector<vk::PipelineColorBlendAttachmentState> blend(
        d.colorFormats.size(),
        vk::PipelineColorBlendAttachmentState{
            .blendEnable = d.additive,
            .srcColorBlendFactor = B::eOne, .dstColorBlendFactor = B::eOne, .colorBlendOp = vk::BlendOp::eAdd,
            .srcAlphaBlendFactor = B::eOne, .dstAlphaBlendFactor = B::eOne, .alphaBlendOp = vk::BlendOp::eAdd,
            .colorWriteMask = vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG |
                              vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA});
    const auto colorBlend = vk::PipelineColorBlendStateCreateInfo{}.setAttachments(blend);
    const vk::DynamicState dynStates[] = {vk::DynamicState::eViewport, vk::DynamicState::eScissor};
    const auto dynamic = vk::PipelineDynamicStateCreateInfo{}.setDynamicStates(dynStates);

    // Dynamic rendering: attachment formats instead of a VkRenderPass.
    const auto rendering = vk::PipelineRenderingCreateInfo{}
                               .setColorAttachmentFormats(d.colorFormats)
                               .setDepthAttachmentFormat(d.depthFormat)
                               .setStencilAttachmentFormat(hasStencil(d.depthFormat) ? d.depthFormat : vk::Format::eUndefined);

    const vk::GraphicsPipelineCreateInfo info{
        .pNext = &rendering,
        .stageCount = 2,
        .pStages = stages,
        .pVertexInputState = &vertexInput,
        .pInputAssemblyState = &inputAssembly,
        .pViewportState = &viewport,
        .pRasterizationState = &raster,
        .pMultisampleState = &multisample,
        .pDepthStencilState = &depth,
        .pColorBlendState = &colorBlend,
        .pDynamicState = &dynamic,
        .layout = d.layout,
    };
    return vk::raii::Pipeline(device, nullptr, info);
}


// Material table: index 0 is "no material" (GB3 clear value); block type t
// is at BlockRegistry::materialId(t); then type t's GHOST material at
// 1 + types + t (shading-model bit 0 in pbr.w). Per-face texture choice is
// the appearance payloads' and the shaders' (block_texture.glsl), so the
// table holds only per-material constants.
std::vector<GpuMaterial> buildMaterials(const BlockRegistry& registry) {
    const std::size_t types = registry.defs().size();
    std::vector<GpuMaterial> table(1 + 2 * types, GpuMaterial{});
    for (std::size_t t = 0; t < types; ++t) {
        GpuMaterial& ghost = table[1 + types + t];
        ghost.pbr = {0.5f, 0.0f, 0.5f, 1.0f};
        ghost.absorption = glm::vec4(glm::vec3(kGhostSigma), 0.0f);
        ghost.translucentEmission = glm::vec4(glm::vec3(kGhostEmission), 0.0f);
    }
    for (std::size_t t = 0; t < registry.defs().size(); ++t) {
        const BlockDef& def = registry.defs()[t];
        GpuMaterial& m = table[BlockRegistry::materialId(static_cast<BlockTypeId>(t))];
        // The shading-model bits (pbr.w, read as an integer): bit 0 the preview
        // ghost (the ghost materials above), bit 1 a visibility probe.
        m.pbr = {def.material.roughness, def.material.metallic, def.material.reflectance, def.material.probe ? 2.0f : 0.0f};
        m.emissive = glm::vec4(def.material.emissive, 0.0f);
        if (def.translucency) {
            m.absorption = glm::vec4(def.translucency->absorption, 0.0f);
            m.translucentEmission = glm::vec4(def.translucency->emission, 0.0f);
        }
    }
    // GB3's bit 15 is a flag, so a material id has 15 bits (gbuffer.h).
    FATAL_UNLESS(table.size() <= 0x8000, "more materials than GB3's 15 bits hold");
    return table;
}

}  // namespace

const char* debugViewName(DebugView v) {
    switch (v) {
        case DebugView::Lit: return "lit";
        case DebugView::Albedo: return "albedo";
        case DebugView::Normal: return "normal";
        case DebugView::Depth: return "depth";
        case DebugView::RoughMetal: return "roughness/metallic";
        case DebugView::Material: return "material id";
        case DebugView::Variant: return "texture variant";
    }
    return "?";
}

Renderer::Renderer(VkContext& ctx, const BlockRegistry& registry)
    : ctx_(ctx),
      registry_(registry),
      materials_(ctx, sizeof(GpuMaterial) * (2 * registry.defs().size() + 1), vk::BufferUsageFlagBits::eStorageBuffer),
      textures_(ctx, registry.layers()) {
    GBuffer::checkFormats(ctx_);
    gpuProfiler_ = ctx_.createGpuProfiler();  // null without BEACON_PROFILING
    telemetry::Registry& reg = telemetry::registry();
    metrics_.installs = reg.counter("mesh.upload.installs", "count");
    metrics_.overBudget = reg.counter("mesh.upload.over_budget_frames", "frames");
    metrics_.fragmentationRefusals = reg.counter("pool.fragmentation_refusals", "count");
    metrics_.latency = reg.histogram("mesh.upload.latency_frames", "frames", 1u << 12, 16);
    metrics_.latencyFit = reg.histogram("mesh.upload.latency_fit_frames", "frames", 1u << 12, 16);
    metrics_.uploadBytes = reg.histogram("mesh.upload.bytes", "bytes", 1ull << 32, 16);
    metrics_.waiting = reg.histogram("mesh.upload.waiting", "count", 1u << 16, 16);
    metrics_.stagingInUse = reg.histogram("mesh.staging.in_use_blocks", "blocks", 1u << 16, 16);
    metrics_.waitUs = reg.histogram("render.wait_us", "us", telemetry::kMicrosecondsMax, 16);
    metrics_.installUs = reg.histogram("render.install_us", "us", telemetry::kMicrosecondsMax, 16);
    metrics_.recordsDrawn = reg.gauge("render.records_drawn", "items");
    metrics_.recordsCulled = reg.gauge("render.records_culled", "items");
    metrics_.occludedItems = reg.gauge("render.occluded.items", "items");
    metrics_.occludedQuads = reg.gauge("render.occluded.quads", "quads");
    metrics_.occludedSurfaceTriangles = reg.gauge("render.occluded.surface_triangles", "triangles");
    metrics_.itemsSecondPass = reg.gauge("render.drawn.items_second_pass", "items");
    metrics_.items3D = reg.gauge("render.drawn.items_3d", "items");
    metrics_.quads3D = reg.gauge("render.drawn.quads_3d", "quads");
    metrics_.itemsOther = reg.gauge("render.drawn.items_other", "items");
    metrics_.quadsOther = reg.gauge("render.drawn.quads_other", "quads");
    metrics_.itemsSurface = reg.gauge("render.drawn.items_surface", "items");
    metrics_.surfaceTriangles = reg.gauge("render.drawn.surface_triangles", "triangles");
    metrics_.surfaceVertices = reg.gauge("render.drawn.surface_vertices", "vertices");
    metrics_.seenRecent = reg.gauge("render.seen.recent", "items");
    metrics_.seenNew = reg.histogram("render.seen.new", "items", 1ull << 14, 4);
    // The GPU's passes, together and in the frame's order (owner,
    // 2026-12-09), the haze's blur passes as one, then their sum; a pass not
    // listed (a capture's, a probe's) is added after them when first seen.
    for (const char* pass : {"draws", "gbuffer", "hiz", "occlusion", "gbuffer2", "lighting", "absorbance", "translucent", "blur", "present", "lines", "ui"}) {
        const telemetry::HistogramId id =
            reg.histogram(("render.gpu." + std::string(pass) + "_us").c_str(), "us", telemetry::kMicrosecondsMax, 16);
        if (std::string(pass) == "blur") metrics_.gpuBlur = id;
        else gpuPassMetrics_.emplace_back(pass, id);
    }
    metrics_.gpuTotal = reg.histogram("render.gpu.all_passes_us", "us", telemetry::kMicrosecondsMax, 16);
    metrics_.staging = {reg.gauge("mesh.staging.free_blocks", "blocks"), reg.gauge("mesh.staging.filling_blocks", "blocks"),
                        reg.gauge("mesh.staging.handed_blocks", "blocks"), reg.gauge("mesh.staging.in_flight_blocks", "blocks")};
    // Host writes before the first submit need no barrier (submission makes
    // them visible to the device).
    const std::vector<GpuMaterial> materials = buildMaterials(registry);
    materials_.write(materials.data(), sizeof(GpuMaterial) * materials.size());

    const vk::raii::Device& dev = ctx_.device;
    targetSampler_ = vk::raii::Sampler(dev, vk::SamplerCreateInfo{
        .magFilter = vk::Filter::eNearest,
        .minFilter = vk::Filter::eNearest,
        .mipmapMode = vk::SamplerMipmapMode::eNearest,
        .addressModeU = vk::SamplerAddressMode::eClampToEdge,
        .addressModeV = vk::SamplerAddressMode::eClampToEdge,
        .addressModeW = vk::SamplerAddressMode::eClampToEdge,
        .maxLod = 0.0f,
    });
    linearSampler_ = vk::raii::Sampler(dev, vk::SamplerCreateInfo{
        .magFilter = vk::Filter::eLinear,
        .minFilter = vk::Filter::eLinear,
        .mipmapMode = vk::SamplerMipmapMode::eNearest,
        .addressModeU = vk::SamplerAddressMode::eClampToEdge,
        .addressModeV = vk::SamplerAddressMode::eClampToEdge,
        .addressModeW = vk::SamplerAddressMode::eClampToEdge,
        .maxLod = 0.0f,
    });

    // Descriptors: G-buffer = texture array + material table; lighting = the G-buffer, depth and the material table
    // (set 0) + the frame's lights (set 1); present = HDR, the G-buffer, depth and the OIT images; lines = depth.
    using T = vk::DescriptorType;
    using S = vk::ShaderStageFlagBits;
    Bindings gbufferB = fragmentBindings({T::eCombinedImageSampler, T::eStorageBuffer});
    gbufferB[0].stageFlags |= vk::ShaderStageFlagBits::eVertex;  // far surfaces' colours (surface.vert)
    // Lighting: GB0, GB1, GB2, depth, GB3 (material id) + the material table
    // (emission), set 0; the frame's lights, set 1.
    const Bindings lightingB = fragmentBindings({T::eCombinedImageSampler, T::eCombinedImageSampler,
                                                 T::eCombinedImageSampler, T::eCombinedImageSampler,
                                                 T::eCombinedImageSampler, T::eStorageBuffer});
    const Bindings presentB = samplerBindings(10);  // + OIT absorbance, moments, radiance, the haze's blur
    const Bindings blurB = samplerBindings(1);
    const Bindings linesB = samplerBindings(1);
    // The frame's lights (lighting and shading passes) and the translucency
    // passes' frame constants (both translucency passes, which include them
    // in their vertex shaders too).
    const Bindings lightsB = {
        {.binding = 0, .descriptorType = T::eStorageBuffer, .descriptorCount = 1, .stageFlags = S::eFragment},
        {.binding = 1, .descriptorType = T::eUniformBuffer, .descriptorCount = 1, .stageFlags = S::eVertex | S::eFragment},
        {.binding = 2, .descriptorType = T::eStorageBuffer, .descriptorCount = 1, .stageFlags = S::eFragment},  // the seen samples
    };
    // OIT: absorbance = depth + materials (+ block textures at binding 4, as
    // in the shading pass: frame coverage); shading = depth, B0, moments +
    // materials + block textures (frames, ghosts).
    const Bindings absorbanceB = {
        {.binding = 0, .descriptorType = T::eCombinedImageSampler, .descriptorCount = 1, .stageFlags = S::eFragment},
        {.binding = 1, .descriptorType = T::eStorageBuffer, .descriptorCount = 1, .stageFlags = S::eFragment},
        {.binding = 4, .descriptorType = T::eCombinedImageSampler, .descriptorCount = 1, .stageFlags = S::eFragment},
    };
    const Bindings translucentB = fragmentBindings({T::eCombinedImageSampler, T::eCombinedImageSampler,
                                                    T::eCombinedImageSampler, T::eStorageBuffer,
                                                    T::eCombinedImageSampler});  // binding 4: block textures
    // The depth pyramid (v0.2.16 c4a): a level's source (the depth, or the
    // level below) and the level written; the occlusion test: every level.
    const Bindings hizB = {
        {.binding = 0, .descriptorType = T::eCombinedImageSampler, .descriptorCount = 1, .stageFlags = S::eCompute},
        {.binding = 1, .descriptorType = T::eStorageImage, .descriptorCount = 1, .stageFlags = S::eCompute},
    };
    const Bindings occlusionB = {
        {.binding = 0, .descriptorType = T::eCombinedImageSampler, .descriptorCount = 1, .stageFlags = S::eCompute},
    };
    hizLayout_ = makeSetLayout(dev, hizB);
    occlusionLayout_ = makeSetLayout(dev, occlusionB);
    gbufferLayout_ = makeSetLayout(dev, gbufferB);
    lightingLayout_ = makeSetLayout(dev, lightingB);
    presentLayout_ = makeSetLayout(dev, presentB);
    linesLayout_ = makeSetLayout(dev, linesB);
    lightsLayout_ = makeSetLayout(dev, lightsB);
    absorbanceLayout_ = makeSetLayout(dev, absorbanceB);
    translucentLayout_ = makeSetLayout(dev, translucentB);
    blurLayout_ = makeSetLayout(dev, blurB);
    descriptorPool_ = makePool(dev, {{&gbufferB, 1}, {&lightingB, 1}, {&presentB, 1}, {&linesB, 1},
                                     {&absorbanceB, 1}, {&translucentB, 1},
                                     {&lightsB, static_cast<std::uint32_t>(kFramesInFlight)},
                                     {&blurB, static_cast<std::uint32_t>(blurSets_.size())},
                                     {&hizB, GBuffer::kMaxHiZLevels}, {&occlusionB, 1}});
    const vk::DescriptorSetLayout setLayouts[] = {*gbufferLayout_, *lightingLayout_,   *presentLayout_,
                                                  *linesLayout_,   *absorbanceLayout_, *translucentLayout_};
    vk::raii::DescriptorSets sets(dev, vk::DescriptorSetAllocateInfo{
        .descriptorPool = *descriptorPool_, .descriptorSetCount = 6, .pSetLayouts = setLayouts});
    gbufferSet_ = std::move(sets[0]);
    lightingSet_ = std::move(sets[1]);
    presentSet_ = std::move(sets[2]);
    linesSet_ = std::move(sets[3]);
    absorbanceSet_ = std::move(sets[4]);
    translucentSet_ = std::move(sets[5]);
    {
        std::array<vk::DescriptorSetLayout, 3> blurLayouts{};
        blurLayouts.fill(*blurLayout_);
        vk::raii::DescriptorSets blurSets(dev, vk::DescriptorSetAllocateInfo{
            .descriptorPool = *descriptorPool_, .descriptorSetCount = static_cast<std::uint32_t>(blurLayouts.size()),
            .pSetLayouts = blurLayouts.data()});
        for (std::size_t i = 0; i < blurSets_.size(); ++i) blurSets_[i] = std::move(blurSets[i]);
    }
    {
        const std::vector<vk::DescriptorSetLayout> hizLayouts(GBuffer::kMaxHiZLevels, *hizLayout_);
        vk::raii::DescriptorSets hizSets(dev, vk::DescriptorSetAllocateInfo{
            .descriptorPool = *descriptorPool_, .descriptorSetCount = GBuffer::kMaxHiZLevels, .pSetLayouts = hizLayouts.data()});
        for (auto& set : hizSets) hizSets_.push_back(std::move(set));
        const vk::DescriptorSetLayout layout = *occlusionLayout_;
        occlusionSet_ = std::move(vk::raii::DescriptorSets(dev, vk::DescriptorSetAllocateInfo{
            .descriptorPool = *descriptorPool_, .descriptorSetCount = 1, .pSetLayouts = &layout})[0]);
    }

    const vk::DescriptorImageInfo texInfo{.sampler = *textures_.sampler, .imageView = textures_.image.view(),
                                          .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal};
    const vk::DescriptorBufferInfo materialInfo{.buffer = materials_.get(), .offset = 0, .range = VK_WHOLE_SIZE};
    const vk::WriteDescriptorSet gbufferWrites[] = {
        {.dstSet = *gbufferSet_, .dstBinding = 0, .descriptorCount = 1,
         .descriptorType = T::eCombinedImageSampler, .pImageInfo = &texInfo},
        {.dstSet = *gbufferSet_, .dstBinding = 1, .descriptorCount = 1,
         .descriptorType = T::eStorageBuffer, .pBufferInfo = &materialInfo},
        {.dstSet = *lightingSet_, .dstBinding = 5, .descriptorCount = 1,
         .descriptorType = T::eStorageBuffer, .pBufferInfo = &materialInfo},
        {.dstSet = *absorbanceSet_, .dstBinding = 1, .descriptorCount = 1,
         .descriptorType = T::eStorageBuffer, .pBufferInfo = &materialInfo},
        {.dstSet = *absorbanceSet_, .dstBinding = 4, .descriptorCount = 1,
         .descriptorType = T::eCombinedImageSampler, .pImageInfo = &texInfo},
        {.dstSet = *translucentSet_, .dstBinding = 3, .descriptorCount = 1,
         .descriptorType = T::eStorageBuffer, .pBufferInfo = &materialInfo},
        {.dstSet = *translucentSet_, .dstBinding = 4, .descriptorCount = 1,
         .descriptorType = T::eCombinedImageSampler, .pImageInfo = &texInfo},
    };
    dev.updateDescriptorSets(gbufferWrites, {});

    // Pipelines.
    gbufferPipelineLayout_ = makePipelineLayout<GBufferPush>(dev, {*gbufferLayout_}, S::eVertex | S::eFragment);
    lightingPipelineLayout_ = makePipelineLayout<LightingPush>(dev, {*lightingLayout_, *lightsLayout_}, S::eFragment);
    presentPipelineLayout_ = makePipelineLayout<PresentPush>(dev, {*presentLayout_}, S::eFragment);
    linesPipelineLayout_ = makePipelineLayout<LinesPush>(dev, {*linesLayout_}, S::eVertex);
    blurPipelineLayout_ = makePipelineLayout<BlurPush>(dev, {*blurLayout_}, S::eFragment);
    // The G-buffer's mesh pipelines: the 3D's write the stencil, the 2D's
    // test it (octree step 6a).
    auto gbufferMesh = [&](std::span<const std::uint32_t> frag, Stencil stencil) {
        return makePipeline(dev, {.vert = kGBufferVert, .frag = frag,
                                  .layout = *gbufferPipelineLayout_,
                                  .colorFormats = {GBuffer::kGB0, GBuffer::kGB1, GBuffer::kGB2, GBuffer::kGB3},
                                  .depthFormat = GBuffer::kDepth, .geometry = Geometry::Mesh, .stencil = stencil,
                                  .itemLocations = kGBufferItemLocations});
    };
    gbufferPipeline_ = gbufferMesh(kGBufferFrag, Stencil::Write);
    cutoutPipeline_ = gbufferMesh(kGBufferCutoutFrag, Stencil::Write);
    gbuffer2DPipeline_ = gbufferMesh(kGBufferFrag, Stencil::Clear);
    cutout2DPipeline_ = gbufferMesh(kGBufferCutoutFrag, Stencil::Clear);
    surfacePipelineLayout_ = makePipelineLayout<SurfacePush>(dev, {*gbufferLayout_}, S::eVertex);
    surfacePipeline_ = makePipeline(
        dev, {.vert = kSurfaceVert, .frag = kSurfaceFrag,
              .layout = *surfacePipelineLayout_,
              .colorFormats = {GBuffer::kGB0, GBuffer::kGB1, GBuffer::kGB2, GBuffer::kGB3},
              .depthFormat = GBuffer::kDepth, .geometry = Geometry::Mesh, .stencil = Stencil::Clear,
              .itemLocations = kSurfaceItemLocations});
    // The draw list (v0.2.16 c2): its compute pipeline, the resident item
    // table and the command arrays it writes.
    {
        const vk::PushConstantRange range{.stageFlags = vk::ShaderStageFlagBits::eCompute, .offset = 0, .size = sizeof(CullPush)};
        drawListLayout_ = vk::raii::PipelineLayout(dev, vk::PipelineLayoutCreateInfo{.pushConstantRangeCount = 1, .pPushConstantRanges = &range});
        const vk::raii::ShaderModule module = makeShader(dev, std::span<const std::uint32_t>(kDrawListComp));
        // Specialization constant 0: each command array's length (slots).
        const auto capacity = static_cast<std::uint32_t>(kMaxItems);
        const vk::SpecializationMapEntry entry{.constantID = 0, .offset = 0, .size = sizeof capacity};
        const vk::SpecializationInfo spec{.mapEntryCount = 1, .pMapEntries = &entry, .dataSize = sizeof capacity, .pData = &capacity};
        drawListPipeline_ = vk::raii::Pipeline(dev, nullptr, vk::ComputePipelineCreateInfo{
            .stage = {.stage = vk::ShaderStageFlagBits::eCompute, .module = *module, .pName = "main", .pSpecializationInfo = &spec},
            .layout = *drawListLayout_});
        // The depth pyramid and the occlusion test (v0.2.16 c4a).
        const vk::DescriptorSetLayout hizSet = *hizLayout_;
        hizPipelineLayout_ = vk::raii::PipelineLayout(dev, vk::PipelineLayoutCreateInfo{.setLayoutCount = 1, .pSetLayouts = &hizSet});
        const vk::raii::ShaderModule hizModule = makeShader(dev, std::span<const std::uint32_t>(kHiZComp));
        hizPipeline_ = vk::raii::Pipeline(dev, nullptr, vk::ComputePipelineCreateInfo{
            .stage = {.stage = vk::ShaderStageFlagBits::eCompute, .module = *hizModule, .pName = "main"},
            .layout = *hizPipelineLayout_});
        occlusionPipelineLayout_ = makePipelineLayout<CullPush>(dev, {*occlusionLayout_}, S::eCompute);
        const vk::raii::ShaderModule occlusionModule = makeShader(dev, std::span<const std::uint32_t>(kOcclusionComp));
        occlusionPipeline_ = vk::raii::Pipeline(dev, nullptr, vk::ComputePipelineCreateInfo{
            .stage = {.stage = vk::ShaderStageFlagBits::eCompute, .module = *occlusionModule, .pName = "main",
                      .pSpecializationInfo = &spec},
            .layout = *occlusionPipelineLayout_});
        using U = vk::BufferUsageFlagBits;
        itemTable_ = std::make_unique<DeviceBuffer>(ctx_, sizeof(GpuItem) * kMaxItems,
                                                    U::eStorageBuffer | U::eShaderDeviceAddress | U::eVertexBuffer | U::eTransferDst);
        itemStates_ = std::make_unique<DeviceBuffer>(ctx_, sizeof(std::uint32_t) * kMaxItems,
                                                     U::eStorageBuffer | U::eShaderDeviceAddress | U::eTransferDst);
        drawCommands_ = std::make_unique<DeviceBuffer>(ctx_, sizeof(vk::DrawIndexedIndirectCommand) * kCommandRegions * kMaxItems,
                                                       U::eStorageBuffer | U::eShaderDeviceAddress | U::eIndirectBuffer);
    }
    lightingPipeline_ = makePipeline(dev, {.vert = kFullscreenVert, .frag = kLightingFrag,
                                           .layout = *lightingPipelineLayout_,
                                           .colorFormats = {GBuffer::kHDR}});
    blurDownPipeline_ = makePipeline(dev, {.vert = kFullscreenVert, .frag = kBlurDownFrag,
                                           .layout = *blurPipelineLayout_, .colorFormats = {GBuffer::kHDR}});
    blurUpPipeline_ = makePipeline(dev, {.vert = kFullscreenVert, .frag = kBlurUpFrag,
                                         .layout = *blurPipelineLayout_, .colorFormats = {GBuffer::kHDR}});
    // OIT (render/transparency): absorbance with cullMode NONE and no depth
    // test (the opaque-depth clamp does occlusion); shading with cullMode
    // BACK, depth-tested in the shader against the opaque depth.
    const auto both = S::eVertex | S::eFragment;
    absorbancePipelineLayout_ = makePipelineLayout<TranslucentPush>(dev, {*absorbanceLayout_, *lightsLayout_}, both);
    translucentPipelineLayout_ = makePipelineLayout<TranslucentPush>(dev, {*translucentLayout_, *lightsLayout_}, both);
    absorbancePipeline_ = makePipeline(dev, {.vert = kTranslucentVert, .frag = kAbsorbanceFrag,
                                             .layout = *absorbancePipelineLayout_,
                                             .colorFormats = {GBuffer::kOitB0, GBuffer::kOitMoments},
                                             .geometry = Geometry::Mesh, .additive = true,
                                             .cull = vk::CullModeFlagBits::eNone,
                                             .itemLocations = kTranslucentItemLocations});
    translucentPipeline_ = makePipeline(dev, {.vert = kTranslucentVert, .frag = kTranslucentFrag,
                                              .layout = *translucentPipelineLayout_,
                                              .colorFormats = {GBuffer::kOitAccum},
                                              .geometry = Geometry::Mesh, .additive = true,
                                              .cull = vk::CullModeFlagBits::eBack,
                                              .itemLocations = kTranslucentItemLocations});
    // Preview ghosts: the same passes from their own vertex format.
    ghostAbsorbancePipeline_ = makePipeline(dev, {.vert = kGhostVert, .frag = kAbsorbanceFrag,
                                                  .layout = *absorbancePipelineLayout_,
                                                  .colorFormats = {GBuffer::kOitB0, GBuffer::kOitMoments},
                                                  .geometry = Geometry::Ghost, .additive = true,
                                                  .cull = vk::CullModeFlagBits::eNone});
    ghostTranslucentPipeline_ = makePipeline(dev, {.vert = kGhostVert, .frag = kTranslucentFrag,
                                                   .layout = *translucentPipelineLayout_,
                                                   .colorFormats = {GBuffer::kOitAccum},
                                                   .geometry = Geometry::Ghost, .additive = true,
                                                   .cull = vk::CullModeFlagBits::eBack});
    quadLinesPipelineLayout_ = makePipelineLayout<QuadLinesPush>(dev, {*linesLayout_}, S::eVertex);
    surfaceLinesPipelineLayout_ = makePipelineLayout<SurfaceLinesPush>(dev, {*linesLayout_}, S::eVertex);
    createPresentPipeline();

    // Staging blocks: host-visible, sequential-write, mapped, created by this
    // (the frame) thread only.
    staging_ = std::make_unique<StagingPool>(kStagingCapBlocks, [this](std::uint32_t index) {
        FATAL_UNLESS(index == stagingBuffers_.size(), "staging: blocks are created in order");
        const alloc_count::Growth growth;  // not steady state
        stagingBuffers_.push_back(std::make_unique<HostBuffer>(ctx_, StagingPool::kBlockBytes, vk::BufferUsageFlagBits::eTransferSrc,
                                                               HostAccess::SequentialWrite));
        return static_cast<std::byte*>(stagingBuffers_.back()->mapped());
    });
    staging_->grow(kStagingStartBlocks);
    makeMeshPool(kPoolBufferBytes);
    reportMemory();
    // The mesh path's working vectors, reserved up front so steady state
    // allocates nothing (invariant/concurrency/mesh-path-no-allocation).
    items_.reserve(kMaxRecords);
    records_.reserve(kMaxRecords);
    itemShadow_.reserve(kMaxItems);
    itemDirty_.reserve(kMaxItems);
    dirtyItems_.reserve(kMaxItems);
    tableCopies_.reserve(kMaxItems);
    waiting_.reserve(kMaxRecords);
    taken_.reserve(kMaxRecords);
    copies_.reserve(kMaxRecords);
    moves_.reserve(kMaxRecords);
    moveRequests_.reserve(kMaxRecords);
    superseded_.reserve(kStagingCapBlocks);
    returning_.reserve(kStagingCapBlocks);
    blockRelease_.reserve(kMaxRecords);
    rangeRelease_.reserve(kMaxRecords);

    // The timeline: value 0 is "nothing submitted yet".
    const vk::SemaphoreTypeCreateInfo timelineType{.semaphoreType = vk::SemaphoreType::eTimeline, .initialValue = 0};
    timeline_ = vk::raii::Semaphore(dev, vk::SemaphoreCreateInfo{.pNext = &timelineType});

    // Per-frame sync + command buffers.
    for (Frame& f : frames_) {
        f.pool = vk::raii::CommandPool(dev, vk::CommandPoolCreateInfo{
            .flags = vk::CommandPoolCreateFlagBits::eTransient, .queueFamilyIndex = ctx_.queueFamily});
        f.cmd = std::move(vk::raii::CommandBuffers(dev, vk::CommandBufferAllocateInfo{
            .commandPool = *f.pool, .level = vk::CommandBufferLevel::ePrimary, .commandBufferCount = 1})[0]);
        f.imageAvailable = vk::raii::Semaphore(dev, vk::SemaphoreCreateInfo{});
        if (ctx_.timestampBits > 0)
            f.timestamps = vk::raii::QueryPool(dev, vk::QueryPoolCreateInfo{
                .queryType = vk::QueryType::eTimestamp, .queryCount = 2 * kMaxTimedPasses});
        f.lines = std::make_unique<HostBuffer>(ctx_, sizeof(LineVertex) * kMaxLineVertices,
                                               vk::BufferUsageFlagBits::eVertexBuffer);
        f.lights = std::make_unique<HostBuffer>(ctx_, sizeof(GpuLight) * kMaxPointLights,
                                                vk::BufferUsageFlagBits::eStorageBuffer);
        f.ghostVertices = std::make_unique<HostBuffer>(ctx_, sizeof(MeshVertex) * 24 * kMaxGhostCells,
                                                       vk::BufferUsageFlagBits::eVertexBuffer);
        f.ghostIndices = std::make_unique<HostBuffer>(ctx_, sizeof(std::uint32_t) * 36 * kMaxGhostCells,
                                                      vk::BufferUsageFlagBits::eIndexBuffer);
        const vk::DescriptorSetLayout layout = *lightsLayout_;
        f.lightSet = std::move(vk::raii::DescriptorSets(dev, vk::DescriptorSetAllocateInfo{
            .descriptorPool = *descriptorPool_, .descriptorSetCount = 1, .pSetLayouts = &layout})[0]);
        f.itemChanges = std::make_unique<HostBuffer>(ctx_, sizeof(GpuItem) * kMaxItems, vk::BufferUsageFlagBits::eTransferSrc,
                                                     HostAccess::SequentialWrite);
        f.ghostItem = std::make_unique<HostBuffer>(ctx_, sizeof(GpuItem),
                                                   vk::BufferUsageFlagBits::eStorageBuffer | vk::BufferUsageFlagBits::eShaderDeviceAddress,
                                                   HostAccess::SequentialWrite);
        f.cullFrame = std::make_unique<HostBuffer>(ctx_, sizeof(CullFrame),
                                                   vk::BufferUsageFlagBits::eStorageBuffer | vk::BufferUsageFlagBits::eShaderDeviceAddress,
                                                   HostAccess::SequentialWrite);
        f.drawStats = std::make_unique<HostBuffer>(ctx_, sizeof(std::uint32_t) * kDrawStats,
                                                   vk::BufferUsageFlagBits::eStorageBuffer | vk::BufferUsageFlagBits::eShaderDeviceAddress |
                                                       vk::BufferUsageFlagBits::eIndirectBuffer);
        f.translucentFrame = std::make_unique<HostBuffer>(ctx_, sizeof(TranslucentFrame),
                                                          vk::BufferUsageFlagBits::eUniformBuffer);
        f.seenSamples = std::make_unique<HostBuffer>(ctx_, seen::kBufferBytes, vk::BufferUsageFlagBits::eStorageBuffer);
        const vk::DescriptorBufferInfo lightInfo{.buffer = f.lights->get(), .offset = 0, .range = VK_WHOLE_SIZE};
        const vk::DescriptorBufferInfo frameInfo{.buffer = f.translucentFrame->get(), .offset = 0, .range = VK_WHOLE_SIZE};
        const vk::DescriptorBufferInfo seenInfo{.buffer = f.seenSamples->get(), .offset = 0, .range = VK_WHOLE_SIZE};
        const vk::WriteDescriptorSet writes[] = {
            {.dstSet = *f.lightSet, .dstBinding = 0, .descriptorCount = 1, .descriptorType = T::eStorageBuffer,
             .pBufferInfo = &lightInfo},
            {.dstSet = *f.lightSet, .dstBinding = 1, .descriptorCount = 1, .descriptorType = T::eUniformBuffer,
             .pBufferInfo = &frameInfo},
            {.dstSet = *f.lightSet, .dstBinding = 2, .descriptorCount = 1, .descriptorType = T::eStorageBuffer,
             .pBufferInfo = &seenInfo},
        };
        dev.updateDescriptorSets(writes, {});
    }

    recreateSwapchainResources();
    devUi_ = std::make_unique<DevUi>(ctx_, static_cast<std::uint32_t>(kFramesInFlight));
}

void Renderer::reportMemory() const {
    const vk::PhysicalDeviceMemoryProperties mp = ctx_.physicalDevice.getMemoryProperties();
    for (std::uint32_t h = 0; h < mp.memoryHeapCount; ++h)
        LOG_INFO(Render, "memory heap %u: %.0f MiB%s", h, static_cast<double>(mp.memoryHeaps[h].size) / (1024.0 * 1024.0),
                     mp.memoryHeaps[h].flags & vk::MemoryHeapFlagBits::eDeviceLocal ? ", device-local" : "");
    for (std::uint32_t t = 0; t < mp.memoryTypeCount; ++t)
        LOG_INFO(Render, "memory type %u: heap %u, %s", t, mp.memoryTypes[t].heapIndex,
                     vk::to_string(mp.memoryTypes[t].propertyFlags).c_str());
    LOG_INFO(Render, "staging blocks in memory type %u", stagingBuffers_.front()->memoryType());
    const auto [usage, budget] = deviceMemoryBudget();
    if (budget > 0)
        LOG_INFO(Render, "device-local memory budget: %.0f MiB (%.0f MiB in use)", static_cast<double>(budget) / 1048576.0,
                     static_cast<double>(usage) / 1048576.0);
    else
        LOG_INFO(Render, "device-local memory budget: not reported (no VK_EXT_memory_budget)");
}

// Pool buffers: device-local (or host-visible, the A/B), created on demand by
// the pool (this thread).
void Renderer::makeMeshPool(std::uint64_t bufferBytes) {
    poolBuffers_.reserve(kMaxPoolBuffers);
    pool_ = std::make_unique<MeshPool>(bufferBytes, kMaxPoolBuffers, [this](std::uint32_t index, std::uint64_t bytes) {
        FATAL_UNLESS(index == poolBuffers_.size(), "mesh pool: buffers are created in order");
        const alloc_count::Growth growth;  // not steady state
        using U = vk::BufferUsageFlagBits;
        // Index buffers too: far surfaces' indices are drawn from their ranges.
        const auto usage = U::eStorageBuffer | U::eShaderDeviceAddress | U::eTransferDst | U::eTransferSrc | U::eIndexBuffer;
        PoolBuffer b;
        if (poolInHost_) b.host = std::make_unique<HostBuffer>(ctx_, bytes, usage);
        else b.device = std::make_unique<DeviceBuffer>(ctx_, bytes, usage);
        poolBuffers_.push_back(std::move(b));
        if (index == 0)
            LOG_INFO(Render, "mesh pool buffers in memory type %u (%s)", poolBuffers_.back().memoryType(),
                         poolInHost_ ? "host-visible, render.poolMemory host" : "device-local");
    });
}

void Renderer::setPoolShape(bool host, std::uint64_t bufferBytes) {
    FATAL_UNLESS(poolBuffers_.empty(), "mesh pool: reshaped after its first buffer");
    poolInHost_ = host;
    makeMeshPool(bufferBytes ? bufferBytes : kPoolBufferBytes);
}

std::pair<std::uint64_t, std::uint64_t> Renderer::deviceMemoryBudget() const {
    if (!ctx_.memoryBudget) return {0, 0};
    VmaBudget budgets[VK_MAX_MEMORY_HEAPS];
    vmaGetHeapBudgets(ctx_.allocator.get(), budgets);
    const vk::PhysicalDeviceMemoryProperties mp = ctx_.physicalDevice.getMemoryProperties();
    std::uint64_t usage = 0, budget = 0;
    for (std::uint32_t h = 0; h < mp.memoryHeapCount; ++h)
        if (mp.memoryHeaps[h].flags & vk::MemoryHeapFlagBits::eDeviceLocal) {
            usage += budgets[h].usage;
            budget += budgets[h].budget;
        }
    return {usage, budget};
}

void Renderer::countFragments() {
    if (!ctx_.pipelineStatistics) {
        LOG_WARN(Render, "--count-fragments: the device has no pipeline statistics queries");
        return;
    }
    telemetry::Registry& reg = telemetry::registry();
    static constexpr const char* kGroups[kFragmentGroups] = {"3d", "3d_cutout", "2d", "2d_cutout", "surfaces"};
    for (std::size_t q = 0; q < kFragmentQueries; ++q) {
        const std::string name =
            std::string("render.fragments.") + (q < kFragmentGroups ? "gbuffer." : "gbuffer2.") + kGroups[q % kFragmentGroups];
        metrics_.fragments[q] = reg.histogram(name.c_str(), "per 1000 pixels", 1u << 20, 16);
    }
    for (Frame& f : frames_)
        f.fragments = vk::raii::QueryPool(ctx_.device, vk::QueryPoolCreateInfo{
                                                           .queryType = vk::QueryType::ePipelineStatistics,
                                                           .queryCount = kFragmentQueries,
                                                           .pipelineStatistics = vk::QueryPipelineStatisticFlagBits::eFragmentShaderInvocations});
}

Renderer::~Renderer() {
    ctx_.device.waitIdle();
    VkContext::destroyGpuProfiler(gpuProfiler_);
    blockRelease_.clear();
    rangeRelease_.clear();
    bufferRelease_.clear();
    pool_.reset();  // its ranges freed before its buffers
}

ImTextureID Renderer::blockIcon(std::uint32_t layer) {
    return devUi_->layerTexture(textures_.image.image(), textures_.image.format(), std::min(layer, textures_.layerCount - 1));
}

// Every pipeline that draws onto the swapchain image follows its format.
void Renderer::createPresentPipeline() {
    presentPipelineFormat_ = ctx_.swapchain.format;
    presentPipeline_ = makePipeline(ctx_.device, {.vert = kFullscreenVert, .frag = kPresentFrag,
                                                  .layout = *presentPipelineLayout_,
                                                  .colorFormats = {presentPipelineFormat_}});
    linesPipeline_ = makePipeline(ctx_.device, {.vert = kLinesVert, .frag = kLinesFrag,
                                                .layout = *linesPipelineLayout_,
                                                .colorFormats = {presentPipelineFormat_},
                                                .geometry = Geometry::Lines});
    quadLinesPipeline_ = makePipeline(ctx_.device, {.vert = kQuadLinesVert, .frag = kLinesFrag,
                                                    .layout = *quadLinesPipelineLayout_,
                                                    .colorFormats = {presentPipelineFormat_},
                                                    .geometry = Geometry::QuadLines});
    surfaceLinesPipeline_ = makePipeline(ctx_.device, {.vert = kSurfaceLinesVert, .frag = kLinesFrag,
                                                       .layout = *surfaceLinesPipelineLayout_,
                                                       .colorFormats = {presentPipelineFormat_},
                                                       .geometry = Geometry::QuadLines});
    if (devUi_) devUi_->setColorFormat(presentPipelineFormat_);
}

// Sizes everything that follows the swapchain. Device must be idle.
void Renderer::recreateSwapchainResources() {
    gbuffer_.reset();
    gbuffer_ = std::make_unique<GBuffer>(ctx_, ctx_.swapchain.extent);
    writeTargetDescriptors();
    if (ctx_.swapchain.format != presentPipelineFormat_) createPresentPipeline();

    const std::size_t n = ctx_.swapchain.images.size();
    renderFinished_.clear();
    for (std::size_t i = 0; i < n; ++i) renderFinished_.emplace_back(ctx_.device, vk::SemaphoreCreateInfo{});
    swapchainStates_.assign(n, ImageState{});
}

void Renderer::writeTargetDescriptors() {
    auto info = [&](const AllocatedImage& img) {
        return vk::DescriptorImageInfo{.sampler = *targetSampler_, .imageView = img.view(),
                                       .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal};
    };
    auto linear = [&](const AllocatedImage& img) {
        return vk::DescriptorImageInfo{.sampler = *linearSampler_, .imageView = img.view(),
                                       .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal};
    };
    const vk::DescriptorImageInfo lighting[] = {info(gbuffer_->gb0), info(gbuffer_->gb1), info(gbuffer_->gb2),
                                                info(gbuffer_->depth), info(gbuffer_->gb3)};
    const vk::DescriptorImageInfo present[] = {info(gbuffer_->hdr), info(gbuffer_->gb0), info(gbuffer_->gb1),
                                               info(gbuffer_->depth), info(gbuffer_->gb3), info(gbuffer_->gb2),
                                               info(gbuffer_->oitB0), info(gbuffer_->oitMoments),
                                               info(gbuffer_->oitAccum), linear(gbuffer_->haze[0])};
    // The blur's sources: down ½ from HDR, ¼ from ½; up ½ from ¼ (into the
    // ½ image).
    const vk::DescriptorImageInfo blur[] = {linear(gbuffer_->hdr), linear(gbuffer_->haze[0]), linear(gbuffer_->haze[1])};
    const vk::DescriptorImageInfo lines = info(gbuffer_->depth);
    const vk::DescriptorImageInfo translucent[] = {info(gbuffer_->depth), info(gbuffer_->oitB0),
                                                   info(gbuffer_->oitMoments)};
    const vk::WriteDescriptorSet writes[] = {
        {.dstSet = *lightingSet_, .dstBinding = 0, .descriptorCount = 5,
         .descriptorType = vk::DescriptorType::eCombinedImageSampler, .pImageInfo = lighting},
        {.dstSet = *absorbanceSet_, .dstBinding = 0, .descriptorCount = 1,
         .descriptorType = vk::DescriptorType::eCombinedImageSampler, .pImageInfo = &lines},
        {.dstSet = *translucentSet_, .dstBinding = 0, .descriptorCount = 3,
         .descriptorType = vk::DescriptorType::eCombinedImageSampler, .pImageInfo = translucent},
        {.dstSet = *presentSet_, .dstBinding = 0, .descriptorCount = 10,
         .descriptorType = vk::DescriptorType::eCombinedImageSampler, .pImageInfo = present},
        {.dstSet = *blurSets_[0], .dstBinding = 0, .descriptorCount = 1,
         .descriptorType = vk::DescriptorType::eCombinedImageSampler, .pImageInfo = &blur[0]},
        {.dstSet = *blurSets_[1], .dstBinding = 0, .descriptorCount = 1,
         .descriptorType = vk::DescriptorType::eCombinedImageSampler, .pImageInfo = &blur[1]},
        {.dstSet = *blurSets_[2], .dstBinding = 0, .descriptorCount = 1,
         .descriptorType = vk::DescriptorType::eCombinedImageSampler, .pImageInfo = &blur[2]},

        {.dstSet = *linesSet_, .dstBinding = 0, .descriptorCount = 1,
         .descriptorType = vk::DescriptorType::eCombinedImageSampler, .pImageInfo = &lines},
    };
    ctx_.device.updateDescriptorSets(writes, {});
    // The depth pyramid's levels (v0.2.16 c4a), all in the GENERAL layout:
    // level 0 from the depth, each other from the level below; the
    // occlusion test samples every level.
    const GBuffer& gb = *gbuffer_;
    FATAL_UNLESS(gb.hiZLevels.size() <= hizSets_.size(), "depth pyramid: more levels than descriptor sets");
    for (std::size_t l = 0; l < gb.hiZLevels.size(); ++l) {
        const vk::DescriptorImageInfo src =
            l == 0 ? info(gb.depth)
                   : vk::DescriptorImageInfo{.sampler = *targetSampler_, .imageView = *gb.hiZLevels[l - 1], .imageLayout = vk::ImageLayout::eGeneral};
        const vk::DescriptorImageInfo dst{.imageView = *gb.hiZLevels[l], .imageLayout = vk::ImageLayout::eGeneral};
        const vk::WriteDescriptorSet level[] = {
            {.dstSet = *hizSets_[l], .dstBinding = 0, .descriptorCount = 1,
             .descriptorType = vk::DescriptorType::eCombinedImageSampler, .pImageInfo = &src},
            {.dstSet = *hizSets_[l], .dstBinding = 1, .descriptorCount = 1,
             .descriptorType = vk::DescriptorType::eStorageImage, .pImageInfo = &dst},
        };
        ctx_.device.updateDescriptorSets(level, {});
    }
    const vk::DescriptorImageInfo pyramid{.sampler = *targetSampler_, .imageView = gb.hiZ.view(), .imageLayout = vk::ImageLayout::eGeneral};
    const vk::WriteDescriptorSet occlusion{.dstSet = *occlusionSet_, .dstBinding = 0, .descriptorCount = 1,
                                           .descriptorType = vk::DescriptorType::eCombinedImageSampler, .pImageInfo = &pyramid};
    ctx_.device.updateDescriptorSets(occlusion, {});
}
