// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

// Where buffers and images lie: many in one block of the device's memory (a call to the driver for each costs a load seconds once the
// memory is nearly full), none over another, and an error that names what was asked for when there is no more.

#include <boost/test/unit_test.hpp>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "test_vulkan_fixture.h"
#include "texture.h"
#include "vertex.h"
#include "vertex_buffer.h"
#include "vertex_traits.h"
#include "vulkan_device_context.h"
#include "vulkan_error.h"
#include "vulkan_memory.h"

using namespace edge;

namespace
{

VkDeviceSize const MB = VkDeviceSize(1) << 20;
VkMemoryPropertyFlags const HOST = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

struct Fixture: VulkanFixture
{
	Fixture() { BOOST_REQUIRE_MESSAGE(renderer, error); }
	VulkanDeviceContext const &context() const { return *renderer->device_context(); }
	VkPhysicalDeviceMemoryProperties types() const
	{
		VkPhysicalDeviceMemoryProperties p;
		vkGetPhysicalDeviceMemoryProperties(context().physical_device(), &p);
		return p;
	}
	/// Memory of its own on the renderer's device, its heaps no larger than @p limit gives (by heap; none: as they are).
	std::unique_ptr<VulkanMemory> memory(std::vector<VkDeviceSize> const &limits = {}) const
	{
		return std::make_unique<VulkanMemory>(context().instance(), context().physical_device(), context().device(), false, limits);
	}
};

VkImageCreateInfo image_info(uint32_t side, VkFormat format = VK_FORMAT_R8G8B8A8_UNORM)
{
	VkImageCreateInfo info;
	std::memset(&info, 0, sizeof(info));
	info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
	info.imageType = VK_IMAGE_TYPE_2D;
	info.extent = {side, side, 1};
	info.mipLevels = info.arrayLayers = 1;
	info.format = format;
	info.tiling = VK_IMAGE_TILING_OPTIMAL;
	info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	info.samples = VK_SAMPLE_COUNT_1_BIT;
	return info;
}

}

BOOST_AUTO_TEST_SUITE(vulkan_memory)

BOOST_FIXTURE_TEST_CASE(a_thousand_small_buffers_take_a_few_blocks, Fixture)
{
	auto const m = memory();
	std::vector<VulkanBuffer> buffers;
	for (int i = 0; i < 1000; ++i)
		buffers.push_back(m->create_buffer("a small one", 64 << 10, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0));
	VulkanMemory::Usage const usage = m->usage();
	BOOST_CHECK_EQUAL(usage.allocations, 1000u);
	BOOST_CHECK_LE(usage.blocks, 8u);
	BOOST_CHECK_GE(usage.used, VkDeviceSize(1000) * (64 << 10));
	BOOST_CHECK_GE(usage.held, usage.used);
	BOOST_CHECK_LE(usage.held, usage.used + 2 * VulkanMemory::BLOCK);
	for (VulkanBuffer &b : buffers)
		m->destroy(b);
	BOOST_CHECK_EQUAL(m->usage().allocations, 0u);
	BOOST_CHECK_EQUAL(m->usage().used, 0u);
}

// (what a level gives back is there for the next level: the memory held does not grow with levels played)
BOOST_FIXTURE_TEST_CASE(memory_given_back_is_used_again, Fixture)
{
	auto const m = memory();
	std::mt19937 random(7);
	VkDeviceSize most = 0;
	for (int level = 0; level < 12; ++level)
	{
		std::vector<VulkanBuffer> buffers;
		std::vector<VulkanImage> images;
		for (int i = 0; i < 60; ++i)
		{
			buffers.push_back(m->create_buffer("geometry", 1 + random() % (512 << 10), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0));
			images.push_back(m->create_image("a picture", image_info(1 + random() % 400)));
		}
		if (level == 1)
			most = m->usage().held;
		if (level > 1)
			BOOST_CHECK_LE(m->usage().held, most + VulkanMemory::BLOCK);
		std::shuffle(buffers.begin(), buffers.end(), random);
		for (VulkanBuffer &b : buffers)
			m->destroy(b);
		for (VulkanImage &i : images)
			m->destroy(i);
	}
	BOOST_CHECK_EQUAL(m->usage().used, 0u);
}

