#pragma once
// G-buffer (subset of render/gbuffer-layout) + HDR lighting target.
// Recreated on swapchain resize. Four colour attachments, Vulkan's
// guaranteed minimum (emission is computed in the lighting pass, REVIEW D2).
//
//   GB0   R8G8B8A8_SRGB        albedo RGB, A = 1
//   GB1   R16G16_UNORM         octahedral-encoded world-space normal
//   GB2   R8G8B8A8_UNORM       roughness, metallic, reflectance, A = 0
//   GB3   R32_UINT             material id (0 = none) → material table, low 15
//                              bits (bit 15: a 2D node standing as a probe, octree
//                              step 6e); the item id + 1 (0 = none), high 16
//                              (octree plan step 2: the seen samples)
//   Depth D32_SFLOAT_S8_UINT   reverse-Z depth (cleared to 0.0 = background, infinitely far);
//                              stencil bit 0: the 3D drew here (octree step 6a: the 2D
//                              draws only where it is clear; cleared to 0)
//   HDR   B10G11R11_UFLOAT     emission + lighting, written by the lighting pass
//                              (emission from the material id × albedo); no alpha
//                              (octree step 6, the fixed passes: half RGBA16F's
//                              traffic, 0.2-0.5 ms on the HD 620)
//   OIT targets (render/transparency), written by the translucency passes:
//   B0    R32G32B32A32_SFLOAT  total absorbance: rgb per channel, a = scalar (mean σ)
//   MOM   R32G32B32A32_SFLOAT  moments b1..b4 of the scalar absorbance (warped depth)
//   ACC   R32G32B32A32_SFLOAT  translucent radiance, already attenuated
//   The haze's blur (v0.2.15 step a), of HDR:
//   HAZE1, 2 B10G11R11_UFLOAT  ½ and ¼ size (dual-Kawase: down into 1 and
//                              2, then up into 1)
//   HI-Z  R32_SFLOAT           the depth pyramid (v0.2.16 c4), unpadded: level
//                              0 the depth's size over kHiZDivisor, then
//                              Vulkan's mip sizes to 1×1; each texel the
//                              farthest depth (the least) of every texel
//                              below its footprint touches

#include <array>
#include <vector>

#include "render_graph.h"
#include "vk_context.h"

// A VMA-allocated 2D image (or 2D array: layers > 1 or arrayView) + view +
// its graph-tracked state.
class AllocatedImage {
public:
    AllocatedImage() = default;
    AllocatedImage(VkContext& ctx, vk::Format format, vk::Extent2D extent, vk::ImageUsageFlags usage,
                   vk::ImageAspectFlags aspect, const char* name, std::uint32_t layers = 1, bool arrayView = false,
                   std::uint32_t mipLevels = 1);
    AllocatedImage(AllocatedImage&& o) noexcept { *this = std::move(o); }
    AllocatedImage& operator=(AllocatedImage&& o) noexcept;
    AllocatedImage(const AllocatedImage&) = delete;
    AllocatedImage& operator=(const AllocatedImage&) = delete;
    ~AllocatedImage() { reset(); }

    // The graph's view is the attachment's (depth and stencil together); a
    // shader samples view() (the depth alone, where there is a stencil).
    GraphImage graphImage() { return {name_, image_, *view_, aspect_, &state_}; }
    vk::ImageView view() const { return *sampledView_ ? *sampledView_ : *view_; }
    vk::Image image() const { return image_; }
    vk::Format format() const { return format_; }

private:
    void reset();

    VmaAllocator allocator_ = VK_NULL_HANDLE;
    vk::Image image_;
    VmaAllocation allocation_ = VK_NULL_HANDLE;
    vk::raii::ImageView view_ = nullptr;
    vk::raii::ImageView sampledView_ = nullptr;  // the depth alone, for a depth-stencil image
    vk::Format format_ = vk::Format::eUndefined;
    vk::ImageAspectFlags aspect_;
    ImageState state_;
    const char* name_ = "";
};

class GBuffer {
public:
    static constexpr vk::Format kGB0 = vk::Format::eR8G8B8A8Srgb;
    static constexpr vk::Format kGB1 = vk::Format::eR16G16Unorm;
    static constexpr vk::Format kGB2 = vk::Format::eR8G8B8A8Unorm;
    static constexpr vk::Format kGB3 = vk::Format::eR32Uint;
    static constexpr vk::Format kDepth = vk::Format::eD32SfloatS8Uint;  // octree step 6a: the stencil keeps the 2D off the 3D's pixels
    static constexpr vk::Format kHDR = vk::Format::eB10G11R11UfloatPack32;
    static constexpr vk::Format kOitB0 = vk::Format::eR32G32B32A32Sfloat;
    static constexpr vk::Format kOitMoments = vk::Format::eR32G32B32A32Sfloat;
    static constexpr vk::Format kOitAccum = vk::Format::eR32G32B32A32Sfloat;  // fp32: fp16 adds round order-dependently
    static constexpr vk::Format kHiZ = vk::Format::eR32Sfloat;
    static constexpr std::uint32_t kMaxHiZLevels = 16;  // 2¹⁶ pixels across
    static constexpr std::uint32_t kHiZDivisor = 2;     // the depth's pixels across a level-0 texel (any ratio works)

    // Checks that every target format supports attachment + sampled use.
    static void checkFormats(const VkContext& ctx);

    GBuffer(VkContext& ctx, vk::Extent2D extent);

    vk::Extent2D extent;
    AllocatedImage gb0, gb1, gb2, gb3, depth, hdr;
    AllocatedImage oitB0, oitMoments, oitAccum;
    std::array<AllocatedImage, 2> haze;  // ½, ¼
    std::array<vk::Extent2D, 2> hazeExtent;
    AllocatedImage hiZ;                         // its view: every level (sampled)
    std::vector<vk::raii::ImageView> hiZLevels;  // one view a level (storage, written)
    std::vector<vk::Extent2D> hiZExtent;        // each level's
};
