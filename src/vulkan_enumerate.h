// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#pragma once

#include <cstdint>
#include <vector>
#include <vulkan/vulkan.h>

#include "vulkan_error.h"

namespace edge
{

/// The list a Vulkan two-call query returns: `query(&count, nullptr)` for the count, then `query(&count, data)` to fill that many.  The list can
/// grow between the two calls (a surface's formats while the compositor is busy, an instance's layers): the fill then answers VK_INCOMPLETE,
/// and the pair is made again, up to `attempts` times.  A list that shrank is cut to the count the fill wrote.  A failing call, or VK_INCOMPLETE
/// on every attempt, throws vulkan_error naming `operation`: never a short or padded list.
template <typename T, typename Query>
std::vector<T> vk_enumerate(Query &&query, char const *operation, int attempts = 8)
{
	std::vector<T> out;
	for (int attempt = 0; attempt < attempts; ++attempt)
	{
		uint32_t count = 0;
		check_vk_result(query(&count, static_cast<T *>(nullptr)), operation);
		out.resize(count);
		if (count == 0)
		{
			return out;
		}
		VkResult const filled = query(&count, out.data());
		if (filled == VK_INCOMPLETE)
		{
			continue;
		}
		check_vk_result(filled, operation);
		out.resize(count);
		return out;
	}
	throw vulkan_error(operation, VK_INCOMPLETE);
}

}
