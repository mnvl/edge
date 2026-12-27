// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

// Contract of multisampled render targets (RenderTargetFormat::samples): an edge that crosses a pixel leaves it partly coloured, the
// colour textures being what the pass resolved; all else is as in a target of one sample -- the depth test, several attachments, a
// material drawn into both kinds -- and what cannot be multisampled is refused.  On every backend that draws; the null renderer for
// what is refused.

#include <array>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <vector>

#include <boost/test/unit_test.hpp>

#include "camera.h"
#include "draw_call.h"
#include "fullscreen_copy.h"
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

int const SIZE = 32;

using Pixels = std::vector<std::array<uint8_t, 4>>;       // B, G, R, A

/// A triangle of clip space, drawn flat in `colour` (test_flat.frag) at depth `z`.
std::shared_ptr<DrawCall> triangle(std::shared_ptr<Renderer> const &renderer, std::array<rove::vec<2>, 3> const &corners, rove::vec<4> const &colour,
	float z = 0.5f)
{
	std::shared_ptr<VertexBuffer> const vb = renderer->create_vertex_buffer(VertexTraits::of<VERTEX_PT>(), sizeof(VERTEX_PT) * 3);
	auto vertices = vb->write(Contents::DISCARD);
	auto *v = vertices.as<VERTEX_PT>().data();
	for (int i = 0; i < 3; ++i)
	{
		v[i].position = rove::vec<3>(corners[i].x, corners[i].y, z);
		v[i].texcoords = rove::vec<2>(0, 0);
	}
	vertices.unmap();
	std::shared_ptr<Material> const material = renderer->create_material();
	material->set_cull_mode(Material::CullMode::NONE);
	material->set_shader_program(renderer->create_shader_program(test_shader("test_clip.vert"), test_shader("test_flat.frag")));
	material->set_extra_parameter(0, colour);
	std::shared_ptr<DrawCall> const draw = renderer->create_draw_call();
	draw->set_vertex_buffer(vb);
	draw->set_material(material);
	draw->set_camera(std::make_shared<Camera>());
	draw->set_triangles_count(1);
	draw->set_always_visible(true);
	draw->commit();
	return draw;
}

/// The half of the square below a slope that crosses pixels at every offset.
std::array<rove::vec<2>, 3> const slope = {{{-1, -1}, {1, -1}, {1, 0.37f}}};
/// And the rest of the trapezium's other side.
std::array<rove::vec<2>, 3> const above_slope = {{{-1, -1}, {1, 0.37f}, {-1, 1}}};

std::shared_ptr<RenderTarget> target_of(std::shared_ptr<Renderer> const &renderer, int samples, std::vector<PixelFormat> formats = {PixelFormat::A8R8G8B8})
{
	RenderTargetFormat format;
	format.color_formats = std::move(formats);
	format.samples = samples;
	return renderer->create_render_target(SIZE, SIZE, format);
}

Pixels pixels_of(std::shared_ptr<Texture> const &texture)
{
	texture->download();
	auto mapping = texture->read();
	auto const *texels = mapping.as<std::array<uint8_t, 4> const>().data();
	Pixels out(texels, texels + SIZE * SIZE);
	mapping.unmap();
	return out;
}

void frame(std::shared_ptr<Renderer> const &renderer, std::shared_ptr<RenderTarget> const &target,
	std::vector<std::shared_ptr<DrawCall>> const &draws)
{
	renderer->begin_frame();
	renderer->begin_pass(target);
	for (auto const &draw : draws)
		draw->execute();
	renderer->end_pass();
	renderer->finish_frame();
}

/// The pixels neither black nor full red.
int between(Pixels const &pixels)
{
	int n = 0;
	for (auto const &p : pixels)
		if (p[2] > 20 && p[2] < 235)
			++n;
	return n;
}

rove::vec<4> const red(1, 0, 0, 1), green(0, 1, 0, 1);

}

BOOST_AUTO_TEST_SUITE(msaa)

