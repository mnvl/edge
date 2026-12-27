// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#pragma once

// A test's fragment shader run over a small float target: for what a shader include computes.

#include <memory>
#include <string>

#include "camera.h"
#include "draw_call.h"
#include "image.h"
#include "material.h"
#include "render_target.h"
#include "renderer.h"
#include "test_fixture.h"
#include "texture.h"
#include "vertex.h"
#include "vertex_buffer.h"
#include "vertex_traits.h"

namespace edge
{

struct ShaderQuad
{
	std::shared_ptr<Renderer> renderer;
	std::shared_ptr<Material> material;
	std::shared_ptr<RenderTarget> target;
	std::shared_ptr<DrawCall> draw;

	ShaderQuad(std::shared_ptr<Renderer> const &renderer_, std::string const &fragment):
		renderer(renderer_),
		material(renderer->create_material()),
		target(renderer->create_render_target(4, 4, PixelFormat::R32G32B32A32F)),
		draw(renderer->create_draw_call())
	{
		std::shared_ptr<VertexBuffer> const triangle = renderer->create_vertex_buffer(VertexTraits::of<VERTEX_PT>(), sizeof(VERTEX_PT) * 3);
		auto vertices = triangle->write(Contents::DISCARD);
		auto *v = vertices.template as<VERTEX_PT>().data();
		float const xy[3][2] = {{-1, -1}, {3, -1}, {-1, 3}};
		for (int i = 0; i < 3; ++i)
		{
			v[i].position = rove::vec<3>(xy[i][0], xy[i][1], 0);
			v[i].texcoords = rove::vec<2>(0, 0);
		}
		vertices.unmap();
		material->set_shader_program(renderer->create_shader_program("copy_vertex.spv", test_shader(fragment)));
		material->set_cull_mode(Material::CullMode::NONE);
		material->set_zwrite_enabled(false);
		draw->set_vertex_buffer(triangle);
		draw->set_material(material);
		draw->set_camera(std::make_shared<Camera>());
		draw->set_triangles_count(1);
		draw->set_always_visible(true);
	}

	/// The colour the shader gives the target's pixels, as the material is now.
	rove::vec<3> pixel()
	{
		draw->commit();
		renderer->begin_frame();
		renderer->begin_pass(target);
		draw->execute();
		renderer->end_pass();
		renderer->finish_frame();
		target->color_texture()->download();
		Image<rove::rgba<float>> const image(target->color_texture()->template pixels<rove::rgba<float>>());
		rove::rgba<float> const c = image.at(1, 1);
		return rove::vec<3>(c.r, c.g, c.b);
	}
};

}
