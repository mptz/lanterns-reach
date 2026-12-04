#pragma once
// VMA buffers: host-visible and persistently mapped (HostBuffer: staging,
// per-frame data), and device-local (DeviceBuffer: the mesh pool).

#include <cstring>
#include <stdexcept>
#include <utility>

#include "vk_context.h"

// How the host uses a buffer: Random (read and write, readbacks included) or
// SequentialWrite (written once, in order, never read: staging blocks, which
// may then sit in write-combined memory).
enum class HostAccess { Random, SequentialWrite };

class HostBuffer {
public:
    HostBuffer(VkContext& ctx, vk::DeviceSize size, vk::BufferUsageFlags usage, HostAccess access = HostAccess::Random)
        : allocator_(ctx.allocator.get()), device_(*ctx.device) {
        const VkBufferCreateInfo bci = vk::BufferCreateInfo{.size = size, .usage = usage};
        VmaAllocationCreateInfo aci{};
        aci.usage = VMA_MEMORY_USAGE_AUTO;
        aci.flags = (access == HostAccess::Random ? VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT
                                                  : VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT) |
                    VMA_ALLOCATION_CREATE_MAPPED_BIT;
        VmaAllocationInfo info{};
        VkBuffer raw = VK_NULL_HANDLE;
        if (vmaCreateBuffer(allocator_, &bci, &aci, &raw, &allocation_, &info) != VK_SUCCESS)
            throw std::runtime_error("vmaCreateBuffer failed");
        buffer_ = raw;
        mapped_ = info.pMappedData;
    }
    HostBuffer(const HostBuffer&) = delete;
    HostBuffer& operator=(const HostBuffer&) = delete;
    HostBuffer(HostBuffer&& o) noexcept
        : allocator_(std::exchange(o.allocator_, VK_NULL_HANDLE)), device_(o.device_), buffer_(std::exchange(o.buffer_, {})),
          allocation_(std::exchange(o.allocation_, VK_NULL_HANDLE)), mapped_(std::exchange(o.mapped_, nullptr)) {}
    ~HostBuffer() {
        if (allocator_ && buffer_) vmaDestroyBuffer(allocator_, buffer_, allocation_);
    }

    void write(const void* data, std::size_t bytes) {
        std::memcpy(mapped_, data, bytes);
        vmaFlushAllocation(allocator_, allocation_, 0, bytes);  // no-op on coherent memory
    }
    // Host reads of device writes (readbacks): call after the writing
    // submission's fence has signalled.
    void read(void* out, std::size_t bytes) {
        vmaInvalidateAllocation(allocator_, allocation_, 0, bytes);  // no-op on coherent memory
        std::memcpy(out, mapped_, bytes);
    }
    // Makes device writes visible to host reads through mapped() (a no-op on
    // coherent memory); after the writing submission's fence, as read().
    void invalidate(std::size_t bytes) { vmaInvalidateAllocation(allocator_, allocation_, 0, bytes); }
    vk::Buffer get() const { return buffer_; }
    void* mapped() const { return mapped_; }
    std::uint32_t memoryType() const {
        VmaAllocationInfo info{};
        vmaGetAllocationInfo(allocator_, allocation_, &info);
        return info.memoryType;
    }
    // Makes host writes made through mapped() visible to the device (a no-op
    // on coherent memory).
    void flush(std::size_t bytes) { vmaFlushAllocation(allocator_, allocation_, 0, bytes); }
    // The buffer's device address (created with eShaderDeviceAddress usage).
    std::uint64_t address() const {
        const VkBufferDeviceAddressInfo info{.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, .buffer = buffer_};
        return vkGetBufferDeviceAddress(device_, &info);
    }

private:
    VmaAllocator allocator_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    vk::Buffer buffer_;
    VmaAllocation allocation_ = VK_NULL_HANDLE;
    void* mapped_ = nullptr;
};

// Device-local VMA buffer, not host-visible (v0.2.6): written only by GPU
// copies (from staging), read by shaders through its device address.
class DeviceBuffer {
public:
    DeviceBuffer(VkContext& ctx, vk::DeviceSize size, vk::BufferUsageFlags usage)
        : allocator_(ctx.allocator.get()), device_(*ctx.device) {
        const VkBufferCreateInfo bci = vk::BufferCreateInfo{.size = size, .usage = usage};
        VmaAllocationCreateInfo aci{};
        aci.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
        VkBuffer raw = VK_NULL_HANDLE;
        if (vmaCreateBuffer(allocator_, &bci, &aci, &raw, &allocation_, nullptr) != VK_SUCCESS)
            throw std::runtime_error("vmaCreateBuffer (device-local) failed");
        buffer_ = raw;
    }
    DeviceBuffer(const DeviceBuffer&) = delete;
    DeviceBuffer& operator=(const DeviceBuffer&) = delete;
    ~DeviceBuffer() {
        if (allocator_ && buffer_) vmaDestroyBuffer(allocator_, buffer_, allocation_);
    }
    vk::Buffer get() const { return buffer_; }
    std::uint32_t memoryType() const {
        VmaAllocationInfo info{};
        vmaGetAllocationInfo(allocator_, allocation_, &info);
        return info.memoryType;
    }
    std::uint64_t address() const {
        const VkBufferDeviceAddressInfo info{.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, .buffer = buffer_};
        return vkGetBufferDeviceAddress(device_, &info);
    }

private:
    VmaAllocator allocator_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    vk::Buffer buffer_;
    VmaAllocation allocation_ = VK_NULL_HANDLE;
};
