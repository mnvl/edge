// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

// Contract: a material's own vertex shader may sample the material's textures
// (a sea displaced by a height texture, say).  The descriptor set layout has to
// make the samplers visible to the vertex stage for that; MoltenVK happens to
// sample them regardless, so on it these cases pass either way, but under the
// validation layers or a stricter driver a fragment-only layout fails them.

#include "test_fixture.h"
#include <boost/test/unit_test.hpp>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "camera.h"
#include "draw_call.h"
#include "material.h"
#include "pixel.h"
#include "render_target.h"
#include "shader_program.h"
#include "test_backends.h"
#include "test_vulkan_fixture.h"
#include "texture.h"
#include "vertex.h"
#include "vertex_traits.h"

using namespace edge;

namespace
{

int const TARGET_SIZE = 64;
uint32_t const WHITE = 0x00FFFFFFu;
uint32_t const BLUE = 0x000000FFu;

/// A texture all of one colour, its red as given.
std::shared_ptr<Texture> plain(std::shared_ptr<Renderer> const &renderer, uint8_t red)
{
	std::shared_ptr<Texture> texture = renderer->create_texture(2, 2, PixelFormat::X8R8G8B8);
	auto texture_mapping = texture->write(Contents::DISCARD);
	unsigned *p = texture_mapping.as<unsigned>().data();
	BOOST_REQUIRE(p);
	p[0] = p[1] = p[2] = p[3] = 0xFF000000u | (uint32_t(red) << 16);
	texture_mapping.unmap();
	return texture;
}

// The left half of the screen: x from -1 to 0.
struct LeftHalf
{
	std::shared_ptr<VertexBuffer> vb;
	std::shared_ptr<IndexBuffer> ib;
	std::shared_ptr<Camera> camera;
	std::shared_ptr<RenderTarget> target;

	explicit LeftHalf(std::shared_ptr<Renderer> const &renderer)
	{
		vb = renderer->create_vertex_buffer(VertexTraits::of<VERTEX_PT>(), sizeof(VERTEX_PT) * 4);
		auto vb_mapping = vb->write(Contents::DISCARD);
		VERTEX_PT *v = vb_mapping.as<VERTEX_PT>().data();
		BOOST_REQUIRE(v);
		v[0].position = rove::vec<3>(-1.0f, -1.0f, 0.0f);
		v[1].position = rove::vec<3>( 0.0f, -1.0f, 0.0f);
		v[2].position = rove::vec<3>( 0.0f,  1.0f, 0.0f);
		v[3].position = rove::vec<3>(-1.0f,  1.0f, 0.0f);
		vb_mapping.unmap();
		ib = renderer->create_index_buffer(IndexFormat::U16, sizeof(INDEX_U16) * 6);
		auto ib_mapping = ib->write(Contents::DISCARD);
		INDEX_U16 *idx = ib_mapping.as<INDEX_U16>().data();
		BOOST_REQUIRE(idx);
		idx[0] = 0; idx[1] = 1; idx[2] = 2; idx[3] = 0; idx[4] = 2; idx[5] = 3;
		ib_mapping.unmap();
		camera = std::make_shared<Camera>();
		camera->set_orthographic_projection(2.0f, 2.0f, 0.0f, 2.0f);
		camera->look_at(rove::vec<3>(0, 0, 1), rove::vec<3>(0, 0, 0), rove::vec<3>(0, 1, 0));
		target = renderer->create_render_target(TARGET_SIZE, TARGET_SIZE, PixelFormat::X8R8G8B8);
	}

