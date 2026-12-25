// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

// What a buffer upload costs, by where it is made: nothing extra while the renderer is idle (it rides in the next
// frame) or inside a frame between passes (it goes into the frame's command buffer).  Inside a pass, where transfers are
// illegal, it is refused: a copy sent on its own would land before the uploads the frame already holds.  Counted in the
// renderer's single-time submits, each of which stalls on the GPU.
// What the uploads deliver is tested in test_vulkan_buffer_memory.cc.

#include <boost/test/unit_test.hpp>
#include <cstdlib>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "pixel.h"
#include "render_target.h"
#include "test_vulkan_fixture.h"
#include "vertex.h"
#include "vertex_traits.h"
#include "vulkan_renderer.h"

using namespace edge;

namespace
{

void write(std::shared_ptr<VertexBuffer> const &vb)
{
	auto vb_mapping = vb->write(Contents::DISCARD);
	void *data = vb_mapping.data();
	BOOST_REQUIRE(data);
	vb_mapping.unmap();
}

/// An environment variable set for as long as this lives, then as it was.
class Environment
{
public:
	Environment(char const *name, char const *value): name_(name)
	{
		if (char const *was = std::getenv(name))
			was_ = was;
		setenv(name, value, 1);
	}
	~Environment()
	{
		if (was_)
			setenv(name_, was_->c_str(), 1);
		else
			unsetenv(name_);
	}
	Environment(Environment const &) = delete;
	Environment &operator=(Environment const &) = delete;

private:
	char const *name_;
	std::optional<std::string> was_;
};

}

BOOST_AUTO_TEST_SUITE(vulkan_uploader)

BOOST_AUTO_TEST_CASE(an_upload_while_idle_is_deferred_into_the_next_frame)
{
	VulkanFixture f;
	BOOST_REQUIRE_MESSAGE(f.renderer, f.error);
	std::shared_ptr<VertexBuffer> const vb = f.renderer->create_vertex_buffer(VertexTraits::of<VERTEX_PT>(), sizeof(VERTEX_PT) * 4);
	uint64_t const before = f.renderer->single_time_submit_count();
	write(vb);
	write(vb);
	BOOST_CHECK_EQUAL(f.renderer->single_time_submit_count(), before);
	f.renderer->begin_frame();
	f.renderer->finish_frame();
	BOOST_CHECK_EQUAL(f.renderer->single_time_submit_count(), before + 1);   // the frame's own
}

BOOST_AUTO_TEST_CASE(an_upload_inside_a_frame_between_passes_costs_no_submit)
{
	VulkanFixture f;
	BOOST_REQUIRE_MESSAGE(f.renderer, f.error);
	std::shared_ptr<VertexBuffer> const vb = f.renderer->create_vertex_buffer(VertexTraits::of<VERTEX_PT>(), sizeof(VERTEX_PT) * 4);
	std::shared_ptr<RenderTarget> const target = f.renderer->create_render_target(32, 32, PixelFormat::A8R8G8B8);
	uint64_t const before = f.renderer->single_time_submit_count();
	f.renderer->begin_frame();
	write(vb);
	f.renderer->begin_pass(target);
	f.renderer->end_pass();
	write(vb);
	f.renderer->finish_frame();
	BOOST_CHECK_EQUAL(f.renderer->single_time_submit_count(), before + 1);
}

BOOST_AUTO_TEST_CASE(an_upload_inside_a_pass_is_refused)
{
	VulkanFixture f;
	BOOST_REQUIRE_MESSAGE(f.renderer, f.error);
	std::shared_ptr<VertexBuffer> const vb = f.renderer->create_vertex_buffer(VertexTraits::of<VERTEX_PT>(), sizeof(VERTEX_PT) * 4);
	std::shared_ptr<RenderTarget> const target = f.renderer->create_render_target(32, 32, PixelFormat::A8R8G8B8);
	f.renderer->begin_frame();
	f.renderer->begin_pass(target);
	uint64_t const before = f.renderer->single_time_submit_count();
	BOOST_CHECK_THROW(write(vb), std::logic_error);
	BOOST_CHECK_EQUAL(f.renderer->single_time_submit_count(), before);
	f.renderer->end_pass();
	f.renderer->finish_frame();
}

BOOST_AUTO_TEST_CASE(oversized_uploads_work_across_many_frames)
{
	VulkanFixture f;
	BOOST_REQUIRE_MESSAGE(f.renderer, f.error);
	// bigger than the staging blocks of 1 MiB, and several of them in one frame
	size_t const size = sizeof(VERTEX_PT) * 100000;
	std::vector<std::shared_ptr<VertexBuffer>> buffers;
	for (int i = 0; i < 3; ++i)
	{
		buffers.push_back(f.renderer->create_vertex_buffer(VertexTraits::of<VERTEX_PT>(), size));
	}
	for (int frame = 0; frame < 5; ++frame)
	{
		for (auto const &vb : buffers)
		{
			write(vb);
		}
		f.renderer->begin_frame();
		for (auto const &vb : buffers)
		{
			write(vb);
		}
		f.renderer->finish_frame();
	}
}

