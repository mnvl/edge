// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

// Contract of sun shadows: how a view is split into cascades, the light's camera fitted to each (shadow_cascade.h), and the lookup
// that reads the map (edge_shadow.glsl).  A cascade must hold every point of its slice of the view and what stands up-light of it, and
// must not shimmer: as the view moves its texels stay where they were in the world, and as it turns they stay their size.  The lookup is
// held to pixels on every backend that draws.

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <stdexcept>
#include <vector>

#include <boost/test/unit_test.hpp>

#include "camera.h"
#include "draw_call.h"
#include "image.h"
#include "material.h"
#include "render_target.h"
#include "shadow_cascade.h"
#include "test_backends.h"
#include "test_fixture.h"
#include "texture.h"
#include "vertex.h"
#include "vertex_buffer.h"
#include "vertex_traits.h"

using namespace edge;

namespace
{

using vec3 = rove::vec<3>;

float const PI = 3.14159265f;

std::shared_ptr<Camera> view_from(vec3 const &eye, vec3 const &at)
{
	std::shared_ptr<Camera> camera = std::make_shared<Camera>();
	camera->set_perspective_projection(PI / 3, 16.0f / 9, 0.1f, 200.0f);
	camera->look_at(eye, at, vec3(0, 1, 0));
	return camera;
}

/// The eight corners, in the world, of what a perspective of 60 degrees and 16:9 sees from `near` to `far`.
std::vector<vec3> slice_corners(Camera const &camera, float near, float far)
{
	std::vector<vec3> corners;
	float const tan_y = std::tan(PI / 6), tan_x = tan_y * 16.0f / 9;
	for (float z : {near, far})
		for (float x : {-1.0f, 1.0f})
			for (float y : {-1.0f, 1.0f})
				corners.push_back(rove::transform_point(camera.inverted_view_matrix(), vec3(x * tan_x * z, y * tan_y * z, z)));
	return corners;
}

vec3 in_light(ShadowCascade const &cascade, vec3 const &point)
{
	return rove::project_point(cascade.camera->view_projection_matrix(), point);
}

std::shared_ptr<DrawCall> square(std::shared_ptr<Renderer> const &renderer, std::shared_ptr<Material> const &material,
	std::shared_ptr<Camera> const &camera, float half, float y)
{
	std::shared_ptr<VertexBuffer> const vb = renderer->create_vertex_buffer(VertexTraits::of<VERTEX_PT>(), sizeof(VERTEX_PT) * 6);
	auto vertices = vb->write(Contents::DISCARD);
	auto *v = vertices.as<VERTEX_PT>().data();
	float const xz[6][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, -1}, {1, 1}, {-1, 1}};
	for (int i = 0; i < 6; ++i)
	{
		v[i].position = vec3(xz[i][0] * half, y, xz[i][1] * half);
		v[i].texcoords = rove::vec<2>(0, 0);
	}
	vertices.unmap();
	std::shared_ptr<DrawCall> draw = renderer->create_draw_call();
	draw->set_vertex_buffer(vb);
	draw->set_material(material);
	draw->set_camera(camera);
	draw->set_triangles_count(2);
	draw->set_always_visible(true);
	draw->commit();
	return draw;
}

std::shared_ptr<Material> material_of(std::shared_ptr<Renderer> const &renderer, std::string const &vertex, std::string const &fragment)
{
	std::shared_ptr<Material> material = renderer->create_material();
	material->set_cull_mode(Material::CullMode::NONE);
	material->set_shader_program(renderer->create_shader_program(test_shader(vertex), test_shader(fragment)));
	return material;
}

}

BOOST_AUTO_TEST_SUITE(shadow)

BOOST_AUTO_TEST_CASE(splits_run_from_near_to_far_between_even_and_logarithmic)
{
	std::vector<float> const even = cascade_splits(1, 81, 4, 0.0f);
	std::vector<float> const log = cascade_splits(1, 81, 4, 1.0f);
	std::vector<float> const half = cascade_splits(1, 81, 4, 0.5f);
	float const expected_even[5] = {1, 21, 41, 61, 81}, expected_log[5] = {1, 3, 9, 27, 81};
	BOOST_REQUIRE_EQUAL(even.size(), 5u);
	for (int i = 0; i < 5; ++i)
	{
		BOOST_CHECK_CLOSE(even[i], expected_even[i], 1e-3);
		BOOST_CHECK_CLOSE(log[i], expected_log[i], 1e-3);
		BOOST_CHECK_CLOSE(half[i], (expected_even[i] + expected_log[i]) / 2, 1e-3);
	}
	BOOST_CHECK_EQUAL(cascade_splits(0.5f, 10, 1, 0.5f).size(), 2u);
	float const nan = std::numeric_limits<float>::quiet_NaN();
	BOOST_CHECK_THROW(cascade_splits(0, 10, 2, 0.5f), std::invalid_argument);
	BOOST_CHECK_THROW(cascade_splits(10, 10, 2, 0.5f), std::invalid_argument);
	BOOST_CHECK_THROW(cascade_splits(1, nan, 2, 0.5f), std::invalid_argument);
	BOOST_CHECK_THROW(cascade_splits(1, 10, 0, 0.5f), std::invalid_argument);
	BOOST_CHECK_THROW(cascade_splits(1, 10, 2, 1.5f), std::invalid_argument);
}

