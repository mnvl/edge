// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

// The tangents edge makes for a mesh that brings none are those a glTF file would have brought: a normal map's green is up the picture,
// and a texture's v runs down it.

#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <vector>

#include <boost/test/unit_test.hpp>

#include <edge/generic_vertex.h>
#include <edge/model.h>
#include <edge/null_renderer.h>
#include <edge/static_mesh.h>
#include <edge/tangent_space.h>

#include "test_fixture.h"

namespace
{

using vec2 = rove::vec<2>;
using vec3 = rove::vec<3>;

std::vector<edge::GenericVertex> with_tangents(std::vector<vec3> const &positions, std::vector<vec2> const &uvs, vec3 normal, std::vector<unsigned> const &indices)
{
	std::vector<edge::GenericVertex> vertices(positions.size());
	for (std::size_t i = 0; i != positions.size(); ++i)
	{
		vertices[i].position = positions[i];
		vertices[i].texcoords = uvs[i];
		vertices[i].normal = normal;
	}
	edge::GenericVertex::format_type format = edge::GenericVertex::FORMAT_POSITION | edge::GenericVertex::FORMAT_NORMAL | edge::GenericVertex::FORMAT_TEXCOORDS;
	edge::generate_tangent_space(vertices, indices, format);
	BOOST_REQUIRE(format & edge::GenericVertex::FORMAT_TANGENT);
	BOOST_REQUIRE(format & edge::GenericVertex::FORMAT_BINORMAL);
	return vertices;
}

/// A square of the xy plane seen from +z, its corners from the lower left one round against the clock.
std::vector<edge::GenericVertex> square(std::array<vec2, 4> const &uvs)
{
	return with_tangents({{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}}, {uvs.begin(), uvs.end()}, {0, 0, 1}, {0, 1, 2, 0, 2, 3});
}

void check_frame(std::vector<edge::GenericVertex> const &vertices, vec3 tangent, vec3 binormal)
{
	for (edge::GenericVertex const &v : vertices)
	{
		BOOST_TEST_INFO("tangent " << v.tangent.x << ' ' << v.tangent.y << ' ' << v.tangent.z << ", binormal " << v.binormal.x << ' ' << v.binormal.y << ' ' << v.binormal.z);
		BOOST_CHECK_SMALL((v.tangent - tangent).length() + (v.binormal - binormal).length(), 1e-5f);
	}
}

}

BOOST_AUTO_TEST_SUITE(tangent_space)

BOOST_AUTO_TEST_CASE(an_upright_picture_s_binormal_is_up_it)
{
	check_frame(square({{{0, 1}, {1, 1}, {1, 0}, {0, 0}}}), {1, 0, 0}, {0, 1, 0});
}

BOOST_AUTO_TEST_CASE(a_picture_mirrored_left_to_right_is_still_up)
{
	check_frame(square({{{1, 1}, {0, 1}, {0, 0}, {1, 0}}}), {-1, 0, 0}, {0, 1, 0});
}

BOOST_AUTO_TEST_CASE(a_picture_upside_down_has_its_binormal_down)
{
	check_frame(square({{{0, 0}, {1, 0}, {1, 1}, {0, 1}}}), {1, 0, 0}, {0, -1, 0});
}

BOOST_AUTO_TEST_CASE(a_picture_turned_a_quarter_turns_both)
{
	// (its right side is the square's top, so its top is the square's left)
	check_frame(square({{{0, 0}, {0, 1}, {1, 1}, {1, 0}}}), {0, 1, 0}, {-1, 0, 0});
}

