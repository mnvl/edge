// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#pragma once

#include <vulkan/vulkan.h>
#include <map>
#include <tuple>
#include <vector>

namespace edge
{

/// The colour+depth render passes offscreen targets are drawn with, made on first request and kept until the cache
/// goes, one per list of colour formats (none for a target of depth alone) and whether the depth is kept.
class VulkanRenderPassCache {
public:
	/// std::runtime_error when the device can attach none of the depth formats.
	VulkanRenderPassCache(VkDevice device, VkPhysicalDevice physical_device);
	~VulkanRenderPassCache();
	VulkanRenderPassCache(VulkanRenderPassCache const &) = delete;
	VulkanRenderPassCache &operator=(VulkanRenderPassCache const &) = delete;

	/// Depth (and stencil) format of every pass and of the depth images of render targets.
	VkFormat depth_format() const { return depth_format_; }
	/// With @p keep_depth the stencil is stored when the pass ends (a readable depth: RenderTarget::stencil_texture), else it is
	/// thrown away.  The depth is stored either way.  Both are left as a depth attachment when the pass ends.
	VkRenderPass get(VkFormat color_format, bool keep_depth = false);
	/// The pass of these colour attachments, in their order (attachment i, the fragment shader's output i), and the depth after them.
	/// With more than one of @p samples the colours and the depth are images of that many, the colours resolved into
	/// one more attachment each, after the depth.  With @p load_color the colours (or their samples), with @p load_depth the depth,
	/// are what was there instead of cleared (the stencil is cleared either way); such a pass is compatible with the clearing one,
	/// whose framebuffers and pipelines it takes.
	VkRenderPass get(std::vector<VkFormat> const &color_formats, bool keep_depth, int samples = 1, bool load_color = false,
		bool load_depth = false);

private:
	VkDevice device_;
	VkFormat depth_format_;
	std::map<std::tuple<std::vector<VkFormat>, bool, int, bool, bool>, VkRenderPass> passes_;
};

}