BOOST_AUTO_TEST_CASE(a_cascade_holds_its_slice_and_what_stands_up_light_of_it)
{
	std::vector<vec3> const lights = {{0, -1, 0}, {0, 1, 0}, {1, -1, 0.3f}, {-0.2f, -0.1f, 1}, {0, -5, 0.001f}};
	std::vector<std::pair<vec3, vec3>> const views = {{{0, 2, 0}, {0, 2, 10}}, {{50, 30, -20}, {0, 0, 0}}, {{-3, 1, 4}, {-9, 7, 2}}};
	for (vec3 const &light : lights)
		for (auto const &[eye, at] : views)
		{
			std::shared_ptr<Camera> const view = view_from(eye, at);
			ShadowCascade const cascade = fit_shadow_cascade(*view, 2, 30, light, 1024, 40);
			for (vec3 const &corner : slice_corners(*view, 2, 30))
			{
				for (vec3 const &point : {corner, corner - rove::direction(light) * 40.0f})
				{
					vec3 const n = in_light(cascade, point);
					BOOST_CHECK_MESSAGE(std::fabs(n.x) <= 1.0001f && std::fabs(n.y) <= 1.0001f && n.z >= -1e-4f && n.z <= 1.0001f,
						"outside: " << n.x << " " << n.y << " " << n.z);
				}
			}
			// depth grows along the light
			vec3 const centre = slice_corners(*view, 2, 30)[0];
			BOOST_CHECK_LT(in_light(cascade, centre).z, in_light(cascade, centre + rove::direction(light)).z);
		}
}

BOOST_AUTO_TEST_CASE(texels_stay_put_as_the_view_moves_and_their_size_as_it_turns)
{
	vec3 const light(0.4f, -1, 0.25f);
	ShadowCascade const first = fit_shadow_cascade(*view_from({0, 2, 0}, {0, 2, 10}), 1, 20, light, 512, 10);
	BOOST_CHECK_GT(first.texel_metres, 0.0f);
	for (int step = 1; step <= 20; ++step)
	{
		vec3 const moved(0.0137f * step, 0.0071f * step, 0.0193f * step);
		ShadowCascade const next = fit_shadow_cascade(*view_from(vec3(0, 2, 0) + moved, vec3(0, 2, 10) + moved), 1, 20, light, 512, 10);
		BOOST_CHECK_EQUAL(next.texel_metres, first.texel_metres);
		// a point of the world moves over the map by whole texels
		vec3 const a = in_light(first, {1, 0, 5}), b = in_light(next, {1, 0, 5});
		float const dx = (b.x - a.x) * 256, dy = (b.y - a.y) * 256;
		BOOST_CHECK_SMALL(dx - std::round(dx), 0.02f);
		BOOST_CHECK_SMALL(dy - std::round(dy), 0.02f);
	}
	for (int turn = 1; turn < 12; ++turn)
	{
		float const a = turn * PI / 6;
		ShadowCascade const next = fit_shadow_cascade(*view_from({0, 2, 0}, {10 * std::sin(a), 2, 10 * std::cos(a)}), 1, 20, light, 512, 10);
		BOOST_CHECK_EQUAL(next.texel_metres, first.texel_metres);
	}
}

BOOST_AUTO_TEST_CASE(a_cascade_is_refused_what_makes_none)
{
	std::shared_ptr<Camera> const view = view_from({0, 2, 0}, {0, 2, 10});
	float const nan = std::numeric_limits<float>::quiet_NaN();
	BOOST_CHECK_THROW(fit_shadow_cascade(*view, 0, 10, {0, -1, 0}, 512, 1), std::invalid_argument);
	BOOST_CHECK_THROW(fit_shadow_cascade(*view, 5, 5, {0, -1, 0}, 512, 1), std::invalid_argument);
	BOOST_CHECK_THROW(fit_shadow_cascade(*view, 1, 10, {0, 0, 0}, 512, 1), std::invalid_argument);
	BOOST_CHECK_THROW(fit_shadow_cascade(*view, 1, 10, {nan, -1, 0}, 512, 1), std::invalid_argument);
	BOOST_CHECK_THROW(fit_shadow_cascade(*view, 1, 10, {0, -1, 0}, 2, 1), std::invalid_argument);
	BOOST_CHECK_THROW(fit_shadow_cascade(*view, 1, 10, {0, -1, 0}, 512, -1), std::invalid_argument);
}