BOOST_AUTO_TEST_CASE(any_triangle_s_tangent_goes_with_u_and_its_binormal_against_v)
{
	std::mt19937 rng(7);
	std::uniform_real_distribution<float> at(-1, 1);
	int tried = 0;
	for (int k = 0; k != 500; ++k)
	{
		std::vector<vec3> p(3);
		std::vector<vec2> uv(3);
		for (int i = 0; i != 3; ++i)
			p[std::size_t(i)] = {at(rng), at(rng), at(rng)}, uv[std::size_t(i)] = {at(rng), at(rng)};
		vec3 const e1 = p[1] - p[0], e2 = p[2] - p[0];
		vec2 const d1 = uv[1] - uv[0], d2 = uv[2] - uv[0];
		float const area = d1.x * d2.y - d2.x * d1.y;
		vec3 normal = rove::cross(e1, e2);
		if (std::abs(area) < 0.05f || normal.length() < 0.05f)
			continue;
		++tried;
		normal.normalize();
		vec3 along_u = (e1 * d2.y - e2 * d1.y) * (1 / area), along_v = (e2 * d1.x - e1 * d2.x) * (1 / area);
		for (edge::GenericVertex const &v : with_tangents(p, uv, normal, {0, 1, 2}))
		{
			BOOST_CHECK_GT(rove::dot(v.tangent, along_u), 0);
			BOOST_CHECK_LT(rove::dot(v.binormal, along_v), 0);
			BOOST_CHECK_SMALL(rove::dot(v.tangent, v.binormal), 1e-4f);
			BOOST_CHECK_SMALL(rove::dot(v.normal, v.binormal), 1e-4f);
			BOOST_CHECK_SMALL(v.binormal.length() - 1, 1e-4f);
		}
	}
	BOOST_CHECK_GT(tried, 200);
}

BOOST_AUTO_TEST_CASE(tangents_that_are_there_are_kept)
{
	std::vector<edge::GenericVertex> vertices = square({{{0, 1}, {1, 1}, {1, 0}, {0, 0}}});
	for (edge::GenericVertex &v : vertices)
		v.tangent = {0, 1, 0}, v.binormal = {1, 0, 0};
	edge::GenericVertex::format_type format = edge::GenericVertex::FORMAT_NORMAL | edge::GenericVertex::FORMAT_TEXCOORDS | edge::GenericVertex::FORMAT_TANGENT |
		edge::GenericVertex::FORMAT_BINORMAL;
	edge::generate_tangent_space(vertices, {0, 1, 2, 0, 2, 3}, format);
	check_frame(vertices, {0, 1, 0}, {1, 0, 0});
}

BOOST_AUTO_TEST_CASE(a_glTF_without_tangents_is_loaded_with_a_binormal_against_v)
{
	std::filesystem::path const assets = edge::TestFixture::graphic_sources_path() + "test/data";
	std::ifstream in(assets / "test_uv_set_1.gltf");
	std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	std::string const attribute = "\"TANGENT\": 2,";
	std::size_t const at = text.find(attribute);
	BOOST_REQUIRE(at != std::string::npos);
	text.erase(at, attribute.size());

	std::filesystem::path const dir = edge::unique_temp_directory("edge_tangent_space_");
	std::ofstream(dir / "model.gltf") << text;
	std::filesystem::copy_file(assets / "test_white.png", dir / "test_white.png", std::filesystem::copy_options::overwrite_existing);

	auto const model = std::make_shared<edge::Model>(std::make_shared<edge::NullRenderer>(320, 200), edge::STATIC_PTBNT);
	model->load_from_gltf((dir / "model.gltf").string());
	std::filesystem::remove_all(dir);
	BOOST_REQUIRE_EQUAL(model->meshes().size(), 1u);
	auto const *mesh = dynamic_cast<edge::StaticMeshPTBNT const *>(model->meshes()[0].get());
	BOOST_REQUIRE(mesh);
	BOOST_REQUIRE_EQUAL(mesh->vertices().size(), 4u);
	for (edge::VERTEX_PTBNT const &v : mesh->vertices())          // (the square's v grows with its y)
	{
		BOOST_CHECK_SMALL((v.tangent - vec3(1, 0, 0)).length(), 1e-5f);
		BOOST_CHECK_SMALL((v.binormal - vec3(0, -1, 0)).length(), 1e-5f);
	}
}

BOOST_AUTO_TEST_SUITE_END()