// Each its own bytes: written all, then read all.
BOOST_FIXTURE_TEST_CASE(no_mapped_buffer_lies_over_another, Fixture)
{
	auto const m = memory();
	std::mt19937 random(1);
	std::vector<VulkanBuffer> buffers;
	std::vector<std::size_t> sizes;
	auto const fill = [&](std::size_t i) { std::memset(buffers[i].mapped, int(i % 251) + 1, sizes[i]); };
	for (std::size_t i = 0; i < 400; ++i)
	{
		sizes.push_back(1 + random() % 100000);
		buffers.push_back(m->create_buffer("bytes", sizes[i], i % 2 ? VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT : VK_BUFFER_USAGE_TRANSFER_SRC_BIT, HOST, 0));
		BOOST_REQUIRE(buffers[i].mapped);
		BOOST_REQUIRE_EQUAL(buffers[i].properties & HOST, HOST);
		fill(i);
	}
	// every third given back and made again of another size, in the holes
	for (std::size_t i = 0; i < 400; i += 3)
		m->destroy(buffers[i]);
	for (std::size_t i = 0; i < 400; i += 3)
	{
		sizes[i] = 1 + random() % 100000;
		buffers[i] = m->create_buffer("bytes", sizes[i], VK_BUFFER_USAGE_TRANSFER_SRC_BIT, HOST, 0);
		fill(i);
	}
	for (std::size_t i = 0; i < 400; ++i)
	{
		char const *const bytes = static_cast<char const *>(buffers[i].mapped);
		BOOST_REQUIRE_MESSAGE(std::all_of(bytes, bytes + sizes[i], [&](char b) { return static_cast<unsigned char>(b) == i % 251 + 1; }), "buffer " << i);
		m->destroy(buffers[i]);
	}
}