/// A square 4 m above a floor, the sun straight down: the floor under the square is dark, beside it lit, past the map lit.  From a
/// single map and from a layer of an array.
BOOST_AUTO_TEST_CASE_TEMPLATE(the_floor_under_a_square_is_in_its_shadow, F, Backends)
{
	F fixture;
	BOOST_REQUIRE_MESSAGE(fixture.renderer, "renderer unavailable: " << fixture.error);
	std::shared_ptr<Renderer> const renderer = fixture.renderer;

	// seen from above, 16 m square, 32 pixels: x grows with the column as the camera's right says
	std::shared_ptr<Camera> const above = std::make_shared<Camera>();
	above->set_orthographic_projection(16, 16, 0.0f, 100.0f);
	above->look_at({0, 50, 0}, {0, 0, 0}, {0, 0, 1});
	std::shared_ptr<Camera> const sun = std::make_shared<Camera>();
	sun->set_orthographic_projection(12, 12, 0.0f, 20.0f);
	sun->look_at({0, 10, 0}, {0, 0, 0}, {0, 0, 1});

	RenderTargetFormat depth_only;
	depth_only.readable_depth = true;
	std::shared_ptr<RenderTarget> const map = renderer->create_render_target(128, 128, depth_only);
	depth_only.layers = 2;
	std::shared_ptr<RenderTarget> const maps = renderer->create_render_target(128, 128, depth_only);

	std::shared_ptr<Material> const caster = material_of(renderer, "test_frame.vert", "test_no_output.frag");
	// (off centre, so that a lookup that turns the map over finds it elsewhere)
	std::shared_ptr<DrawCall> const floor = square(renderer, caster, sun, 5, 0);
	std::shared_ptr<DrawCall> roof = square(renderer, caster, sun, 1.5f, 4);
	roof->set_world_matrix(rove::translation_matrix(vec3(2, 0, 2.5f)));
	roof->commit();

	renderer->begin_frame();
	for (std::shared_ptr<RenderTarget> const &target : {map, maps->layer(1)})
	{
		renderer->begin_pass(target);
		floor->execute();
		roof->execute();
		renderer->end_pass();
	}
	renderer->begin_pass(maps->layer(0));         // layer 0: the floor alone, all lit
	floor->execute();
	renderer->end_pass();
	renderer->finish_frame();

	rove::matrix<4, 4> const light = sun->view_projection_matrix();
	renderer->set_frame_constants(&light, sizeof(light));
	renderer->set_global_shadow_texture(0, map->depth_texture());
	renderer->set_global_shadow_texture(1, maps->depth_texture());

	std::shared_ptr<Material> const receiver = material_of(renderer, "test_world_position.vert", "test_shadowed.frag");
	std::shared_ptr<DrawCall> const ground = square(renderer, receiver, above, 8, 0);
	std::shared_ptr<RenderTarget> const picture = renderer->create_render_target(32, 32, PixelFormat::R32G32B32A32F);

	// the floor point's pixel, through the camera that draws it
	auto const lit_at = [&](float x, float z) {
		vec3 const n = rove::project_point(above->view_projection_matrix(), vec3(x, 0, z));
		Image<rove::rgba<float>> const image(picture->color_texture()->template pixels<rove::rgba<float>>());
		return image.at(int((n.x * 0.5f + 0.5f) * 32), int((0.5f - n.y * 0.5f) * 32)).r;
	};

	for (int which = 0; which < 3; ++which)         // the map, layer 1 of the array, layer 0
	{
		receiver->set_extra_parameter(0, rove::vec<4>(which ? 1.0f : 0.0f, which == 1 ? 1.0f : 0.0f, 0, 0));
		ground->commit();
		renderer->begin_frame();
		renderer->begin_pass(picture);
		ground->execute();
		renderer->end_pass();
		renderer->finish_frame();
		picture->color_texture()->download();
		float const under = which == 2 ? 1.0f : 0.0f;
		BOOST_CHECK_CLOSE(lit_at(2, 2.5f) + 1, under + 1, 1.0);
		BOOST_CHECK_CLOSE(lit_at(-2, -2.5f), 1.0f, 1.0);          // the roof's mirror image across the map
		BOOST_CHECK_CLOSE(lit_at(2, -2.5f), 1.0f, 1.0);
		BOOST_CHECK_CLOSE(lit_at(-2, 2.5f), 1.0f, 1.0);
		BOOST_CHECK_CLOSE(lit_at(7, 7), 1.0f, 1.0);               // off the map
	}
}

BOOST_AUTO_TEST_SUITE_END()
