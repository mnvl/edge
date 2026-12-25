// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#include <cstring>
#include <stdexcept>
#include <string>

#include "vulkan_renderer.h"
#include "vulkan_vertex_buffer.h"

namespace edge
{

namespace
{

}

VulkanVertexBuffer::VulkanVertexBuffer(std::shared_ptr<VulkanRenderer> const &renderer, size_t size, VertexTraits const *traits):
	context_(renderer->device_context()),
	clone_(size),
	traits_(traits)
{
	VkDeviceSize const allocation_size = size > 0 ? static_cast<VkDeviceSize>(size) : 1;

	// The GPU reads vertex attributes for every vertex of every draw of every
	// pass.  In host memory that traffic crosses PCIe each time — on a discrete
	// GPU it dominates the frame and is entirely resolution-independent — so
	// the buffer the GPU reads lives in device-local memory, written through
	// the renderer's staging arena by do_unlock() (the end of a write()).
	buffer_ = context_->memory().create_buffer("a vertex buffer", allocation_size,
		VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
}

VulkanVertexBuffer::~VulkanVertexBuffer()
{
	if (context_->has_renderer())
	{
		// a deferred upload still holds both handles, and a frame the GPU has not drawn may read them: the renderer lets them go
		VulkanRenderer &renderer = context_->require_renderer();
		renderer.cancel_buffer_uploads(buffer_.buffer);
		renderer.destroy_buffer(buffer_);
	}
	else
	{
		// the renderer is gone, and with it every frame and upload (it waited for the device to be idle): only the device is left
		context_->memory().destroy(buffer_);
	}
}

const void *VulkanVertexBuffer::do_lock() const
{
	return clone_.empty() ? nullptr : &clone_[0];
}

void VulkanVertexBuffer::do_unlock() const
{
}

void *VulkanVertexBuffer::do_lock(bool discard)
{
	(void)discard;
	return clone_.empty() ? nullptr : &clone_[0];
}

void VulkanVertexBuffer::do_unlock()
{
	if (clone_.empty())
	{
		return;
	}

	context_->require_renderer().upload_to_buffer(buffer_.buffer, &clone_[0], clone_.size());
}

size_t VulkanVertexBuffer::size() const
{
	return clone_.size();
}





}
