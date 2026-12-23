// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

// Rectangles of a texture uploaded, the same on every renderer that draws: Texture::write(rects) sends only those rectangles of
// level 0, when its mapping ends or by batch_upload_textures() and stream_textures() after Mapping::release(); what the GPU has
// elsewhere stays as it was, whatever the CPU copy holds there.  Rectangles written and not sent add up; a whole write sends the whole,
// and so does the first send of a texture (the GPU has nothing of it yet).  What cannot be sent so is refused.
//
// What the GPU has is read back by download() into the CPU copy.

#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <vector>

#include <boost/test/unit_test.hpp>

#include "image.h"
#include "pixel.h"
#include "render_target.h"
#include "test_backends.h"
#include "texture.h"

using namespace edge;

namespace
{

int const W = 16, H = 8;      // (not square: a rectangle that swaps x and y shows)

std::shared_ptr<Texture> texture_of(Renderer &renderer)
{
	return renderer.create_texture(W, H, PixelFormat::A8R8G8B8, TextureUsage());
}

/// Every byte of the CPU copy @p value, sent whole.
void send_whole(Texture &texture, std::uint8_t value)
{
	auto texels = texture.write(Contents::DISCARD);
	std::memset(texels.data(), value, texels.size());
}

/// Every byte of the CPU copy @p value, through a mapping of @p rects: sent when it ends, unless @p release.
void write_rects(Texture &texture, std::vector<TextureRect> const &rects, std::uint8_t value, bool release = false)
{
	auto texels = texture.write(rects);
	BOOST_REQUIRE_EQUAL(texels.size(), std::size_t(W) * H * 4);
	std::memset(texels.data(), value, texels.size());
	if (release)
		texels.release();
}

/// What the GPU has, a byte a texel (each texel's four bytes the same, or 0xFF where they are not).
std::vector<std::uint8_t> on_gpu(Texture &texture)
{
	// what is read back is the GPU's: the copy forgotten first, through the view that sends nothing
	auto const copy = texture.pixels<rove::bgra<std::uint8_t>>();
	for (int y = 0; y < H; ++y)
		for (int x = 0; x < W; ++x)
			copy(x, y) = rove::bgra<std::uint8_t>(0xEE, 0xEE, 0xEE, 0xEE);
	texture.download();
	auto const bytes = texture.read().as<std::uint8_t const>();
	std::vector<std::uint8_t> out(std::size_t(W) * H);
	for (std::size_t i = 0; i < out.size(); ++i)
	{
		std::uint8_t const *t = &bytes[4 * i];
		out[i] = t[0] == t[1] && t[1] == t[2] && t[2] == t[3] ? t[0] : 0xFF;
	}
	return out;
}

bool inside(std::vector<TextureRect> const &rects, int x, int y)
{
	for (TextureRect const &r : rects)
		if (x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height)
			return true;
	return false;
}

/// Each texel of @p got is @p in inside @p rects and @p out outside them.
void check(std::vector<std::uint8_t> const &got, std::vector<TextureRect> const &rects, int in, int out)
{
	int wrong = 0;
	for (int y = 0; y < H; ++y)
		for (int x = 0; x < W; ++x)
		{
			int const want = inside(rects, x, y) ? in : out;
			if (int(got[std::size_t(y) * W + x]) != want && wrong++ < 4)
				BOOST_ERROR("texel " << x << ", " << y << " is " << int(got[std::size_t(y) * W + x]) << ", not " << want);
		}
	BOOST_TEST(wrong == 0);
}

std::vector<TextureRect> const SOME{{2, 1, 5, 3}, {11, 4, 5, 4}};      // (the second at the right and bottom edges)

}

BOOST_AUTO_TEST_SUITE(texture_rect_uploads)