BOOST_AUTO_TEST_CASE_TEMPLATE(an_edge_is_partly_covered_with_samples_and_not_without, F, Backends)
{
	F fixture;
	BOOST_REQUIRE_MESSAGE(fixture.renderer, "renderer unavailable: " << fixture.error);
	std::shared_ptr<Renderer> const renderer = fixture.renderer;
	BOOST_REQUIRE_GE(renderer->max_samples(), 4);
	auto const draw = triangle(renderer, slope, red);
	auto const one = target_of(renderer, 1), four = target_of(renderer, 4);
	BOOST_CHECK_EQUAL(one->samples(), 1);
	BOOST_CHECK_EQUAL(four->samples(), 4);
	// the same material into both, in one frame: a pipeline is its target's samples
	renderer->begin_frame();
	for (auto const &target : {one, four, one})
	{
		renderer->begin_pass(target);
		draw->execute();
		renderer->end_pass();
	}
	renderer->finish_frame();
	Pixels const hard = pixels_of(one->color_texture()), soft = pixels_of(four->color_texture());
	BOOST_CHECK_EQUAL(between(hard), 0);
	BOOST_CHECK_GT(between(soft), 12);
	BOOST_CHECK_EQUAL(int(soft[(SIZE - 2) * SIZE + SIZE - 2][2]), 255);     // well inside
	BOOST_CHECK_EQUAL(int(soft[2 * SIZE + 2][2]), 0);                       // well outside
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_pass_starts_clear_resolves_the_whole_target_and_keeps_no_seam, F, Backends)
{
	F fixture;
	BOOST_REQUIRE_MESSAGE(fixture.renderer, "renderer unavailable: " << fixture.error);
	std::shared_ptr<Renderer> const renderer = fixture.renderer;
	auto const target = target_of(renderer, 4);
	// two triangles that share the slope leave no line along it
	frame(renderer, target, {triangle(renderer, slope, red), triangle(renderer, above_slope, red)});
	Pixels const both = pixels_of(target->color_texture());
	for (int y = SIZE / 2; y < SIZE; ++y)
		for (int x = 0; x < SIZE; ++x)
			BOOST_CHECK_EQUAL(int(both[y * SIZE + x][2]), 255);
	// the next pass starts from the clear colour; a viewport left small does not cut the resolve
	auto const full = triangle(renderer, {{{-1, -1}, {3, -1}, {-1, 3}}}, green);
	renderer->begin_frame();
	renderer->begin_pass(target);
	renderer->set_viewport(0, 0, 8, 8);
	full->execute();
	renderer->end_pass();
	renderer->finish_frame();
	Pixels const corner = pixels_of(target->color_texture());
	for (int y = 0; y < SIZE; ++y)
		for (int x = 0; x < SIZE; ++x)
		{
			BOOST_CHECK_EQUAL(int(corner[y * SIZE + x][2]), 0);
			BOOST_CHECK_EQUAL(int(corner[y * SIZE + x][1]), x < 8 && y < 8 ? 255 : 0);
		}
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_depth_test_holds_and_every_attachment_is_resolved, F, Backends)
{
	F fixture;
	BOOST_REQUIRE_MESSAGE(fixture.renderer, "renderer unavailable: " << fixture.error);
	std::shared_ptr<Renderer> const renderer = fixture.renderer;
	auto const target = target_of(renderer, 4);
	frame(renderer, target, {triangle(renderer, slope, red, 0.2f), triangle(renderer, slope, green, 0.8f)});
	Pixels const near_won = pixels_of(target->color_texture());
	BOOST_CHECK_EQUAL(int(near_won[(SIZE - 2) * SIZE + SIZE - 2][2]), 255);
	BOOST_CHECK_EQUAL(int(near_won[(SIZE - 2) * SIZE + SIZE - 2][1]), 0);

	// two attachments, the second written nothing: each resolved to its own (the clear colour around the triangle in both)
	auto const two = target_of(renderer, 4, {PixelFormat::A8R8G8B8, PixelFormat::A8R8G8B8});
	RenderPassClearState clear;
	clear.clear_color_b = 1;
	auto const on_two = triangle(renderer, slope, red);
	renderer->begin_frame();
	renderer->begin_pass(two, clear);
	on_two->execute();
	renderer->end_pass();
	renderer->finish_frame();
	for (size_t i = 0; i < 2; ++i)
		BOOST_CHECK_EQUAL(int(pixels_of(two->color_texture(i))[2 * SIZE + 2][0]), 255);
	BOOST_CHECK_GT(between(pixels_of(two->color_texture(0))), 12);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_half_float_target_resolves_and_is_sampled_later, F, Backends)
{
	F fixture;
	BOOST_REQUIRE_MESSAGE(fixture.renderer, "renderer unavailable: " << fixture.error);
	std::shared_ptr<Renderer> const renderer = fixture.renderer;
	auto const hdr = target_of(renderer, 4, {PixelFormat::R16G16B16A16F});
	auto const shown = target_of(renderer, 1);
	FullscreenCopy copy(renderer);
	auto const draw = triangle(renderer, slope, red);
	renderer->begin_frame();
	renderer->begin_pass(hdr);
	draw->execute();
	renderer->end_pass();
	renderer->begin_pass(shown);
	copy.draw(hdr->color_texture());
	renderer->end_pass();
	renderer->finish_frame();
	BOOST_CHECK_GT(between(pixels_of(shown->color_texture())), 12);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(what_cannot_be_multisampled_is_refused, F, AllBackends)
{
	F fixture;
	BOOST_REQUIRE_MESSAGE(fixture.renderer, "renderer unavailable: " << fixture.error);
	std::shared_ptr<Renderer> const renderer = fixture.renderer;
	for (int samples : {0, -4, 3, 6, 16, 1024})
		BOOST_CHECK_THROW(target_of(renderer, samples), std::invalid_argument);
	RenderTargetFormat format;
	format.color_formats = {PixelFormat::A8R8G8B8};
	format.samples = 4;
	auto const refused = [&](auto change) {
		RenderTargetFormat f = format;
		change(f);
		BOOST_CHECK_THROW(renderer->create_render_target(16, 16, f), std::invalid_argument);
	};
	refused([](RenderTargetFormat &f) { f.layers = 2; });
	refused([](RenderTargetFormat &f) { f.cube = true; });
	refused([](RenderTargetFormat &f) { f.readable_depth = true; });
	refused([](RenderTargetFormat &f) { f.color_formats = {}; f.readable_depth = true; });
	// formats not every device can resolve
	for (PixelFormat pixel_format : {PixelFormat::R32F, PixelFormat::R32G32B32A32F, PixelFormat::R8UI})
		refused([&](RenderTargetFormat &f) { f.color_formats = {PixelFormat::A8R8G8B8, pixel_format}; });
	BOOST_CHECK_EQUAL(renderer->create_render_target(16, 16, format)->samples(), 4);
	BOOST_CHECK_EQUAL(renderer->create_render_target(16, 16, PixelFormat::A8R8G8B8)->samples(), 1);
}

BOOST_AUTO_TEST_SUITE_END()