	/// The quad moved by the texture's red, in a pass that finishes the frame begun; the colour a quarter of the way across, three quarters of the way across.
	std::pair<uint32_t, uint32_t> moved_by(std::shared_ptr<Renderer> const &renderer, std::shared_ptr<Texture> const &texture)
	{
		std::shared_ptr<Material> material = renderer->create_material();
		material->set_diffuse_texture(texture);
		material->set_cull_mode(Material::CullMode::NONE);
		material->set_shader_program(renderer->create_shader_program(
			edge::test_shader("test_vertex_texture.vert"), edge::test_shader("test_vertex_texture.frag")));

		std::shared_ptr<DrawCall> draw_call = renderer->create_draw_call();
		draw_call->set_vertex_buffer(vb);
		draw_call->set_index_buffer(ib);
		draw_call->set_material(material);
		draw_call->set_camera(camera);
		draw_call->set_triangles_count(2);
		draw_call->set_always_visible(true);
		draw_call->commit();

		RenderPassClearState clear;
		clear.clear_color = true;
		clear.clear_color_r = 0.0f;
		clear.clear_color_g = 0.0f;
		clear.clear_color_b = 1.0f;
		clear.clear_color_a = 1.0f;
		clear.clear_depth = true;
		clear.clear_depth_value = 1.0f;
		renderer->begin_pass(target, clear);
		draw_call->execute();
		renderer->end_pass();
		renderer->finish_frame();

		std::shared_ptr<Texture> color = target->color_texture();
		color->download();
		auto color_mapping = color->read();
		uint32_t const *pixels = color_mapping.as<uint32_t const>().data();
		BOOST_REQUIRE(pixels);
		int const row = (TARGET_SIZE / 2) * TARGET_SIZE;
		std::pair<uint32_t, uint32_t> out(pixels[row + TARGET_SIZE / 4] & 0x00FFFFFFu,
			pixels[row + 3 * TARGET_SIZE / 4] & 0x00FFFFFFu);
		color_mapping.unmap();
		return out;
	}

	std::pair<uint32_t, uint32_t> render(std::shared_ptr<Renderer> const &renderer, uint8_t red)
	{
		std::shared_ptr<Texture> const texture = plain(renderer, red);
		renderer->begin_frame();
		return moved_by(renderer, texture);
	}
};

/// A render target that takes the GPU long to draw: many quads over all of it, one over the other, of which only the last is what the frame leaves there.
struct SlowTarget
{
	static int const SIZE = 2048, QUADS = 48;
	std::shared_ptr<RenderTarget> target;
	std::shared_ptr<Camera> camera = std::make_shared<Camera>();
	std::shared_ptr<Material> of_red[2];                    // no red, full red
	std::vector<std::shared_ptr<VertexBuffer>> heights;      // each nearer than the one before, the last by far
	std::shared_ptr<IndexBuffer> ib;

	explicit SlowTarget(std::shared_ptr<Renderer> const &renderer):
		target(renderer->create_render_target(SIZE, SIZE, PixelFormat::R32G32B32A32F, true))
	{
		camera->set_orthographic_projection(2.0f, 2.0f, 0.0f, 2.0f);
		camera->look_at(rove::vec<3>(0, 0, 1), rove::vec<3>(0, 0, 0), rove::vec<3>(0, 1, 0));
		for (int red = 0; red < 2; ++red)
		{
			of_red[red] = renderer->create_material();
			of_red[red]->set_diffuse_texture(plain(renderer, red ? 255 : 0));
			of_red[red]->set_cull_mode(Material::CullMode::NONE);
			of_red[red]->set_shader_program(renderer->create_shader_program(edge::test_shader("test_frame.vert"), edge::test_shader("test_sample.frag")));
		}
		for (int i = 0; i <= QUADS; ++i)
		{
			float const z = i == QUADS ? 0.99f : -0.99f + 0.001f * float(i);       // (depths of 0.995 down, then 0.005)
			std::shared_ptr<VertexBuffer> const vb = renderer->create_vertex_buffer(VertexTraits::of<VERTEX_PT>(), sizeof(VERTEX_PT) * 4);
			auto mapping = vb->write(Contents::DISCARD);
			VERTEX_PT *const v = mapping.as<VERTEX_PT>().data();
			BOOST_REQUIRE(v);
			for (int k = 0; k < 4; ++k)
			{
				v[k].position = rove::vec<3>(k == 1 || k == 2 ? 1.0f : -1.0f, k >= 2 ? 1.0f : -1.0f, z);
				v[k].texcoords = rove::vec<2>(0.5f, 0.5f);
			}
			mapping.unmap();
			heights.push_back(vb);
		}
		ib = renderer->create_index_buffer(IndexFormat::U16, sizeof(INDEX_U16) * 6);
		auto mapping = ib->write(Contents::DISCARD);
		INDEX_U16 *const idx = mapping.as<INDEX_U16>().data();
		BOOST_REQUIRE(idx);
		idx[0] = 0; idx[1] = 1; idx[2] = 2; idx[3] = 0; idx[4] = 2; idx[5] = 3;
		mapping.unmap();
	}

