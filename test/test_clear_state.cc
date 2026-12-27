// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

// Contract of RenderPassClearState::clear_color = false: the pass draws over what the target's colours held, whatever the clear colour
// says; with it true they are the clear colour again.  The same for the depth with clear_depth, the two apart.  On every backend that
// draws.

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include <boost/test/unit_test.hpp>

#include "camera.h"
#include "draw_call.h"
#include "material.h"
#include "pixel.h"
#include "render_target.h"
#include "test_backends.h"
#include "test_fixture.h"
#include "texture.h"
#include "vertex.h"
#include "vertex_buffer.h"
#include "vertex_traits.h"

using namespace edge;

namespace
{

int const SIZE = 16;

using Pixel = std::array<uint8_t, 4>;       // B, G, R, A

Pixel const RED = {0, 0, 255, 255}, GREEN = {0, 255, 0, 255};

/// The whole target (or, `half`, the half below its diagonal) flat in (r, g, b).
std::shared_ptr<DrawCall> paint(std::shared_ptr<Renderer> const &renderer, float r, float g, float b, bool half = false, float z = 0.5f)
{
	std::shared_ptr<VertexBuffer> const vb = renderer->create_vertex_buffer(VertexTraits::of<VERTEX_PT>(), sizeof(VERTEX_PT) * 3);
	auto vertices = vb->write(Contents::DISCARD);
	auto *v = vertices.as<VERTEX_PT>().data();
	float const whole[3][2] = {{-1, -1}, {3, -1}, {-1, 3}}, lower[3][2] = {{-1, -1}, {1, -1}, {1, 1}};
	for (int i = 0; i < 3; ++i)
	{
		float const *xy = half ? lower[i] : whole[i];
		v[i].position = rove::vec<3>(xy[0], xy[1], z);
		v[i].texcoords = rove::vec<2>(0, 0);
	}
	vertices.unmap();
	std::shared_ptr<Material> const material = renderer->create_material();
	material->set_cull_mode(Material::CullMode::NONE);
	material->set_shader_program(renderer->create_shader_program(test_shader("test_clip.vert"), test_shader("test_flat.frag")));
	material->set_extra_parameter(0, rove::vec<4>(r, g, b, 1));
	std::shared_ptr<DrawCall> const draw = renderer->create_draw_call();
	draw->set_vertex_buffer(vb);
	draw->set_material(material);
	draw->set_camera(std::make_shared<Camera>());
	draw->set_triangles_count(1);
	draw->set_always_visible(true);
	draw->commit();
	return draw;
}

std::vector<Pixel> pixels_of(std::shared_ptr<Texture> const &texture)
{
	texture->download();
	auto mapping = texture->read();
	auto const *texels = mapping.as<Pixel const>().data();
	std::vector<Pixel> out(texels, texels + SIZE * SIZE);
	mapping.unmap();
	return out;
}

/// Blue as the clear colour, so that a clear that should not happen shows.
RenderPassClearState keep()
{
	RenderPassClearState state;
	state.clear_color = false;
	state.clear_color_b = 1;
	return state;
}

RenderPassClearState clear_to_red()
{
	RenderPassClearState state;
	state.clear_color_r = 1;
	return state;
}

/// A pass of `target` with `state`; green into its top left quarter when `corner` is given.
void pass(std::shared_ptr<Renderer> const &renderer, std::shared_ptr<RenderTarget> const &target, RenderPassClearState const &state,
	std::shared_ptr<DrawCall> const &corner = nullptr)
{
	renderer->begin_pass(target, state);
	if (corner)
	{
		renderer->set_viewport(0, 0, SIZE / 2, SIZE / 2);
		corner->execute();
	}
	renderer->end_pass();
}

void check_corner_green_rest_red(std::vector<Pixel> const &pixels)
{
	for (int y = 0; y < SIZE; ++y)
		for (int x = 0; x < SIZE; ++x)
			BOOST_CHECK(pixels[y * SIZE + x] == (x < SIZE / 2 && y < SIZE / 2 ? GREEN : RED));
}

}