BOOST_AUTO_TEST_CASE_TEMPLATE(only_the_rectangles_written_are_sent_when_the_mapping_ends, F, Backends)
{
	F fixture;
	BOOST_REQUIRE_MESSAGE(fixture.renderer, "renderer unavailable: " << fixture.error);
	auto const texture = texture_of(*fixture.renderer);
	send_whole(*texture, 0x11);
	write_rects(*texture, SOME, 0x77);                       // the whole copy written, two rectangles of it sent
	check(on_gpu(*texture), SOME, 0x77, 0x11);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(rectangles_released_add_up_and_are_sent_by_a_batch_or_a_stream, F, Backends)
{
	F fixture;
	auto const &renderer = fixture.renderer;
	BOOST_REQUIRE_MESSAGE(renderer, "renderer unavailable: " << fixture.error);
	auto const texture = texture_of(*renderer);
	send_whole(*texture, 0x11);
	write_rects(*texture, {SOME[0]}, 0x33, true);
	write_rects(*texture, {SOME[1]}, 0x33, true);
	renderer->batch_upload_textures({texture});
	check(on_gpu(*texture), SOME, 0x33, 0x11);

	std::vector<TextureRect> const more{{0, 0, 3, 2}};
	write_rects(*texture, more, 0x55, true);
	auto const target = renderer->create_render_target(8, 8, PixelFormat::A8R8G8B8);
	renderer->begin_frame();
	renderer->stream_textures({texture});                  // riding in the frame
	renderer->begin_pass(target);
	renderer->end_pass();
	renderer->finish_frame();
	std::vector<std::uint8_t> const got = on_gpu(*texture);
	for (int y = 0; y < H; ++y)
		for (int x = 0; x < W; ++x)
		{
			int const want = inside(more, x, y) ? 0x55 : inside(SOME, x, y) ? 0x33 : 0x11;
			BOOST_TEST(int(got[std::size_t(y) * W + x]) == want, "texel " << x << ", " << y);
		}
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_whole_write_among_rectangles_sends_the_whole, F, Backends)
{
	F fixture;
	auto const &renderer = fixture.renderer;
	BOOST_REQUIRE_MESSAGE(renderer, "renderer unavailable: " << fixture.error);
	auto const texture = texture_of(*renderer);
	send_whole(*texture, 0x11);
	write_rects(*texture, SOME, 0x22, true);
	{
		auto texels = texture->write();
		std::memset(texels.data(), 0x44, texels.size());
		texels.release();
	}
	write_rects(*texture, {{0, 0, 1, 1}}, 0x44, true);
	renderer->batch_upload_textures({texture});
	check(on_gpu(*texture), {}, 0, 0x44);

	write_rects(*texture, {{0, 0, 1, 1}}, 0x66);           // and once sent, rectangles alone again
	check(on_gpu(*texture), {{0, 0, 1, 1}}, 0x66, 0x44);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_texture_never_sent_is_sent_whole_whatever_rectangles_name, F, Backends)
{
	F fixture;
	BOOST_REQUIRE_MESSAGE(fixture.renderer, "renderer unavailable: " << fixture.error);
	auto const texture = texture_of(*fixture.renderer);
	write_rects(*texture, SOME, 0x5A);
	check(on_gpu(*texture), {}, 0, 0x5A);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(what_cannot_be_sent_by_rectangles_is_refused_and_nothing_written, F, AllBackends)
{
	F fixture;
	auto const &renderer = fixture.renderer;
	BOOST_REQUIRE_MESSAGE(renderer, "renderer unavailable: " << fixture.error);
	auto const texture = texture_of(*renderer);
	for (TextureRect const &r : {TextureRect{-1, 0, 2, 2}, TextureRect{0, -1, 2, 2}, TextureRect{15, 0, 2, 2}, TextureRect{0, 7, 2, 2},
			 TextureRect{0, 0, 0, 2}, TextureRect{0, 0, 2, 0}, TextureRect{0, 0, W + 1, 1}})
		BOOST_CHECK_THROW((void)texture->write({SOME[0], r}), std::out_of_range);
	BOOST_CHECK_THROW((void)texture->write(std::vector<TextureRect>{}), std::invalid_argument);

	TextureUsage mips;
	mips.mipmaps = true;
	TextureUsage layers;
	layers.array_layers = 2;
	TextureUsage levels;
	levels.provided_mip_levels = 2;
	TextureUsage no_copy;
	no_copy.keep_cpu_copy = false;
	for (TextureUsage const &usage : {mips, layers, levels, no_copy})
		BOOST_CHECK_THROW((void)renderer->create_texture(W, H, PixelFormat::A8R8G8B8, usage)->write({SOME[0]}), std::logic_error);
	BOOST_CHECK_THROW((void)renderer->create_texture(W, H, PixelFormat::BC1, TextureUsage())->write({{0, 0, 4, 4}}), std::logic_error);
}

BOOST_AUTO_TEST_SUITE_END()
