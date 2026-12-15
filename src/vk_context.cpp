#include "vk_context.h"

#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>

#include <GLFW/glfw3.h>
#include <VkBootstrap.h>

#include "log.h"
#include "profiling_vk.h"

namespace {

template <typename T>
T unwrap(vkb::Result<T> r, const char* what) {
    if (!r) throw std::runtime_error(std::string(what) + ": " + r.error().message());
    return r.value();
}

VKAPI_ATTR VkBool32 VKAPI_CALL debugCallback(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                             VkDebugUtilsMessageTypeFlagsEXT,
                                             const VkDebugUtilsMessengerCallbackDataEXT* data, void* user) {
    auto* stats = static_cast<ValidationStats*>(user);
    logging::Level level = logging::Level::Info;
    if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) {
        level = logging::Level::Error;
        stats->errors.fetch_add(1);
    } else if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
        level = logging::Level::Warn;
    }
    LOG_AT(level, logging::Channel::Vulkan, "%s", data->pMessage);
    return VK_FALSE;
}

}  // namespace

ValidationStats& validationStats() {
    static ValidationStats stats;
    return stats;
}

bool validationLayerAvailable() {
    const auto info = vkb::SystemInfo::get_system_info();
    return info && info.value().validation_layers_available;
}

VkContext::VkContext(GLFWwindow* w, bool enableValidation) : window(w), validation(enableValidation) {
    // --- instance ---------------------------------------------------------
    std::uint32_t glfwExtCount = 0;
    const char** glfwExts = glfwGetRequiredInstanceExtensions(&glfwExtCount);
    if (!glfwExts) throw std::runtime_error("GLFW: Vulkan surface extensions unavailable");

    vkb::InstanceBuilder ib;
    ib.set_app_name("Beacon " BEACON_VERSION)
        .set_app_version(BEACON_VERSION_MAJOR, BEACON_VERSION_MINOR, BEACON_VERSION_PATCH)
        .require_api_version(1, 3, 0)
        .enable_extensions(glfwExtCount, glfwExts);
    if (enableValidation) {
        ib.enable_validation_layers(true)
            .set_debug_callback(debugCallback)
            .set_debug_callback_user_data_pointer(&validationStats())
            .set_debug_messenger_severity(VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                                          VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
            .add_validation_feature_enable(VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT);
    }
    vkb::Instance vkbInstance = unwrap(ib.build(), "instance");
    instance = vk::raii::Instance(context, vkbInstance.instance);
    if (vkbInstance.debug_messenger)
        messenger = vk::raii::DebugUtilsMessengerEXT(instance, vkbInstance.debug_messenger);

    // --- surface ----------------------------------------------------------
    VkSurfaceKHR rawSurface = VK_NULL_HANDLE;
    if (glfwCreateWindowSurface(*instance, window, nullptr, &rawSurface) != VK_SUCCESS)
        throw std::runtime_error("glfwCreateWindowSurface failed");
    surface = vk::raii::SurfaceKHR(instance, rawSurface);

    // --- physical device + device ----------------------------------------
    VkPhysicalDeviceVulkan13Features f13{};
    f13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    f13.dynamicRendering = VK_TRUE;
    f13.synchronization2 = VK_TRUE;

    // Buffer device addresses: the mesh shaders pull packed quads and
    // appearance payloads through pointers in push constants (v0.2.5).
    // Draw parameters (v0.2.16 c1): an indirect command's item read at
    // gl_BaseInstance, uniform over the draw, so it is loaded once a draw,
    // not once a vertex.
    VkPhysicalDeviceVulkan11Features f11{};
    f11.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES;
    f11.shaderDrawParameters = VK_TRUE;

    VkPhysicalDeviceVulkan12Features f12{};
    f12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    f12.bufferDeviceAddress = VK_TRUE;
    f12.drawIndirectCount = VK_TRUE;  // the draw list's compacted arrays (octree tuning)
    f12.timelineSemaphore = VK_TRUE;  // frame completion and deferred release (v0.2.6)
    // 64-bit buffer atomics (the octree overhaul's seen samples: drawn
    // pixels compete for each screen tile's samples by a 64-bit key; owner,
    // 2026-12-12: required, for Linux and Windows of the last decade).
    f12.shaderBufferInt64Atomics = VK_TRUE;

    // Fragment shader stores and atomics: the lighting pass counts hole
    // candidates (v0.2.13 step b).
    VkPhysicalDeviceFeatures f10{};
    f10.fragmentStoresAndAtomics = VK_TRUE;
    // Indirect draws (v0.2.16 c1): many commands a call, each naming its
    // item by firstInstance.
    f10.multiDrawIndirect = VK_TRUE;
    f10.drawIndirectFirstInstance = VK_TRUE;
    f10.shaderInt64 = VK_TRUE;  // the seen samples' keys

    vkb::PhysicalDeviceSelector selector(vkbInstance, *surface);
    selector.set_minimum_version(1, 3).set_required_features(f10).set_required_features_11(f11).set_required_features_12(f12).set_required_features_13(f13);
    // The device: of those that meet the requirements and can present to
    // the window, a discrete GPU before an integrated one, a virtual one,
    // then a CPU implementation, each kind in the order Vulkan lists them;
    // BEACON_GPU=<part of a name> picks one by name instead. (vk-bootstrap
    // alone takes the first listed, which on a laptop with both is usually
    // the integrated GPU.) The re-selection below is pinned to it by name.
    {
        const std::vector<vkb::PhysicalDevice> candidates =
            unwrap(selector.select_devices(), "physical devices (Vulkan 1.3 with dynamic rendering, synchronization2, buffer device "
                                              "addresses, indirect draw counts, timeline semaphores, draw parameters, multi-draw indirect with first "
                                              "instance, fragment stores and atomics, and 64-bit integers and buffer atomics)");
        auto rank = [](VkPhysicalDeviceType t) {
            switch (t) {
                case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: return 0;
                case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return 1;
                case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU: return 2;
                case VK_PHYSICAL_DEVICE_TYPE_CPU: return 3;
                default: return 4;
            }
        };
        const char* wanted = std::getenv("BEACON_GPU");
        const vkb::PhysicalDevice* chosen = nullptr;
        for (const vkb::PhysicalDevice& c : candidates) {
            const bool named = wanted && std::string(c.properties.deviceName).find(wanted) != std::string::npos;
            LOG_INFO(Render, "GPU candidate: %s (%s)", c.properties.deviceName,
                     vk::to_string(static_cast<vk::PhysicalDeviceType>(c.properties.deviceType)).c_str());
            if (wanted ? named && !chosen : !chosen || rank(c.properties.deviceType) < rank(chosen->properties.deviceType)) chosen = &c;
        }
        if (!chosen) throw std::runtime_error(std::string("BEACON_GPU=") + wanted + ": no suitable device's name contains it");
        selector.set_name(chosen->properties.deviceName);
    }
    vkb::PhysicalDevice vkbPhys = unwrap(selector.select(), "physical device");
    // Anisotropic filtering (block textures at grazing angles) where the
    // device has it: re-select with the feature required, which picks the
    // same device and enables it.
    VkPhysicalDeviceFeatures supported{};
    vkGetPhysicalDeviceFeatures(vkbPhys.physical_device, &supported);
    // Pipeline statistics the same way: --gpu-report's fragment counts
    // (overdraw, octree tuning).
    if (supported.samplerAnisotropy == VK_TRUE || supported.pipelineStatisticsQuery == VK_TRUE) {
        VkPhysicalDeviceFeatures want = f10;
        want.samplerAnisotropy = supported.samplerAnisotropy;
        want.pipelineStatisticsQuery = supported.pipelineStatisticsQuery;
        vkbPhys = unwrap(selector.set_required_features(want).select(), "physical device (optional features)");
        if (want.samplerAnisotropy == VK_TRUE) maxSamplerAnisotropy = vkbPhys.properties.limits.maxSamplerAnisotropy;
        pipelineStatistics = want.pipelineStatisticsQuery == VK_TRUE;
    }
    // VK_EXT_memory_budget where present: reported (startup, F1), not yet
    // used for sizing (v0.2.6).
    memoryBudget = vkbPhys.enable_extension_if_present(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
    // VK_EXT_device_fault where present: a device-lost report adds the
    // driver's description and fault addresses (v0.2.7).
    VkPhysicalDeviceFaultFeaturesEXT faultFeatures{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FAULT_FEATURES_EXT};
    if (vkbPhys.enable_extension_if_present(VK_EXT_DEVICE_FAULT_EXTENSION_NAME)) {
        VkPhysicalDeviceFeatures2 query{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &faultFeatures};
        vkGetPhysicalDeviceFeatures2(vkbPhys.physical_device, &query);
        faultFeatures.pNext = nullptr;
        faultFeatures.deviceFaultVendorBinary = VK_FALSE;
        deviceFault = faultFeatures.deviceFault == VK_TRUE;
    }
#ifdef TRACY_ENABLE
    // Tracy aligns its GPU clock with the CPU's through calibrated
    // timestamps where the device has them (profiling builds only).
    calibratedTimestamps = vkbPhys.enable_extension_if_present(VK_EXT_CALIBRATED_TIMESTAMPS_EXTENSION_NAME);
#endif
    gpuName = vkbPhys.properties.deviceName;
    LOG_INFO(Render, "GPU: %s", gpuName.c_str());
    {
        VkPhysicalDeviceDriverProperties driver{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
        VkPhysicalDeviceProperties2 props{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &driver};
        vkGetPhysicalDeviceProperties2(vkbPhys.physical_device, &props);
        const std::uint32_t api = props.properties.apiVersion;
        LOG_INFO(Render, "driver: %s %s (Vulkan %u.%u.%u, driver version 0x%08x)", driver.driverName, driver.driverInfo,
                 VK_API_VERSION_MAJOR(api), VK_API_VERSION_MINOR(api), VK_API_VERSION_PATCH(api), props.properties.driverVersion);
    }
    LOG_INFO(Render, "device fault reports: %s", deviceFault ? "VK_EXT_device_fault" : "not available (no VK_EXT_device_fault)");

    vkb::DeviceBuilder deviceBuilder(vkbPhys);
    if (deviceFault) deviceBuilder.add_pNext(&faultFeatures);
    vkb::Device vkbDevice = unwrap(deviceBuilder.build(), "device");
    queueFamily = unwrap(vkbDevice.get_queue_index(vkb::QueueType::graphics), "graphics queue index");

    physicalDevice = vk::raii::PhysicalDevice(instance, vkbPhys.physical_device);
    device = vk::raii::Device(physicalDevice, vkbDevice.device);
    if (!physicalDevice.getSurfaceSupportKHR(queueFamily, *surface))
        throw std::runtime_error("graphics queue family cannot present to this surface");
    queue = device.getQueue(queueFamily, 0);
    timestampPeriod = vkbPhys.properties.limits.timestampPeriod;
    timestampBits = physicalDevice.getQueueFamilyProperties()[queueFamily].timestampValidBits;

    // --- VMA --------------------------------------------------------------
    VmaAllocatorCreateInfo aci{};
    aci.vulkanApiVersion = VK_API_VERSION_1_3;
    aci.instance = *instance;
    aci.physicalDevice = *physicalDevice;
    aci.device = *device;
    aci.flags = VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT |
                (memoryBudget ? VMA_ALLOCATOR_CREATE_EXT_MEMORY_BUDGET_BIT : 0);
    VmaAllocator a = VK_NULL_HANDLE;
    if (vmaCreateAllocator(&aci, &a) != VK_SUCCESS) throw std::runtime_error("vmaCreateAllocator failed");
    allocator = VmaAllocatorOwner(a);

    recreateSwapchain();
}

void VkContext::recreateSwapchain() {
    int w = 0, h = 0;
    glfwGetFramebufferSize(window, &w, &h);

    vkb::SwapchainBuilder sb(*physicalDevice, *device, *surface, queueFamily, queueFamily);
    // sRGB swapchain: the hardware does the linear -> sRGB encode on write.
    sb.set_desired_format({VK_FORMAT_B8G8R8A8_SRGB, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR})
        .add_fallback_format({VK_FORMAT_R8G8B8A8_SRGB, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR})
        .set_desired_present_mode(VK_PRESENT_MODE_FIFO_KHR)
        .set_desired_extent(static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h))
        // Transfer source: --capture reads the final image back.
        .set_image_usage_flags(VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT)
        .set_old_swapchain(*swapchain.handle);
    vkb::Swapchain vkbSwap = unwrap(sb.build(), "swapchain");

    swapchain.views.clear();
    swapchain.handle = vk::raii::SwapchainKHR(device, vkbSwap.swapchain);  // destroys the old one
    swapchain.format = static_cast<vk::Format>(vkbSwap.image_format);
    swapchain.extent = vkbSwap.extent;
    swapchain.images = swapchain.handle.getImages();
    for (vk::Image img : swapchain.images) {
        swapchain.views.emplace_back(device, vk::ImageViewCreateInfo{
            .image = img,
            .viewType = vk::ImageViewType::e2D,
            .format = swapchain.format,
            .subresourceRange = {vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1},
        });
    }
    if (swapchain.format != vk::Format::eB8G8R8A8Srgb && swapchain.format != vk::Format::eR8G8B8A8Srgb)
        LOG_WARN(Render, "non-sRGB swapchain format %s", vk::to_string(swapchain.format).c_str());
}

void VkContext::requireFormat(vk::Format f, vk::FormatFeatureFlags2 features, const char* what) const {
    auto chain = physicalDevice.getFormatProperties2<vk::FormatProperties2, vk::FormatProperties3>(f);
    const auto have = chain.get<vk::FormatProperties3>().optimalTilingFeatures;
    if ((have & features) != features)
        throw std::runtime_error(std::string("format ") + vk::to_string(f) + " lacks required features for " + what);
}

void VkContext::submitOnce(const std::function<void(vk::CommandBuffer)>& record) {
    vk::raii::CommandPool pool(device, vk::CommandPoolCreateInfo{
        .flags = vk::CommandPoolCreateFlagBits::eTransient, .queueFamilyIndex = queueFamily});
    vk::raii::CommandBuffers cmds(device, vk::CommandBufferAllocateInfo{
        .commandPool = *pool, .level = vk::CommandBufferLevel::ePrimary, .commandBufferCount = 1});
    vk::CommandBuffer cmd = *cmds[0];
    cmd.begin(vk::CommandBufferBeginInfo{.flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
    record(cmd);
    cmd.end();
    vk::raii::Fence fence(device, vk::FenceCreateInfo{});
    const vk::CommandBufferSubmitInfo cmdInfo{.commandBuffer = cmd};
    queue.submit2(vk::SubmitInfo2{.commandBufferInfoCount = 1, .pCommandBufferInfos = &cmdInfo}, *fence);
    if (device.waitForFences(*fence, VK_TRUE, UINT64_MAX) != vk::Result::eSuccess)
        throw std::runtime_error("submitOnce: fence wait failed");
}

void VkContext::reportDeviceFault() const {
    if (!deviceFault) {
        LOG_ERROR(Vulkan, "device fault: no description (VK_EXT_device_fault not available)");
        return;
    }
    const auto getInfo = reinterpret_cast<PFN_vkGetDeviceFaultInfoEXT>(vkGetDeviceProcAddr(*device, "vkGetDeviceFaultInfoEXT"));
    if (!getInfo) {
        LOG_ERROR(Vulkan, "device fault: vkGetDeviceFaultInfoEXT not found");
        return;
    }
    VkDeviceFaultCountsEXT counts{.sType = VK_STRUCTURE_TYPE_DEVICE_FAULT_COUNTS_EXT};
    if (getInfo(*device, &counts, nullptr) != VK_SUCCESS) {
        LOG_ERROR(Vulkan, "device fault: the driver gave no counts");
        return;
    }
    // The fatal path: allocating here is fine.
    std::vector<VkDeviceFaultAddressInfoEXT> addresses(counts.addressInfoCount);
    std::vector<VkDeviceFaultVendorInfoEXT> vendor(counts.vendorInfoCount);
    counts.vendorBinarySize = 0;  // not requested (deviceFaultVendorBinary off)
    VkDeviceFaultInfoEXT info{.sType = VK_STRUCTURE_TYPE_DEVICE_FAULT_INFO_EXT,
                              .pAddressInfos = addresses.empty() ? nullptr : addresses.data(),
                              .pVendorInfos = vendor.empty() ? nullptr : vendor.data()};
    const VkResult r = getInfo(*device, &counts, &info);
    if (r != VK_SUCCESS && r != VK_INCOMPLETE) {
        LOG_ERROR(Vulkan, "device fault: vkGetDeviceFaultInfoEXT returned %s", vk::to_string(static_cast<vk::Result>(r)).c_str());
        return;
    }
    LOG_ERROR(Vulkan, "device fault: %s", info.description);
    for (std::uint32_t i = 0; i < counts.addressInfoCount; ++i) {
        const VkDeviceFaultAddressInfoEXT& a = addresses[i];
        LOG_ERROR(Vulkan, "device fault address: %s 0x%016llx (precision 0x%llx)",
                  vk::to_string(static_cast<vk::DeviceFaultAddressTypeEXT>(a.addressType)).c_str(),
                  static_cast<unsigned long long>(a.reportedAddress), static_cast<unsigned long long>(a.addressPrecision));
    }
    for (std::uint32_t i = 0; i < counts.vendorInfoCount; ++i)
        LOG_ERROR(Vulkan, "device fault vendor: %s (code 0x%llx, data 0x%llx)", vendor[i].description,
                  static_cast<unsigned long long>(vendor[i].vendorFaultCode),
                  static_cast<unsigned long long>(vendor[i].vendorFaultData));
}

GpuProfiler VkContext::createGpuProfiler() {
#ifdef TRACY_ENABLE
    // Tracy records into this buffer more than once while it synchronizes
    // the clocks, so the pool lets a buffer be reset by beginning it.
    vk::raii::CommandPool pool(device, vk::CommandPoolCreateInfo{
        .flags = vk::CommandPoolCreateFlagBits::eResetCommandBuffer, .queueFamilyIndex = queueFamily});
    vk::raii::CommandBuffers cmds(device, vk::CommandBufferAllocateInfo{
        .commandPool = *pool, .level = vk::CommandBufferLevel::ePrimary, .commandBufferCount = 1});
    PFN_vkGetPhysicalDeviceCalibrateableTimeDomainsEXT domains = nullptr;
    PFN_vkGetCalibratedTimestampsEXT timestamps = nullptr;
    if (calibratedTimestamps) {
        domains = reinterpret_cast<PFN_vkGetPhysicalDeviceCalibrateableTimeDomainsEXT>(
            vkGetInstanceProcAddr(*instance, "vkGetPhysicalDeviceCalibrateableTimeDomainsEXT"));
        timestamps = reinterpret_cast<PFN_vkGetCalibratedTimestampsEXT>(vkGetDeviceProcAddr(*device, "vkGetCalibratedTimestampsEXT"));
    }
    GpuProfiler p = TracyVkContextCalibrated(*physicalDevice, *device, *queue, *cmds[0], domains, timestamps);
    static constexpr char kName[] = "graphics queue";
    TracyVkContextName(p, kName, sizeof kName - 1);
    LOG_INFO(Render, "Tracy GPU zones: on (%s)", calibratedTimestamps ? "calibrated timestamps" : "clocks aligned once at startup");
    return p;
#else
    return nullptr;
#endif
}

void VkContext::destroyGpuProfiler(GpuProfiler p) {
#ifdef TRACY_ENABLE
    if (p) TracyVkDestroy(p);
#else
    (void)p;
#endif
}
