#include "gbuffer.h"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>

AllocatedImage::AllocatedImage(VkContext& ctx, vk::Format format, vk::Extent2D extent, vk::ImageUsageFlags usage,
                               vk::ImageAspectFlags aspect, const char* name, std::uint32_t layers,
                               bool arrayView, std::uint32_t mipLevels)
    : allocator_(ctx.allocator.get()), format_(format), aspect_(aspect), name_(name) {
    const VkImageCreateInfo ici = vk::ImageCreateInfo{
        .imageType = vk::ImageType::e2D,
        .format = format,
        .extent = {extent.width, extent.height, 1},
        .mipLevels = mipLevels,
        .arrayLayers = layers,
        .samples = vk::SampleCountFlagBits::e1,
        .tiling = vk::ImageTiling::eOptimal,
        .usage = usage,
        .sharingMode = vk::SharingMode::eExclusive,
        .initialLayout = vk::ImageLayout::eUndefined,
    };
    VmaAllocationCreateInfo aci{};
    aci.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    VkImage raw = VK_NULL_HANDLE;
    if (vmaCreateImage(allocator_, &ici, &aci, &raw, &allocation_, nullptr) != VK_SUCCESS)
        throw std::runtime_error(std::string("vmaCreateImage failed: ") + name);
    image_ = raw;
    view_ = vk::raii::ImageView(ctx.device, vk::ImageViewCreateInfo{
        .image = image_,
        .viewType = (layers > 1 || arrayView) ? vk::ImageViewType::e2DArray : vk::ImageViewType::e2D,
        .format = format,
        .subresourceRange = {aspect, 0, mipLevels, 0, layers},
    });
    // Depth and stencil together (octree step 6a): shaders sample the depth
    // alone, through a view of its own.
    if ((aspect & vk::ImageAspectFlagBits::eDepth) && (aspect & vk::ImageAspectFlagBits::eStencil))
        sampledView_ = vk::raii::ImageView(ctx.device, vk::ImageViewCreateInfo{
            .image = image_,
            .viewType = vk::ImageViewType::e2D,
            .format = format,
            .subresourceRange = {vk::ImageAspectFlagBits::eDepth, 0, mipLevels, 0, layers},
        });
}

AllocatedImage& AllocatedImage::operator=(AllocatedImage&& o) noexcept {
    if (this != &o) {
        reset();
        allocator_ = std::exchange(o.allocator_, VK_NULL_HANDLE);
        image_ = std::exchange(o.image_, vk::Image{});
        allocation_ = std::exchange(o.allocation_, VK_NULL_HANDLE);
        view_ = std::move(o.view_);
        sampledView_ = std::move(o.sampledView_);
        format_ = o.format_;
        aspect_ = o.aspect_;
        state_ = o.state_;
        name_ = o.name_;
    }
    return *this;
}

void AllocatedImage::reset() {
    sampledView_.clear();
    view_.clear();
    if (allocator_ && image_) vmaDestroyImage(allocator_, image_, allocation_);
    image_ = vk::Image{};
    allocation_ = VK_NULL_HANDLE;
}

void GBuffer::checkFormats(const VkContext& ctx) {
    using F = vk::FormatFeatureFlagBits2;
    ctx.requireFormat(kGB0, F::eColorAttachment | F::eSampledImage, "GB0");
    ctx.requireFormat(kGB1, F::eColorAttachment | F::eSampledImage, "GB1");
    ctx.requireFormat(kGB2, F::eColorAttachment | F::eSampledImage, "GB2");
    ctx.requireFormat(kGB3, F::eColorAttachment | F::eSampledImage, "GB3");
    ctx.requireFormat(kDepth, F::eDepthStencilAttachment | F::eSampledImage, "depth");
    ctx.requireFormat(kHDR, F::eColorAttachment | F::eColorAttachmentBlend | F::eSampledImage, "HDR");
    // The OIT passes accumulate with additive blending, so 32-bit float
    // blending is required.
    ctx.requireFormat(kOitB0, F::eColorAttachment | F::eColorAttachmentBlend | F::eSampledImage, "OIT absorbance");
    ctx.requireFormat(kOitMoments, F::eColorAttachment | F::eColorAttachmentBlend | F::eSampledImage, "OIT moments");
    ctx.requireFormat(kOitAccum, F::eColorAttachment | F::eColorAttachmentBlend | F::eSampledImage, "OIT radiance");
    ctx.requireFormat(kHiZ, F::eStorageImage | F::eSampledImage, "depth pyramid");
}

