// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#pragma once

#include <vulkan/vulkan.h>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct VmaAllocator_T;
struct VmaAllocation_T;

namespace edge
{

/// A buffer and its share of the device's memory (VulkanMemory::create_buffer); all null for none.
struct VulkanBuffer
{
	VkBuffer buffer = VK_NULL_HANDLE;
	VmaAllocation_T *allocation = nullptr;
	void *mapped = nullptr;                      // where the host writes and reads it, for as long as it lives: of host-visible memory asked for
	VkMemoryPropertyFlags properties = 0;        // of the memory it lies in
};

/// An image and its share of the device's memory (VulkanMemory::create_image); all null for none.
struct VulkanImage
{
	VkImage image = VK_NULL_HANDLE;
	VmaAllocation_T *allocation = nullptr;
	VkMemoryPropertyFlags properties = 0;
};

/// The memory of a device: every buffer and image edge makes lies in blocks it takes from the driver by BLOCK bytes, not each in an
/// allocation of its own.  A driver whose device memory is nearly full takes milliseconds for each allocation, large or small (a Steam
/// Deck's 1 GB: a level's thousands were seconds of its load), and the specification promises no more than 4096 of them.
///
/// The Vulkan Memory Allocator (AMD's, MIT) does the sharing out: alignment, bufferImageGranularity, memory of its own for what is
/// larger than half a block or what the driver asks it for (VK_KHR_dedicated_allocation).  No header of edge's includes it.
///
/// Any thread may make and destroy, several at once.  Nothing is waited for: what a frame may still read is destroyed by the one who
/// knows the frames (VulkanRenderer::destroy_buffer, ~VulkanTexture).
class VulkanMemory
{
public:
	/// What the driver is asked for at a time.  (The first blocks of a kind are smaller: an eighth, a quarter, a half.)
	static constexpr VkDeviceSize BLOCK = VkDeviceSize(32) << 20;

	/// @p dedicated: VK_KHR_get_memory_requirements2 and VK_KHR_dedicated_allocation are on the device.  @p heap_limits: no more than so
	/// many bytes of each heap (VK_WHOLE_SIZE: no limit), as if the device had no more; empty for none (std::invalid_argument for a number
	/// other than the device's heaps).
	VulkanMemory(VkInstance instance, VkPhysicalDevice physical_device, VkDevice device, bool dedicated,
		std::vector<VkDeviceSize> const &heap_limits = {});
	/// All that was made of it is destroyed before.
	~VulkanMemory();
	VulkanMemory(VulkanMemory const &) = delete;
	VulkanMemory &operator=(VulkanMemory const &) = delete;

	/// A buffer of @p size bytes in memory with all of @p required, with @p preferred too where the device has such.  Of the types that
	/// fit alike, the first in the driver's order, which is its order of speed.  VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT in @p required is
	/// where it goes for as long as there is room: when the device's own memory is full, the host's is taken, slower to draw from (a
	/// warning, once).  Host-visible memory is asked for coherent (std::logic_error else: nothing here flushes) and is mapped.
	/// vulkan_error, which names @p what and the bytes, when no memory is left.
	VulkanBuffer create_buffer(char const *what, VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags required,
		VkMemoryPropertyFlags preferred);
	/// An image of @p info in the device's own memory, the host's when that is full; vulkan_error as create_buffer()'s.
	VulkanImage create_image(char const *what, VkImageCreateInfo const &info);

	/// Destroys it and gives its share back, and leaves it null; nothing for a null one.
	void destroy(VulkanBuffer &buffer);
	void destroy(VulkanImage &image);

	/// How much the driver has given and how much of it is in use.
	struct Usage
	{
		VkDeviceSize held = 0;            // bytes of blocks
		VkDeviceSize used = 0;            // bytes of buffers and images in them
		std::size_t blocks = 0;           // allocations of the driver's
		std::size_t allocations = 0;      // buffers and images
	};
	Usage usage() const;

private:
	VkMemoryPropertyFlags settle(char const *what, VmaAllocation_T *allocation, bool wants_device);
	[[noreturn]] void refuse(std::string const &what, VkResult result) const;

	VmaAllocator_T *allocator_ = nullptr;
};

/// The size of the largest heap the host can write to directly (memory both host-visible and host-coherent): what a budget for such
/// memory is a share of.
VkDeviceSize host_heap_size(VkPhysicalDevice physical_device);

}