	/// A pass of the frame begun: quads of the other red, then (`last`) the nearest of the red asked for.
	void draw(std::shared_ptr<Renderer> const &renderer, int red, bool last)
	{
		RenderPassClearState clear;
		clear.clear_color_r = red ? 0.0f : 1.0f;
		clear.clear_depth_value = 1.0f;
		renderer->begin_pass(target, clear);
		for (int i = 0; i < QUADS + int(last); ++i)
		{
			std::shared_ptr<DrawCall> const call = renderer->create_draw_call();
			call->set_vertex_buffer(heights[size_t(i)]);
			call->set_index_buffer(ib);
			call->set_material(of_red[i == QUADS ? red : 1 - red]);
			call->set_camera(camera);
			call->set_triangles_count(2);
			call->set_always_visible(true);
			call->commit();
			call->execute();
		}
		renderer->end_pass();
	}
};

}

BOOST_AUTO_TEST_SUITE(vertex_texture)

BOOST_AUTO_TEST_CASE_TEMPLATE(a_vertex_shader_reads_the_material_s_texture, F, edge::Backends)
{
	F fixture;
	auto const &renderer = fixture.renderer;
	BOOST_REQUIRE_MESSAGE(renderer, "renderer unavailable: " << fixture.error);
	LeftHalf quad(renderer);

	std::pair<uint32_t, uint32_t> still = quad.render(renderer, 0);
	BOOST_CHECK_EQUAL(still.first, WHITE);
	BOOST_CHECK_EQUAL(still.second, BLUE);

	std::pair<uint32_t, uint32_t> moved = quad.render(renderer, 255);     // red 1: one unit right
	BOOST_CHECK_EQUAL(moved.first, BLUE);
	BOOST_CHECK_EQUAL(moved.second, WHITE);
}

/// What an earlier pass of the frame drew is there for a vertex shader as it is for a fragment shader (drops of rain lit through a shadow map): all of it, not what the frame
/// before left in the target, nor what is half drawn.  The pass is slow, and all of it but its last quad is the wrong red.  (A driver may wait for more
/// than a barrier asks: on an NVIDIA card this held with a barrier for the fragment stage alone.)
BOOST_AUTO_TEST_CASE_TEMPLATE(a_vertex_shader_reads_what_the_pass_before_it_drew, F, edge::Backends)
{
	F fixture;
	auto const &renderer = fixture.renderer;
	BOOST_REQUIRE_MESSAGE(renderer, "renderer unavailable: " << fixture.error);
	LeftHalf quad(renderer);
	SlowTarget slow(renderer);
	for (int frame = 0; frame < 6; ++frame)
	{
		int const red = frame % 2;
		renderer->begin_frame();
		slow.draw(renderer, red, true);
		std::pair<uint32_t, uint32_t> const seen = quad.moved_by(renderer, slow.target->color_texture());
		BOOST_CHECK_MESSAGE(seen.first == (red ? BLUE : WHITE) && seen.second == (red ? WHITE : BLUE),
			"frame " << frame << " of red " << red << ": the quad was moved by another red (" << std::hex << seen.first << ", " << seen.second << ")");
	}
}

/// The same of a readable depth: near nothing under the last quad (the quad stays), near 1 without it (it moves a whole unit).
BOOST_AUTO_TEST_CASE_TEMPLATE(a_vertex_shader_reads_the_depth_the_pass_before_it_left, F, edge::Backends)
{
	F fixture;
	auto const &renderer = fixture.renderer;
	BOOST_REQUIRE_MESSAGE(renderer, "renderer unavailable: " << fixture.error);
	LeftHalf quad(renderer);
	SlowTarget slow(renderer);
	for (int frame = 0; frame < 6; ++frame)
	{
		bool const last = frame % 2 == 0;
		renderer->begin_frame();
		slow.draw(renderer, 0, last);
		std::pair<uint32_t, uint32_t> const seen = quad.moved_by(renderer, slow.target->depth_texture());
		BOOST_CHECK_MESSAGE(seen.first == (last ? WHITE : BLUE) && seen.second == (last ? BLUE : WHITE),
			"frame " << frame << (last ? " with" : " without") << " the near quad: the quad was moved by another depth (" << std::hex << seen.first << ", " << seen.second << ")");
	}
}

BOOST_AUTO_TEST_SUITE_END()