/// The staging space a load takes (everything written while the renderer is idle waits in it for the next frame) is given back: down to
/// the budget as soon as the frames in flight have gone by without it, and all of it once none needed it for as long as space is kept.
/// What every frame uses stays, whatever the budget.
BOOST_AUTO_TEST_CASE(the_staging_space_a_load_took_is_given_back_once_no_frame_needs_it)
{
	Environment const frames("EDGE_VK_STAGING_KEEP_FRAMES", "20"), megabytes("EDGE_VK_STAGING_KEEP_MB", "10");
	VulkanFixture f;
	BOOST_REQUIRE_MESSAGE(f.renderer, f.error);
	size_t const size = sizeof(VERTEX_PT) * 100000;              // past the 1 MiB of a block
	std::vector<std::shared_ptr<VertexBuffer>> loaded;
	for (int i = 0; i < 40; ++i)
	{
		loaded.push_back(f.renderer->create_vertex_buffer(VertexTraits::of<VERTEX_PT>(), size));
		write(loaded.back());
	}
	BOOST_CHECK_GE(f.renderer->staging_arena_size(), 40 * size);
	std::shared_ptr<VertexBuffer> const every_frame = f.renderer->create_vertex_buffer(VertexTraits::of<VERTEX_PT>(), sizeof(VERTEX_PT) * 4);
	for (int frame = 0; frame < 30; ++frame)
	{
		f.renderer->begin_frame();
		write(every_frame);
		f.renderer->finish_frame();
		if (frame == 2)
		{
			BOOST_CHECK_LE(f.renderer->staging_arena_size(), size_t(12) << 20);
			BOOST_CHECK_GE(f.renderer->staging_arena_size(), size_t(6) << 20);      // (kept for what may come)
		}
	}
	BOOST_CHECK_LE(f.renderer->staging_arena_size(), size_t(4) << 20);
}

/// Frames that all take more than the budget keep what they take: the budget is for space no frame is using.
BOOST_AUTO_TEST_CASE(space_every_frame_uses_is_kept_without_any_budget)
{
	Environment const frames("EDGE_VK_STAGING_KEEP_FRAMES", "0"), megabytes("EDGE_VK_STAGING_KEEP_MB", "0");
	for (int in_flight : {1, 3})
	{
		auto const renderer = std::make_shared<VulkanRenderer>(64, 64, "", std::vector<std::string>{}, in_flight);
		std::vector<std::shared_ptr<VertexBuffer>> bodies;
		for (int i = 0; i < 8; ++i)
			bodies.push_back(renderer->create_vertex_buffer(VertexTraits::of<VERTEX_PT>(), size_t(900) << 10));
		size_t held = 0;
		for (int frame = 0; frame < 20; ++frame)
		{
			renderer->begin_frame();
			for (auto const &body : bodies)
				write(body);
			renderer->submit_frame();
			if (frame == 4)
				held = renderer->staging_arena_size();
			if (frame > 4)
				BOOST_REQUIRE_EQUAL(renderer->staging_arena_size(), held);
		}
		BOOST_CHECK_LE(held, size_t(in_flight * 8) << 20);
		renderer->wait_frames();
	}
}

/// A burst now and then is staged in the same blocks whichever of the frames in flight it falls in: held once, not once for each.
BOOST_AUTO_TEST_CASE(frames_in_flight_share_the_space_a_burst_took)
{
	auto const renderer = std::make_shared<VulkanRenderer>(64, 64, "", std::vector<std::string>{}, 3);
	std::vector<std::shared_ptr<VertexBuffer>> bodies;
	for (int i = 0; i < 12; ++i)
		bodies.push_back(renderer->create_vertex_buffer(VertexTraits::of<VERTEX_PT>(), size_t(900) << 10));
	for (int frame = 0; frame < 60; ++frame)
	{
		renderer->begin_frame();
		for (size_t i = 0; i < (frame % 7 == 0 ? bodies.size() : 1); ++i)      // (7 and 3: each frame in flight has its turn)
			write(bodies[i]);
		renderer->submit_frame();
	}
	renderer->wait_frames();
	BOOST_CHECK_LE(renderer->staging_arena_size(), size_t(12 + 2) << 20);
}

/// A small upload every frame does not hold on to the large block a load left: it takes one of its own size, and the large one grows old.
BOOST_AUTO_TEST_CASE(a_small_upload_every_frame_does_not_keep_a_large_block)
{
	Environment const frames("EDGE_VK_STAGING_KEEP_FRAMES", "10");
	VulkanFixture f;
	BOOST_REQUIRE_MESSAGE(f.renderer, f.error);
	std::shared_ptr<VertexBuffer> const large = f.renderer->create_vertex_buffer(VertexTraits::of<VERTEX_PT>(), size_t(20) << 20);
	std::shared_ptr<VertexBuffer> const every_frame = f.renderer->create_vertex_buffer(VertexTraits::of<VERTEX_PT>(), sizeof(VERTEX_PT) * 4);
	write(large);
	for (int frame = 0; frame < 20; ++frame)
	{
		f.renderer->begin_frame();
		write(every_frame);
		f.renderer->finish_frame();
	}
	BOOST_CHECK_LE(f.renderer->staging_arena_size(), size_t(1) << 20);
}

