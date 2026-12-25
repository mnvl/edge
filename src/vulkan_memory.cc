// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#include "vulkan_memory.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <stdexcept>

#include "vulkan_memory_vma.h"
#include <vk_mem_alloc.h>

#include "log.h"
#include "vulkan_error.h"

namespace edge
{

VulkanMemory::VulkanMemory(VkInstance instance, VkPhysicalDevice physical_device, VkDevice device, bool dedicated,
	std::vector<VkDeviceSize> const &heap_limits)
{
	VkPhysicalDeviceMemoryProperties properties;
	vkGetPhysicalDeviceMemoryProperties(physical_device, &properties);
	if (!heap_limits.empty() && heap_limits.size() != properties.memoryHeapCount)
	{
		throw std::invalid_argument(std::to_string(heap_limits.size()) + " limits for " + std::to_string(properties.memoryHeapCount) + " memory heaps");
	}

	VmaVulkanFunctions functions;
	std::memset(&functions, 0, sizeof(functions));
	functions.vkGetInstanceProcAddr = vkGetInstanceProcAddr;
	functions.vkGetDeviceProcAddr = vkGetDeviceProcAddr;
	VmaAllocatorCreateInfo info;
	std::memset(&info, 0, sizeof(info));
	info.flags = dedicated ? VMA_ALLOCATOR_CREATE_KHR_DEDICATED_ALLOCATION_BIT : 0;
	info.physicalDevice = physical_device;
	info.device = device;
	info.instance = instance;
	info.vulkanApiVersion = VK_API_VERSION_1_0;
	info.preferredLargeHeapBlockSize = BLOCK;
	info.pHeapSizeLimit = heap_limits.empty() ? nullptr : heap_limits.data();
	info.pVulkanFunctions = &functions;
	check_vk_result(vmaCreateAllocator(&info, &allocator_), "vmaCreateAllocator");
}

VulkanMemory::~VulkanMemory()
{
	vmaDestroyAllocator(allocator_);
}

VulkanBuffer VulkanMemory::create_buffer(char const *what, VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags required,
	VkMemoryPropertyFlags preferred)
{
	bool const host = (required & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) != 0;
	if (host && !(required & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))
	{
		throw std::logic_error(std::string(what) + ": host-visible memory that is not coherent, which nothing here flushes");
	}
	VkBufferCreateInfo buffer_info;
	std::memset(&buffer_info, 0, sizeof(buffer_info));
	buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	buffer_info.size = size;
	buffer_info.usage = usage;
	buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

	// (the device's own memory is wished for, not required: the allocator goes on to the next heap when it is full)
	VmaAllocationCreateInfo wanted;
	std::memset(&wanted, 0, sizeof(wanted));
	wanted.usage = VMA_MEMORY_USAGE_UNKNOWN;
	wanted.requiredFlags = required & ~VkMemoryPropertyFlags(VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
	wanted.preferredFlags = preferred | (required & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
	wanted.flags = host ? VMA_ALLOCATION_CREATE_MAPPED_BIT : 0;

	VulkanBuffer made;
	VmaAllocationInfo info;
	std::memset(&info, 0, sizeof(info));
	VkResult const result = vmaCreateBuffer(allocator_, &buffer_info, &wanted, &made.buffer, &made.allocation, &info);
	if (result != VK_SUCCESS)
	{
		refuse(std::string(what) + " of " + std::to_string(size) + " bytes", result);
	}
	made.mapped = info.pMappedData;
	made.properties = settle(what, made.allocation, (required & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) != 0);
	return made;
}

VulkanImage VulkanMemory::create_image(char const *what, VkImageCreateInfo const &image_info)
{
	VmaAllocationCreateInfo wanted;
	std::memset(&wanted, 0, sizeof(wanted));
	wanted.usage = VMA_MEMORY_USAGE_UNKNOWN;
	wanted.preferredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;

	VulkanImage made;
	VkResult const result = vmaCreateImage(allocator_, &image_info, &wanted, &made.image, &made.allocation, nullptr);
	if (result != VK_SUCCESS)
	{
		refuse(std::string(what) + " of " + std::to_string(image_info.extent.width) + "x" + std::to_string(image_info.extent.height) + " texels, "
			+ std::to_string(image_info.arrayLayers) + " layers, " + std::to_string(image_info.mipLevels) + " levels, format "
			+ std::to_string(image_info.format), result);
	}
	made.properties = settle(what, made.allocation, true);
	return made;
}

VkMemoryPropertyFlags VulkanMemory::settle(char const *what, VmaAllocation allocation, bool wants_device)
{
	VkMemoryPropertyFlags properties = 0;
	vmaGetAllocationMemoryProperties(allocator_, allocation, &properties);
	if (wants_device && !(properties & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
	{
		static std::atomic<bool> said{false};
		if (!said.exchange(true))
		{
			EDGE_LOG_WARN("the device's own memory is full ({} MB held): {} goes to the host's, slower to draw from, and so may more",
				usage().held >> 20, what);
		}
	}
	return properties;
}

void VulkanMemory::refuse(std::string const &what, VkResult result) const
{
	Usage const now = usage();
	throw vulkan_error(("no memory for " + what + " (" + std::to_string(now.held >> 20) + " MB held, " + std::to_string(now.used >> 20)
		+ " MB of it used)").c_str(), result);
}

void VulkanMemory::destroy(VulkanBuffer &buffer)
{
	vmaDestroyBuffer(allocator_, buffer.buffer, buffer.allocation);
	buffer = VulkanBuffer();
}

void VulkanMemory::destroy(VulkanImage &image)
{
	vmaDestroyImage(allocator_, image.image, image.allocation);
	image = VulkanImage();
}

VulkanMemory::Usage VulkanMemory::usage() const
{
	VmaBudget budgets[VK_MAX_MEMORY_HEAPS];
	std::memset(budgets, 0, sizeof(budgets));
	vmaGetHeapBudgets(allocator_, budgets);
	Usage usage;
	for (VmaBudget const &budget : budgets)
	{
		usage.held += budget.statistics.blockBytes;
		usage.used += budget.statistics.allocationBytes;
		usage.blocks += budget.statistics.blockCount;
		usage.allocations += budget.statistics.allocationCount;
	}
	return usage;
}

VkDeviceSize host_heap_size(VkPhysicalDevice physical_device)
{
	VkPhysicalDeviceMemoryProperties properties;
	vkGetPhysicalDeviceMemoryProperties(physical_device, &properties);
	VkMemoryPropertyFlags const wanted = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
	VkDeviceSize largest = 0;
	for (uint32_t i = 0; i < properties.memoryTypeCount; ++i)
	{
		if ((properties.memoryTypes[i].propertyFlags & wanted) == wanted)
		{
			largest = std::max(largest, properties.memoryHeaps[properties.memoryTypes[i].heapIndex].size);
		}
	}
	if (largest == 0)
	{
		throw std::runtime_error("the Vulkan device has no memory the host can write to");      // (the specification promises some)
	}
	return largest;
}

}
