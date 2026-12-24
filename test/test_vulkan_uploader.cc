// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

// What a buffer upload costs, by where it is made: nothing extra while the renderer is idle (it rides in the next
// frame) or inside a frame between passes (it goes into the frame's command buffer).  Inside a pass, where transfers are
// illegal, it is refused: a copy sent on its own would land before the uploads the frame already holds.  Counted in the
// renderer's single-time submits, each of which stalls on the GPU.
// What the uploads deliver is tested in test_vulkan_buffer_memory.cc.

#include <boost/test/unit_test.hpp>
#include <stdexcept>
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

/// The staging space a load takes (everything written while the renderer is idle waits in it for the next frame) is given
/// back once a frame has gone by without needing it, but for what frames may want again (VulkanUploader::RECENT), and that, but for a few MiB,
/// once none has for a second or so; the space every frame uses is kept.
BOOST_AUTO_TEST_CASE(the_staging_space_a_load_took_is_given_back_once_no_frame_needs_it)
{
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
	for (int frame = 0; frame < 100; ++frame)
	{
		f.renderer->begin_frame();
		write(every_frame);
		f.renderer->finish_frame();
		if (frame == 2)
		{
			BOOST_CHECK_LE(f.renderer->staging_arena_size(), size_t(33) << 20);
		}
	}
	BOOST_CHECK_LE(f.renderer->staging_arena_size(), size_t(5) << 20);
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