/// An upload that is a little larger each time finds the block of the last, not a new one each.
BOOST_AUTO_TEST_CASE(uploads_of_about_one_size_share_a_block)
{
	VulkanFixture f;
	BOOST_REQUIRE_MESSAGE(f.renderer, f.error);
	for (int frame = 0; frame < 20; ++frame)
	{
		std::shared_ptr<VertexBuffer> const vb = f.renderer->create_vertex_buffer(VertexTraits::of<VERTEX_PT>(), (size_t(4100) + size_t(frame) * 40) << 10);
		f.renderer->begin_frame();
		write(vb);
		f.renderer->finish_frame();
	}
	BOOST_CHECK_LE(f.renderer->staging_arena_size(), size_t(5) << 20);
}

BOOST_AUTO_TEST_CASE(a_retention_that_is_not_a_number_is_refused)
{
	for (char const *name : {"EDGE_VK_STAGING_KEEP_FRAMES", "EDGE_VK_STAGING_KEEP_MB"})
		for (char const *value : {"", "-1", "many", "10x", "99999999999999999999999"})
		{
			Environment const set(name, value);
			BOOST_CHECK_THROW(VulkanRenderer(64, 64), std::invalid_argument);
		}
}

/// Frames that upload more and less by turns (a few bodies skinned on the CPU, then many) settle on the space the most of them takes: none is made or
/// given back from then on.
BOOST_AUTO_TEST_CASE(frames_that_upload_more_and_less_by_turns_take_no_new_staging_space)
{
	VulkanFixture f;
	BOOST_REQUIRE_MESSAGE(f.renderer, f.error);
	std::vector<std::shared_ptr<VertexBuffer>> bodies;
	for (int i = 0; i < 12; ++i)
	{
		bodies.push_back(f.renderer->create_vertex_buffer(VertexTraits::of<VERTEX_PT>(), size_t(900) << 10));      // (one to a block)
	}
	size_t held = 0;
	for (int frame = 0; frame < 60; ++frame)
	{
		f.renderer->begin_frame();
		for (size_t i = 0; i < (frame % 3 == 0 ? bodies.size() : 1); ++i)
		{
			write(bodies[i]);
		}
		f.renderer->finish_frame();
		if (frame == 0)
		{
			held = f.renderer->staging_arena_size();
		}
		BOOST_REQUIRE_EQUAL(f.renderer->staging_arena_size(), held);
	}
}

/// An upload a frame now and then (a piece of a world streamed in) finds the space the one before it took: making a block is the driver's slow
/// path, milliseconds for any size.
BOOST_AUTO_TEST_CASE(an_upload_now_and_then_takes_no_new_staging_space)
{
	VulkanFixture f;
	BOOST_REQUIRE_MESSAGE(f.renderer, f.error);
	std::shared_ptr<VertexBuffer> const vb = f.renderer->create_vertex_buffer(VertexTraits::of<VERTEX_PT>(), sizeof(VERTEX_PT) * 100000);
	std::shared_ptr<VertexBuffer> const every_frame = f.renderer->create_vertex_buffer(VertexTraits::of<VERTEX_PT>(), sizeof(VERTEX_PT) * 4);
	size_t held = 0;
	for (int frame = 0; frame < 40; ++frame)
	{
		f.renderer->begin_frame();
		write(every_frame);
		if (frame % 10 == 0)
		{
			write(vb);
		}
		f.renderer->finish_frame();
		if (frame == 0)
		{
			held = f.renderer->staging_arena_size();
		}
		BOOST_REQUIRE_EQUAL(f.renderer->staging_arena_size(), held);
	}
}

BOOST_AUTO_TEST_CASE(buffers_destroyed_in_every_state_are_released_cleanly)
{
	VulkanFixture f;
	BOOST_REQUIRE_MESSAGE(f.renderer, f.error);
	std::shared_ptr<RenderTarget> const target = f.renderer->create_render_target(32, 32, PixelFormat::A8R8G8B8);
	auto make = [&]() { return f.renderer->create_vertex_buffer(VertexTraits::of<VERTEX_PT>(), sizeof(VERTEX_PT) * 4); };
	{ std::shared_ptr<VertexBuffer> vb = make(); write(vb); }            // idle, upload still deferred
	f.renderer->begin_frame();
	{ std::shared_ptr<VertexBuffer> vb = make(); write(vb); }            // inside a frame
	std::shared_ptr<VertexBuffer> written_in_the_frame = make();
	write(written_in_the_frame);
	f.renderer->begin_pass(target);
	{ std::shared_ptr<VertexBuffer> vb = make(); }                        // inside a pass
	written_in_the_frame.reset();                           // with its upload in the frame's command buffer
	f.renderer->end_pass();
	f.renderer->finish_frame();
	f.renderer->begin_frame();
	f.renderer->finish_frame();
}

BOOST_AUTO_TEST_SUITE_END()
