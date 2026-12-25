// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

// What the renderer's image barriers wait for, judged from the barriers themselves: a driver may wait for more than it is asked, so that a
// barrier too weak shows in no picture on it, and does on another.  The descriptor sets show every texture to the vertex shader and to the
// fragment shader, so:
//  - a barrier that gives an image to the shaders names both stages, and the reads of both;
//  - a barrier that takes from them an image they had waits for both, also where the image's texels are not kept (from UNDEFINED): the
//    frames submitted may be reading it.
//
// vkCmdPipelineBarrier is this file's in the whole test program: it notes the image barriers while a Spy lives, and calls the loader's.

#include <boost/test/unit_test.hpp>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include <vulkan/vulkan.h>

#include "pixel.h"
#include "render_target.h"
#include "test_vulkan_fixture.h"
#include "texture.h"
#include "vulkan_renderer.h"

namespace
{

struct Noted
{
	VkPipelineStageFlags from, to;
	VkImageMemoryBarrier barrier;
};

std::mutex noting;
std::vector<Noted> *noted = nullptr;

/// The image barriers recorded while it lives.
struct Spy
{
	std::vector<Noted> seen;
	Spy()
	{
		std::lock_guard<std::mutex> const lock(noting);
		noted = &seen;
	}
	~Spy()
	{
		std::lock_guard<std::mutex> const lock(noting);
		noted = nullptr;
	}
	Spy(Spy const &) = delete;
	Spy &operator=(Spy const &) = delete;
};

}

extern "C" VKAPI_ATTR void VKAPI_CALL vkCmdPipelineBarrier(VkCommandBuffer command_buffer, VkPipelineStageFlags from, VkPipelineStageFlags to,
	VkDependencyFlags flags, uint32_t memory_count, VkMemoryBarrier const *memory, uint32_t buffer_count, VkBufferMemoryBarrier const *buffers,
	uint32_t image_count, VkImageMemoryBarrier const *images)
{
	static PFN_vkCmdPipelineBarrier const loaders = reinterpret_cast<PFN_vkCmdPipelineBarrier>(dlsym(RTLD_NEXT, "vkCmdPipelineBarrier"));
	if (!loaders)
		std::abort();      // (nothing thrown from here would be the test's)
	{
		std::lock_guard<std::mutex> const lock(noting);
		if (noted)
			for (uint32_t i = 0; i < image_count; ++i)
				noted->push_back({from, to, images[i]});
	}
	loaders(command_buffer, from, to, flags, memory_count, memory, buffer_count, buffers, image_count, images);
}

using namespace edge;

namespace
{

VkPipelineStageFlags const BOTH = VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
int const SIDE = 16;

/// The rule above over the barriers noted, in the order they were recorded: how many images were given to the shaders, how many taken from them.
std::pair<int, int> check(std::vector<Noted> const &seen, std::string const &what)
{
	int given = 0, taken = 0;
	std::map<std::pair<VkImage, uint32_t>, bool> shaders_have;      // (an image's level)
	for (Noted const &n : seen)
	{
		VkImageMemoryBarrier const &b = n.barrier;
		bool had = false;
		for (uint32_t level = 0; level < b.subresourceRange.levelCount; ++level)
		{
			bool &has = shaders_have[{b.image, b.subresourceRange.baseMipLevel + level}];
			had = had || has;
			has = b.newLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		}
		if (had)
		{
			++taken;
			BOOST_CHECK_MESSAGE((n.from & BOTH) == BOTH, what << ": an image is taken from the shaders with a wait for stages " << n.from << " alone, into layout " << b.newLayout);
		}
		if (b.newLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
		{
			++given;
			BOOST_CHECK_MESSAGE((n.to & BOTH) == BOTH && (b.dstAccessMask & VK_ACCESS_SHADER_READ_BIT),
				what << ": an image is given to the shaders of stages " << n.to << " alone, from layout " << b.oldLayout);
		}
	}
	return {given, taken};
}

void fill(Texture &texture, bool later = false)
{
	auto texels = texture.write(Contents::DISCARD);
	std::memset(texels.data(), 0x7F, texels.size());
	if (later)
		texels.release();
}

void pass(VulkanRenderer &renderer, std::shared_ptr<RenderTarget> const &target)
{
	renderer.begin_pass(target);
	renderer.end_pass();
}

}

BOOST_FIXTURE_TEST_SUITE(vulkan_barriers, VulkanFixture)

BOOST_AUTO_TEST_CASE(a_texture_sent_again_waits_for_the_shaders_that_may_read_it_and_is_ready_for_both)
{
	BOOST_REQUIRE_MESSAGE(renderer, "renderer unavailable: " << error);
	TextureUsage plain, mipmaps, layers, provided;
	mipmaps.mipmaps = true;
	layers.array_layers = 3;
	provided.provided_mip_levels = 3;
	std::pair<char const *, TextureUsage> const usages[] = {{"plain", plain}, {"with levels", mipmaps}, {"in layers", layers}, {"with levels given", provided}};
	for (auto const &[name, usage] : usages)
		for (bool batch : {false, true})
		{
			std::shared_ptr<Texture> const texture = renderer->create_texture(SIDE, SIDE, PixelFormat::A8R8G8B8, usage);
			Spy const spy;
			for (int time = 0; time < 2; ++time)
			{
				fill(*texture, batch);
				if (batch)
					renderer->batch_upload_textures({texture});
			}
			std::pair<int, int> const n = check(spy.seen, std::string(name) + (batch ? ", in a batch" : ", by its mapping"));
			BOOST_TEST(n.first >= 2);      // (or nothing was sent, and nothing is said)
			BOOST_TEST(n.second >= 1);
		}

	// rectangles of it, and in a frame
	std::shared_ptr<Texture> const texture = renderer->create_texture(SIDE, SIDE, PixelFormat::A8R8G8B8, plain);
	std::shared_ptr<RenderTarget> const target = renderer->create_render_target(SIDE, SIDE, PixelFormat::A8R8G8B8);
	Spy const spy;
	fill(*texture);
	texture->write(std::vector<TextureRect>{{1, 1, 4, 4}});
	fill(*texture, true);
	renderer->begin_frame();
	renderer->stream_textures({texture});
	pass(*renderer, target);
	renderer->finish_frame();
	std::pair<int, int> const n = check(spy.seen, "rectangles and a stream");
	BOOST_TEST(n.first >= 4);
	BOOST_TEST(n.second >= 2);
}

BOOST_AUTO_TEST_CASE(what_a_pass_draws_is_ready_for_both_shaders_and_drawn_again_once_both_have_read_it)
{
	BOOST_REQUIRE_MESSAGE(renderer, "renderer unavailable: " << error);
	std::shared_ptr<RenderTarget> const target = renderer->create_render_target(SIDE, SIDE, PixelFormat::A8R8G8B8, true);
	Spy const spy;
	for (int frame = 0; frame < 2; ++frame)
	{
		renderer->begin_frame();
		pass(*renderer, target);
		pass(*renderer, target);
		renderer->finish_frame();
	}
	target->color_texture()->download();
	std::pair<int, int> const n = check(spy.seen, "a target, its colour and its depth");
	BOOST_TEST(n.first >= 8);
	BOOST_TEST(n.second >= 6);
}

BOOST_AUTO_TEST_SUITE_END()
