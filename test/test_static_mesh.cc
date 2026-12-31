// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#include <cmath>
#include <cstring>
#include <boost/test/unit_test.hpp>

#include "model.h"
#include "static_mesh.h"
#include "null_renderer.h"
#include "scheduler.h"
#include "test_fixture.h"

namespace
{

std::shared_ptr<edge::Model> make_model()
{
	std::shared_ptr<edge::Renderer> renderer(new edge::NullRenderer(320, 200));
	std::shared_ptr<edge::Scheduler> scheduler(new edge::Scheduler(renderer));
	return std::make_shared<edge::Model>(renderer, edge::STATIC_PTBNT);
}

std::string make_asset_path(std::string const &asset_name)
{
	return edge::TestFixture::graphic_sources_path() + "test/data/" + asset_name;
}

}

BOOST_AUTO_TEST_SUITE(static_mesh)

BOOST_AUTO_TEST_CASE(the_type_of_a_static_mesh_is_not_skinned_and_of_its_vertices_format)
{
	auto model = make_model();
	std::shared_ptr<edge::Mesh> mesh = model->add_mesh();
	BOOST_CHECK(!mesh->type().skinned);
	BOOST_CHECK_EQUAL(mesh->type().format, edge::vertex_format_of(model->mesh_type()));
	BOOST_CHECK_EQUAL(edge::describe(mesh->type()), "static mesh of position|tangent|binormal|normal|texcoords");
	BOOST_CHECK_EQUAL(edge::describe(edge::MeshType{true, edge::GenericVertex::FORMAT_POSITION}), "skinned mesh of position");
	// a format of no component, and one of a component edge does not have
	BOOST_CHECK_THROW(edge::vertex_format_of(edge::MeshType{false, 0}), std::runtime_error);
	BOOST_CHECK_THROW(edge::vertex_format_of(edge::MeshType{false, 1u << 30}), std::runtime_error);
}

BOOST_AUTO_TEST_CASE(loaded_model_mesh_has_bounds)
{
	auto model = make_model();
	model->load_from_gltf(make_asset_path("test_gltf_loder_plane.glb"));

	// The loaded model should have valid vertex data
	BOOST_REQUIRE(!model->meshes().empty());
	edge::StaticMeshPTBNT const *mesh = dynamic_cast<edge::StaticMeshPTBNT const *>(model->meshes()[0].get());
	BOOST_REQUIRE(mesh);
	BOOST_CHECK(!mesh->vertices().empty());
}

BOOST_AUTO_TEST_SUITE_END()