// The type is the one a program takes that reads the driver's list itself: the first with all that is wanted, the preferred bits first.
BOOST_FIXTURE_TEST_CASE(the_memory_has_what_was_asked_of_it, Fixture)
{
	auto const m = memory();
	VkPhysicalDeviceMemoryProperties const p = types();
	bool cached = false;
	for (uint32_t i = 0; i < p.memoryTypeCount; ++i)
		cached = cached || (p.memoryTypes[i].propertyFlags & (HOST | VK_MEMORY_PROPERTY_HOST_CACHED_BIT)) == (HOST | VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
	VulkanBuffer gpu = m->create_buffer("gpu", 1000, VK_BUFFER_USAGE_INDEX_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
	VulkanBuffer read = m->create_buffer("read back", 1000, VK_BUFFER_USAGE_TRANSFER_DST_BIT, HOST, VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
	VulkanImage image = m->create_image("image", image_info(64));
	BOOST_CHECK(gpu.properties & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
	BOOST_CHECK(image.properties & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
	BOOST_CHECK_EQUAL(read.properties & HOST, HOST);
	BOOST_CHECK_EQUAL((read.properties & VK_MEMORY_PROPERTY_HOST_CACHED_BIT) != 0, cached);
	m->destroy(gpu);
	m->destroy(read);
	m->destroy(image);
	BOOST_CHECK(gpu.buffer == VK_NULL_HANDLE);
	BOOST_CHECK(gpu.allocation == nullptr);
	BOOST_CHECK(image.image == VK_NULL_HANDLE);
	m->destroy(gpu);       // (again is nothing)
	m->destroy(image);
	BOOST_CHECK_EQUAL(m->usage().allocations, 0u);
}

BOOST_FIXTURE_TEST_CASE(when_all_memory_is_taken_the_error_names_what_was_asked_for, Fixture)
{
	auto const m = memory(std::vector<VkDeviceSize>(types().memoryHeapCount, 32 * MB));
	std::vector<VulkanBuffer> buffers;
	bool refused = false;
	for (int i = 0; i < 1000 && !refused; ++i)
	{
		try
		{
			buffers.push_back(m->create_buffer("the seventh wall", 3 * MB, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0));
		}
		catch (vulkan_error const &e)
		{
			refused = true;
			std::string const what = e.what();
			BOOST_CHECK_MESSAGE(what.find("the seventh wall") != std::string::npos, what);
			BOOST_CHECK_MESSAGE(what.find(std::to_string(3 * MB)) != std::string::npos, what);
			BOOST_CHECK_MESSAGE(e.result() == VK_ERROR_OUT_OF_DEVICE_MEMORY || e.result() == VK_ERROR_OUT_OF_HOST_MEMORY, what);
		}
	}
	BOOST_REQUIRE(refused);
	BOOST_CHECK_GE(buffers.size(), 5u);
	BOOST_CHECK_THROW(m->create_image("a picture too many", image_info(2048)), vulkan_error);
	// what is given back can be had again: the refusal broke nothing
	m->destroy(buffers.back());
	buffers.back() = m->create_buffer("again", 3 * MB, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
	for (VulkanBuffer &b : buffers)
		m->destroy(b);
}

// A graphics card whose own memory is full still has the host's, slower: a level that does not fit is drawn slowly, not refused.
BOOST_FIXTURE_TEST_CASE(a_full_device_heap_falls_to_the_next, Fixture)
{
	VkPhysicalDeviceMemoryProperties const p = types();
	std::vector<VkDeviceSize> limits(p.memoryHeapCount, VK_WHOLE_SIZE);
	bool another = false;
	for (uint32_t i = 0; i < p.memoryHeapCount; ++i)
	{
		if (p.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
			limits[i] = 16 * MB;
		else
			another = true;
	}
	auto const m = memory(limits);
	std::vector<VulkanBuffer> buffers;
	auto const take = [&] { buffers.push_back(m->create_buffer("wall", 3 * MB, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0)); };
	if (another)
	{
		for (int i = 0; i < 40; ++i)
			take();
		BOOST_CHECK(buffers.front().properties & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		BOOST_CHECK(!(buffers.back().properties & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT));
	}
	else       // (one heap for all, as lavapipe's: there is no next)
	{
		BOOST_CHECK_THROW(for (int i = 0; i < 40; ++i) take(), vulkan_error);
	}
	// host memory asked for is host memory, whatever is full
	VulkanBuffer host = m->create_buffer("host", 1000, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, HOST, 0);
	BOOST_CHECK(host.mapped);
	m->destroy(host);
	for (VulkanBuffer &b : buffers)
		m->destroy(b);
}

BOOST_FIXTURE_TEST_CASE(one_larger_than_a_block_has_memory_of_its_own_and_gives_it_back, Fixture)
{
	auto const m = memory();
	VulkanBuffer small = m->create_buffer("small", 1000, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
	VulkanMemory::Usage const before = m->usage();
	VulkanBuffer large = m->create_buffer("large", 150 * MB, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
	BOOST_CHECK_GE(m->usage().held, before.held + 150 * MB);
	BOOST_CHECK_LE(m->usage().held, before.held + 151 * MB);
	m->destroy(large);
	BOOST_CHECK_EQUAL(m->usage().held, before.held);
	m->destroy(small);
}

BOOST_FIXTURE_TEST_CASE(threads_make_and_give_back_at_once, Fixture)
{
	auto const m = memory();
	std::vector<std::thread> threads;
	std::vector<int> wrong(4, 0);
	for (int t = 0; t < 4; ++t)
		threads.emplace_back([&, t] {
			std::mt19937 random(static_cast<unsigned>(t));
			for (int i = 0; i < 200; ++i)
			{
				std::size_t const size = 1 + random() % 50000;
				VulkanBuffer a = m->create_buffer("a thread's", size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, HOST, 0);
				std::memset(a.mapped, t + 1, size);
				VulkanImage b = m->create_image("a thread's", image_info(1 + random() % 64));
				char const *const bytes = static_cast<char const *>(a.mapped);
				wrong[static_cast<std::size_t>(t)] += !std::all_of(bytes, bytes + size, [&](char c) { return c == t + 1; });
				m->destroy(a);
				m->destroy(b);
			}
		});
	for (std::thread &t : threads)
		t.join();
	for (int const w : wrong)
		BOOST_CHECK_EQUAL(w, 0);
	BOOST_CHECK_EQUAL(m->usage().allocations, 0u);
}

// The renderer's own: its buffers and textures share blocks, and let go of their share (once no frame can read it).
BOOST_FIXTURE_TEST_CASE(a_renderers_textures_and_buffers_share_blocks, Fixture)
{
	VulkanRenderer::MemoryUsage const before = renderer->memory_usage();
	{
		std::vector<std::shared_ptr<Texture>> textures;
		std::vector<std::shared_ptr<VertexBuffer>> buffers;
		for (int i = 0; i < 200; ++i)
		{
			textures.push_back(renderer->create_texture(64, 64, PixelFormat::A8R8G8B8, TextureUsage()));
			buffers.push_back(renderer->create_vertex_buffer(VertexTraits::of<VERTEX_PT>(), 5000));
		}
		VulkanRenderer::MemoryUsage const full = renderer->memory_usage();
		BOOST_CHECK_GE(full.used, before.used + 200u * 64 * 64 * 4);
		BOOST_CHECK_GE(full.held, full.used);
		BOOST_CHECK_GE(full.allocations, before.allocations + 400);
		BOOST_CHECK_LE(full.blocks, before.blocks + 4);
	}
	renderer->begin_frame();
	renderer->finish_frame();
	BOOST_CHECK_EQUAL(renderer->memory_usage().allocations, before.allocations);
}

// Python lets them go in any order: a texture and a buffer kept after their renderer still have the device's memory.
BOOST_AUTO_TEST_CASE(what_outlives_its_renderer_still_gives_its_memory_back)
{
	VulkanFixture f;
	BOOST_REQUIRE_MESSAGE(f.renderer, f.error);
	std::weak_ptr<VulkanDeviceContext> const device = f.renderer->device_context();
	std::shared_ptr<Texture> texture = f.renderer->create_texture(64, 64, PixelFormat::A8R8G8B8, TextureUsage());
	std::shared_ptr<VertexBuffer> buffer = f.renderer->create_vertex_buffer(VertexTraits::of<VERTEX_PT>(), 5000);
	f.renderer.reset();
	BOOST_REQUIRE(!device.expired());
	BOOST_CHECK_EQUAL(device.lock()->memory().usage().allocations > 0, true);
	texture.reset();
	BOOST_CHECK_EQUAL(device.lock()->memory().usage().allocations, 1u);
	buffer.reset();
	BOOST_CHECK(device.expired());
}

BOOST_AUTO_TEST_SUITE_END()
