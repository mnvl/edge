// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

// Contract of the passes over a finished picture: Fxaa (fxaa.h) smooths the steps of hard edges and leaves the rest as it was; Bloom
// (bloom.h) spreads what is brighter than a threshold and adds it back.  On every backend that draws; the null renderer for what they
// refuse.

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <stdexcept>
#include <vector>

#include <boost/test/unit_test.hpp>

#include "bloom.h"
#include "camera.h"
#include "draw_call.h"
#include "fxaa.h"
#include "image.h"
#include "material.h"
#include "pixel.h"
#include "render_target.h"
#include "test_backends.h"
#include "test_fixture.h"
#include "test_shader_quad.h"
#include "texture.h"

using namespace edge;

namespace
{

int const SIZE = 32;

/// A grey picture, texel (x, y) of value(x, y), alpha 0.
template <class F> std::shared_ptr<Texture> grey_picture(std::shared_ptr<Renderer> const &renderer, F value)
{
	std::shared_ptr<Texture> const texture = renderer->create_texture(SIZE, SIZE, PixelFormat::A8R8G8B8);
	auto mapping = texture->write(Contents::DISCARD);
	auto *bytes = mapping.template as<uint8_t>().data();
	for (int y = 0; y < SIZE; ++y)
		for (int x = 0; x < SIZE; ++x)
		{
			uint8_t const v = value(x, y);
			uint8_t const t[4] = {v, v, v, 0};
			std::memcpy(bytes + (size_t(y) * SIZE + x) * 4, t, 4);
		}
	mapping.unmap();
	return texture;
}

std::vector<std::array<uint8_t, 4>> smoothed(std::shared_ptr<Renderer> const &renderer, std::shared_ptr<Texture> const &source)
{
	Fxaa fxaa(renderer);
	std::shared_ptr<RenderTarget> const target = renderer->create_render_target(SIZE, SIZE, PixelFormat::A8R8G8B8);
	renderer->begin_frame();
	renderer->begin_pass(target);
	fxaa.draw(source);
	renderer->end_pass();
	renderer->finish_frame();
	target->color_texture()->download();
	auto mapping = target->color_texture()->read();
	auto const *texels = mapping.template as<std::array<uint8_t, 4> const>().data();
	std::vector<std::array<uint8_t, 4>> out(texels, texels + SIZE * SIZE);
	mapping.unmap();
	return out;
}

/// A SIZE x SIZE half float picture, black but for a square of side 2 `half` in the middle of `colour`, then bloomed and drawn alone
/// (times `intensity`) over a target cleared to `under`; the target's red, row by row.
struct Bloomed
{
	std::vector<float> red;
	float at(int x, int y) const { return red[size_t(y) * SIZE + x]; }
};

Bloomed bloomed(std::shared_ptr<Renderer> const &renderer, float colour, float threshold, float intensity, float under = 0.0f)
{
	std::shared_ptr<RenderTarget> const scene = renderer->create_render_target(SIZE, SIZE, PixelFormat::R16G16B16A16F);
	std::shared_ptr<RenderTarget> const picture = renderer->create_render_target(SIZE, SIZE, PixelFormat::R32G32B32A32F);
	ShaderQuad square(renderer, "test_flat.frag");
	square.material->set_extra_parameter(0, rove::vec<4>(colour, colour, colour, 1));
	square.draw->commit();
	Bloom bloom(renderer, SIZE, SIZE, 4);
	renderer->begin_frame();
	renderer->begin_pass(scene);
	renderer->set_viewport(14, 14, 4, 4);
	square.draw->execute();
	renderer->end_pass();
	bloom.render(scene->color_texture(), threshold);
	RenderPassClearState clear;
	clear.clear_color_r = under;
	renderer->begin_pass(picture, clear);
	bloom.draw(intensity);
	renderer->end_pass();
	renderer->finish_frame();
	picture->color_texture()->download();
	Image<rove::rgba<float>> const image(picture->color_texture()->template pixels<rove::rgba<float>>());
	Bloomed result;
	for (int y = 0; y < SIZE; ++y)
		for (int x = 0; x < SIZE; ++x)
			result.red.push_back(image.at(x, y).r);
	return result;
}

}

BOOST_AUTO_TEST_SUITE(post)

BOOST_AUTO_TEST_CASE_TEMPLATE(fxaa_leaves_what_has_no_edge_and_is_opaque, F, Backends)
{
	F fixture;
	BOOST_REQUIRE_MESSAGE(fixture.renderer, "renderer unavailable: " << fixture.error);
	// a gentle ramp: no edge in it
	auto const out = smoothed(fixture.renderer, grey_picture(fixture.renderer, [](int x, int) { return uint8_t(50 + x * 2); }));
	for (int y = 0; y < SIZE; ++y)
		for (int x = 0; x < SIZE; ++x)
		{
			BOOST_CHECK_LE(std::abs(int(out[y * SIZE + x][0]) - (50 + x * 2)), 1);
			BOOST_CHECK_EQUAL(int(out[y * SIZE + x][3]), 255);
		}
}