GBuffer::GBuffer(VkContext& ctx, vk::Extent2D ext) : extent(ext) {
    using U = vk::ImageUsageFlagBits;
    using A = vk::ImageAspectFlagBits;
    gb0 = AllocatedImage(ctx, kGB0, ext, U::eColorAttachment | U::eSampled, A::eColor, "GB0");
    gb1 = AllocatedImage(ctx, kGB1, ext, U::eColorAttachment | U::eSampled, A::eColor, "GB1");
    gb2 = AllocatedImage(ctx, kGB2, ext, U::eColorAttachment | U::eSampled, A::eColor, "GB2");
    gb3 = AllocatedImage(ctx, kGB3, ext, U::eColorAttachment | U::eSampled, A::eColor, "GB3");
    depth = AllocatedImage(ctx, kDepth, ext, U::eDepthStencilAttachment | U::eSampled, A::eDepth | A::eStencil, "depth");
    hdr = AllocatedImage(ctx, kHDR, ext, U::eColorAttachment | U::eSampled, A::eColor, "HDR");
    oitB0 = AllocatedImage(ctx, kOitB0, ext, U::eColorAttachment | U::eSampled | U::eTransferSrc, A::eColor,
                           "OIT absorbance");  // transfer src: the absorbance probe reads it back
    oitMoments = AllocatedImage(ctx, kOitMoments, ext, U::eColorAttachment | U::eSampled, A::eColor, "OIT moments");
    oitAccum = AllocatedImage(ctx, kOitAccum, ext, U::eColorAttachment | U::eSampled, A::eColor, "OIT radiance");
    const char* names[] = {"haze 1/2", "haze 1/4"};
    vk::Extent2D e = ext;
    for (std::size_t i = 0; i < haze.size(); ++i) {
        e = {std::max(1u, (e.width + 1) / 2), std::max(1u, (e.height + 1) / 2)};
        hazeExtent[i] = e;
        haze[i] = AllocatedImage(ctx, kHDR, e, U::eColorAttachment | U::eSampled, A::eColor, names[i]);
    }
    // The depth pyramid, unpadded (owner, 2026-12-11): level 0 the depth's
    // size over kHiZDivisor, each level above Vulkan's mip size (half,
    // rounded down, at least 1). Each texel covers every texel below that
    // its footprint touches (shaders/hiz.comp), so any ratio stays
    // conservative.
    e = {std::max(1u, ext.width / kHiZDivisor), std::max(1u, ext.height / kHiZDivisor)};
    hiZExtent.push_back(e);
    while ((e.width > 1 || e.height > 1) && hiZExtent.size() < kMaxHiZLevels) {
        e = {std::max(1u, e.width / 2), std::max(1u, e.height / 2)};
        hiZExtent.push_back(e);
    }
    const auto levels = static_cast<std::uint32_t>(hiZExtent.size());
    hiZ = AllocatedImage(ctx, kHiZ, hiZExtent[0], U::eStorage | U::eSampled, A::eColor, "depth pyramid", 1, false, levels);
    for (std::uint32_t l = 0; l < levels; ++l)
        hiZLevels.emplace_back(ctx.device, vk::ImageViewCreateInfo{.image = hiZ.image(), .viewType = vk::ImageViewType::e2D,
                                                                   .format = kHiZ,
                                                                   .subresourceRange = {A::eColor, l, 1, 0, 1}});
}