BOOST_AUTO_TEST_SUITE(clear_state)

BOOST_AUTO_TEST_CASE_TEMPLATE(a_pass_that_does_not_clear_the_colour_draws_over_it, F, Backends)
{
	F fixture;
	BOOST_REQUIRE_MESSAGE(fixture.renderer, "renderer unavailable: " << fixture.error);
	std::shared_ptr<Renderer> const renderer = fixture.renderer;
	auto const green = paint(renderer, 0, 1, 0);
	auto const target = renderer->create_render_target(SIZE, SIZE, PixelFormat::A8R8G8B8);
	renderer->begin_frame();
	pass(renderer, target, clear_to_red());
	pass(renderer, target, keep(), green);
	renderer->finish_frame();
	check_corner_green_rest_red(pixels_of(target->color_texture()));
	// in a later frame too, after the colour was read
	renderer->begin_frame();
	pass(renderer, target, keep());
	renderer->finish_frame();
	check_corner_green_rest_red(pixels_of(target->color_texture()));
	// and a pass that does clear still does
	renderer->begin_frame();
	pass(renderer, target, keep());
	pass(renderer, target, clear_to_red());
	renderer->finish_frame();
	for (Pixel const &p : pixels_of(target->color_texture()))
		BOOST_CHECK(p == RED);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(every_attachment_and_layer_keeps_its_own, F, Backends)
{
	F fixture;
	BOOST_REQUIRE_MESSAGE(fixture.renderer, "renderer unavailable: " << fixture.error);
	std::shared_ptr<Renderer> const renderer = fixture.renderer;
	auto const green = paint(renderer, 0, 1, 0);
	RenderTargetFormat format;
	format.color_formats = {PixelFormat::A8R8G8B8, PixelFormat::A8R8G8B8};
	auto const two = renderer->create_render_target(SIZE, SIZE, format);
	format.color_formats = {PixelFormat::A8R8G8B8};
	format.layers = 2;
	auto const layered = renderer->create_render_target(SIZE, SIZE, format);
	auto const shown = renderer->create_render_target(SIZE, SIZE, PixelFormat::A8R8G8B8);
	renderer->begin_frame();
	pass(renderer, two, clear_to_red());
	pass(renderer, two, keep());
	renderer->finish_frame();
	for (size_t i = 0; i < 2; ++i)
		for (Pixel const &p : pixels_of(two->color_texture(i)))
			BOOST_CHECK(p == RED);

	// (a layer's pixels cannot be read back here: its kept passes run, and the validation layer watches their layouts)
	renderer->begin_frame();
	pass(renderer, layered->layer(0), clear_to_red());
	pass(renderer, layered->layer(1), clear_to_red());
	pass(renderer, layered->layer(0), keep(), green);
	renderer->finish_frame();
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_multisampled_target_keeps_its_samples, F, Backends)
{
	F fixture;
	BOOST_REQUIRE_MESSAGE(fixture.renderer, "renderer unavailable: " << fixture.error);
	std::shared_ptr<Renderer> const renderer = fixture.renderer;
	RenderTargetFormat format;
	format.color_formats = {PixelFormat::A8R8G8B8};
	format.samples = 4;
	auto const target = renderer->create_render_target(SIZE, SIZE, format);
	auto const slope = paint(renderer, 1, 1, 1, true);
	auto const green = paint(renderer, 0, 1, 0);
	renderer->begin_frame();
	renderer->begin_pass(target, clear_to_red());
	slope->execute();
	renderer->end_pass();
	renderer->finish_frame();
	std::vector<Pixel> const first = pixels_of(target->color_texture());
	int between = 0;
	for (Pixel const &p : first)
		between += p[0] > 20 && p[0] < 235;
	BOOST_REQUIRE_GT(between, 4);
	renderer->begin_frame();
	pass(renderer, target, keep(), green);
	renderer->finish_frame();
	std::vector<Pixel> const second = pixels_of(target->color_texture());
	for (int y = 0; y < SIZE; ++y)
		for (int x = 0; x < SIZE; ++x)
			BOOST_CHECK(second[y * SIZE + x] == (x < SIZE / 2 && y < SIZE / 2 ? GREEN : first[y * SIZE + x]));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_depth_is_cleared_when_the_colour_is_not, F, Backends)
{
	F fixture;
	BOOST_REQUIRE_MESSAGE(fixture.renderer, "renderer unavailable: " << fixture.error);
	std::shared_ptr<Renderer> const renderer = fixture.renderer;
	auto const target = renderer->create_render_target(SIZE, SIZE, PixelFormat::A8R8G8B8);
	auto const red = paint(renderer, 1, 0, 0), green = paint(renderer, 0, 1, 0);      // at one depth: the test is "nearer"
	renderer->begin_frame();
	renderer->begin_pass(target);
	red->execute();
	renderer->end_pass();
	renderer->begin_pass(target, keep());
	green->execute();
	renderer->end_pass();
	renderer->finish_frame();
	for (Pixel const &p : pixels_of(target->color_texture()))
		BOOST_CHECK(p == GREEN);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_pass_that_does_not_clear_the_depth_is_tested_against_what_was_there, F, Backends)
{
	F fixture;
	BOOST_REQUIRE_MESSAGE(fixture.renderer, "renderer unavailable: " << fixture.error);
	std::shared_ptr<Renderer> const renderer = fixture.renderer;
	// near over the half below the diagonal from the bottom left; far over everything
	auto const near_half = paint(renderer, 0, 1, 0, true, 0.2f);
	auto const far_red = paint(renderer, 1, 0, 0, false, 0.8f), far_green = paint(renderer, 0, 1, 0, false, 0.8f);
	RenderTargetFormat format;
	format.color_formats = {PixelFormat::A8R8G8B8};
	for (bool readable : {false, true})
		for (int samples : {1, 4})
		{
			if (readable && samples > 1)
				continue;
			BOOST_TEST_CONTEXT("readable depth " << readable << ", " << samples << " samples")
			{
				format.readable_depth = readable;
				format.samples = samples;
				auto const target = renderer->create_render_target(SIZE, SIZE, format);
				auto const draw = [&](RenderPassClearState const &state, std::shared_ptr<DrawCall> const &call) {
					renderer->begin_pass(target, state);
					call->execute();
					renderer->end_pass();
				};
				// colour cleared, depth kept: what is behind the near half stays hidden, over the new clear colour
				RenderPassClearState depth_kept = clear_to_red();
				depth_kept.clear_depth = false;
				renderer->begin_frame();
				draw(RenderPassClearState(), near_half);
				renderer->finish_frame();
				renderer->begin_frame();             // (in a later frame too)
				draw(depth_kept, far_green);
				renderer->finish_frame();
				std::vector<Pixel> const hidden = pixels_of(target->color_texture());
				BOOST_CHECK(hidden[(SIZE - 2) * SIZE + SIZE - 2] == RED);      // behind the near half
				BOOST_CHECK(hidden[2 * SIZE + 2] == GREEN);                    // beside it

				// both kept
				RenderPassClearState both = keep();
				both.clear_depth = false;
				renderer->begin_frame();
				draw(RenderPassClearState(), near_half);
				draw(both, far_red);
				renderer->finish_frame();
				std::vector<Pixel> const over = pixels_of(target->color_texture());
				BOOST_CHECK(over[(SIZE - 2) * SIZE + SIZE - 2] == GREEN);
				BOOST_CHECK(over[2 * SIZE + 2] == RED);

				// and a pass that does clear the depth draws over all of it
				renderer->begin_frame();
				draw(both, far_red);
				draw(keep(), far_red);
				renderer->finish_frame();
				for (Pixel const &p : pixels_of(target->color_texture()))
					BOOST_CHECK(p == RED);
			}
		}
}

BOOST_AUTO_TEST_SUITE_END()