BOOST_AUTO_TEST_CASE_TEMPLATE(fxaa_smooths_a_staircase_and_only_it, F, Backends)
{
	F fixture;
	BOOST_REQUIRE_MESSAGE(fixture.renderer, "renderer unavailable: " << fixture.error);
	// white above a line of slope 1/2, black below
	auto const value = [](int x, int y) { return uint8_t(y < 10 + x / 2 ? 255 : 0); };
	auto const out = smoothed(fixture.renderer, grey_picture(fixture.renderer, value));
	int between = 0;
	for (int y = 0; y < SIZE; ++y)
		for (int x = 0; x < SIZE; ++x)
		{
			int const v = out[y * SIZE + x][0];
			int const from_edge = std::abs(y - (10 + x / 2));
			if (from_edge > 3)
				BOOST_CHECK_LE(std::abs(v - int(value(x, y))), 1);
			else if (v > 20 && v < 235)
				++between;
		}
	BOOST_CHECK_GT(between, SIZE / 2);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(fxaa_does_not_wrap_the_picture_s_edges, F, Backends)
{
	F fixture;
	BOOST_REQUIRE_MESSAGE(fixture.renderer, "renderer unavailable: " << fixture.error);
	auto const out = smoothed(fixture.renderer, grey_picture(fixture.renderer, [](int x, int) { return uint8_t(x == SIZE - 1 ? 255 : 0); }));
	for (int y = 0; y < SIZE; ++y)
		BOOST_CHECK_LE(int(out[y * SIZE][0]), 1);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(bloom_spreads_a_bright_square_evenly_and_fading, F, Backends)
{
	F fixture;
	BOOST_REQUIRE_MESSAGE(fixture.renderer, "renderer unavailable: " << fixture.error);
	Bloomed const b = bloomed(fixture.renderer, 8.0f, 1.0f, 1.0f);
	BOOST_CHECK_GT(b.at(16, 16), b.at(21, 16));
	BOOST_CHECK_GT(b.at(21, 16), b.at(27, 16));
	BOOST_CHECK_GT(b.at(21, 16), 0.05f);              // out past the square (which ends at 18)
	BOOST_CHECK_LT(b.at(0, 0), b.at(16, 16) / 20);
	// the same on every side
	for (int d : {3, 6, 9})
	{
		float const right = b.at(16 + d, 16);
		BOOST_CHECK_SMALL(b.at(15 - d, 16) - right, 0.02f);
		BOOST_CHECK_SMALL(b.at(16, 16 + d) - right, 0.02f);
		BOOST_CHECK_SMALL(b.at(16, 15 - d) - right, 0.02f);
	}
}

BOOST_AUTO_TEST_CASE_TEMPLATE(bloom_takes_only_what_is_over_the_threshold_and_adds_it_by_the_intensity, F, Backends)
{
	F fixture;
	BOOST_REQUIRE_MESSAGE(fixture.renderer, "renderer unavailable: " << fixture.error);
	for (float v : bloomed(fixture.renderer, 0.9f, 1.0f, 1.0f).red)
		BOOST_CHECK_SMALL(v, 1e-4f);
	Bloomed const once = bloomed(fixture.renderer, 8.0f, 1.0f, 0.5f);
	Bloomed const over = bloomed(fixture.renderer, 8.0f, 1.0f, 1.0f, 0.25f);
	for (int x : {16, 21, 27})
		BOOST_CHECK_CLOSE(over.at(x, 16), 0.25f + 2 * once.at(x, 16), 2.0);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_passes_refuse_what_they_cannot_do, F, AllBackends)
{
	F fixture;
	BOOST_REQUIRE_MESSAGE(fixture.renderer, "renderer unavailable: " << fixture.error);
	std::shared_ptr<Renderer> const renderer = fixture.renderer;
	BOOST_CHECK_THROW(Fxaa(nullptr), std::invalid_argument);
	BOOST_CHECK_THROW(Bloom(nullptr, 8, 8, 1), std::invalid_argument);
	BOOST_CHECK_THROW(Bloom(renderer, 8, 8, 0), std::invalid_argument);
	BOOST_CHECK_THROW(Bloom(renderer, 64, 8, 4), std::invalid_argument);        // the fourth level would have no rows
	BOOST_CHECK_THROW(Bloom(renderer, 0, 8, 1), std::invalid_argument);
	Bloom bloom(renderer, SIZE, SIZE, 2);
	auto const source = grey_picture(renderer, [](int, int) { return uint8_t(0); });      // (written: an unwritten texture has no layout)
	std::shared_ptr<RenderTarget> const target = renderer->create_render_target(16, 16, PixelFormat::A8R8G8B8);
	renderer->begin_frame();
	BOOST_CHECK_THROW(bloom.render(nullptr, 1), std::invalid_argument);
	BOOST_CHECK_THROW(bloom.render(renderer->create_texture(16, 16, PixelFormat::A8R8G8B8), 1), std::invalid_argument);     // not its size
	BOOST_CHECK_THROW(bloom.render(source, -1), std::invalid_argument);
	BOOST_CHECK_THROW(bloom.render(source, std::numeric_limits<float>::quiet_NaN()), std::invalid_argument);
	renderer->begin_pass(target);
	BOOST_CHECK_THROW(bloom.draw(1), std::logic_error);                         // nothing rendered yet
	BOOST_CHECK_THROW(bloom.render(source, 1), std::logic_error);               // inside a pass
	renderer->end_pass();
	bloom.render(source, 1);
	renderer->begin_pass(target);
	BOOST_CHECK_THROW(bloom.draw(-1), std::invalid_argument);
	bloom.draw(1);
	renderer->end_pass();
	renderer->finish_frame();
}

BOOST_AUTO_TEST_SUITE_END()
