// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

// A model made by hand as data (model_data.h: add_geometry(), append_geometry()), judged by what loads it: the model a renderer
// draws, and the .edge file.

#include <cstdint>
#include <filesystem>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <boost/test/unit_test.hpp>

#include "model_data.h"
#include "null_renderer.h"
#include "static_model.h"

namespace
{

using edge::GenericVertex;

std::shared_ptr<edge::Renderer> renderer()
{
	return std::make_shared<edge::NullRenderer>(320, 200);
}

/// A vertex at (x, y, z), every other component a number of its own (so that one taken for another shows).
GenericVertex vertex(float x, float y, float z)
{
	GenericVertex v{};
	v.position.set(x, y, z);
	v.tangent.set(1, 0, 0);
	v.binormal.set(0, 0, 1);
	v.normal.set(0, 1, 0);
	v.texcoords.set(x * 0.5f, z * 0.25f);
	return v;
}

std::vector<GenericVertex> quad(float x0)
{
	return {vertex(x0, 0, 0), vertex(x0 + 1, 0, 0), vertex(x0 + 1, 0, 1), vertex(x0, 0, 1)};
}

std::vector<unsigned> const QUAD_INDICES = {0, 1, 2, 0, 2, 3};

}

BOOST_AUTO_TEST_SUITE(model_data)

BOOST_AUTO_TEST_CASE(geometry_added_is_what_a_static_model_loads)
{
	edge::ModelData data;
	std::size_t const mesh = edge::add_geometry(data, "floor", edge::VERTEX_PTBNT::FORMAT, quad(2), QUAD_INDICES);
	BOOST_REQUIRE_EQUAL(mesh, 0u);
	BOOST_CHECK_EQUAL(edge::add_geometry(data, "wall", edge::VERTEX_PTBNT::FORMAT, quad(-5), QUAD_INDICES), 1u);

	auto const model_ptr = std::make_shared<edge::StaticModelPTBNT>(renderer());
	edge::StaticModelPTBNT &model = *model_ptr;
	model.load(data, true);
	BOOST_REQUIRE_EQUAL(model.meshes().size(), 2u);
	BOOST_REQUIRE_EQUAL(model.joints().size(), 2u);
	auto const floor = std::dynamic_pointer_cast<edge::StaticMeshPTBNT>(model.mesh_by_name("floor"));
	BOOST_REQUIRE(floor);
	BOOST_REQUIRE_EQUAL(floor->vertices().size(), 4u);
	BOOST_CHECK_EQUAL(floor->vertices()[2].position.x, 3.0f);
	BOOST_CHECK_EQUAL(floor->vertices()[2].position.z, 1.0f);
	BOOST_CHECK_EQUAL(floor->vertices()[2].normal.y, 1.0f);
	BOOST_CHECK_EQUAL(floor->vertices()[2].tangent.x, 1.0f);
	BOOST_CHECK_EQUAL(floor->vertices()[2].binormal.z, 1.0f);
	BOOST_CHECK_EQUAL(floor->vertices()[2].texcoords.x, 1.5f);
	BOOST_CHECK_EQUAL(floor->vertices()[2].texcoords.y, 0.25f);
	BOOST_REQUIRE_EQUAL(floor->indices().size(), 6u);
	BOOST_CHECK_EQUAL(unsigned(floor->indices()[4]), 2u);
	BOOST_REQUIRE_EQUAL(floor->triangles().size(), 1u);
	BOOST_CHECK_EQUAL(floor->triangles()[0].triangles_count, 2u);
	BOOST_CHECK_EQUAL(floor->triangles()[0].vertices_count, 4u);
	BOOST_CHECK(!floor->triangles()[0].material_ptr);

	// each mesh hangs on a joint of its name, where it was made
	rove::matrix<4,4> world;
	world.identity();
	rove::aabb<3> const box = model.bounds(world);
	BOOST_CHECK_EQUAL(box.lo.x, -5.0f);
	BOOST_CHECK_EQUAL(box.hi.x, 3.0f);
	BOOST_CHECK_EQUAL(box.hi.z, 1.0f);
	bool wall_joint = false;
	for (std::shared_ptr<edge::Joint> const &joint : model.joints())
		wall_joint = wall_joint || (joint->name == "wall" && joint->mesh.lock() == model.mesh_by_name("wall"));
	BOOST_CHECK(wall_joint);
}

BOOST_AUTO_TEST_CASE(geometry_added_goes_through_a_file)
{
	edge::ModelData data;
	edge::add_geometry(data, "floor", edge::VERTEX_PTBNT::FORMAT, quad(0), QUAD_INDICES);
	std::filesystem::path const file = std::filesystem::temp_directory_path() / "edge_model_data_roundtrip.edge";
	edge::Model::write_file(data, file.string());
	edge::ModelData const back = edge::Model::read_file(file.string());
	std::filesystem::remove(file);
	BOOST_REQUIRE_EQUAL(back.meshes.size(), 1u);
	BOOST_CHECK_EQUAL(back.meshes[0].name, "floor");
	BOOST_CHECK_EQUAL(back.meshes[0].serialization_type, edge::StaticMeshPTBNT::class_serialization_type());
	BOOST_REQUIRE_EQUAL(back.meshes[0].vertices.size(), 4u);
	BOOST_CHECK_EQUAL(back.meshes[0].vertices[1].position.x, 1.0f);
	BOOST_TEST(back.meshes[0].indices == QUAD_INDICES, boost::test_tools::per_element());
	BOOST_REQUIRE_EQUAL(back.joints.size(), 1u);
	BOOST_CHECK_EQUAL(back.joints[0].mesh_index, 0);
}

BOOST_AUTO_TEST_CASE(the_components_a_mesh_is_made_of_decide_the_model_that_loads_it)
{
	edge::ModelData data;
	edge::add_geometry(data, "floor", edge::VERTEX_PNT::FORMAT, quad(0), QUAD_INDICES);
	BOOST_CHECK_EQUAL(data.meshes[0].serialization_type, edge::StaticMeshPNT::class_serialization_type());
	auto const pnt_ptr = std::make_shared<edge::StaticModelPNT>(renderer());
	edge::StaticModelPNT &pnt = *pnt_ptr;
	pnt.load(data, true);
	BOOST_CHECK_EQUAL(pnt.meshes().size(), 1u);
	auto const ptbnt_ptr = std::make_shared<edge::StaticModelPTBNT>(renderer());
	edge::StaticModelPTBNT &ptbnt = *ptbnt_ptr;
	BOOST_CHECK_THROW(ptbnt.load(data, true), std::runtime_error);
}

BOOST_AUTO_TEST_CASE(geometry_appended_follows_the_meshs_own_in_a_group_of_its_own)
{
	edge::ModelData data;
	data.materials.resize(2);
	data.materials[1].name = "paint";
	std::size_t const mesh = edge::add_geometry(data, "floor", edge::VERTEX_PTBNT::FORMAT, quad(0), QUAD_INDICES);
	edge::append_geometry(data, mesh, quad(10), {0, 2, 1}, 1);
	edge::MeshData const &m = data.meshes[mesh];
	BOOST_REQUIRE_EQUAL(m.vertices.size(), 8u);
	BOOST_TEST(m.indices == (std::vector<unsigned>{0, 1, 2, 0, 2, 3, 4, 6, 5}), boost::test_tools::per_element());
	BOOST_REQUIRE_EQUAL(m.triangles.size(), 2u);
	BOOST_CHECK_EQUAL(m.triangles[0].material_index, -1);
	BOOST_CHECK_EQUAL(m.triangles[1].material_index, 1);
	BOOST_CHECK_EQUAL(m.triangles[1].first_index_offset, 6u);
	BOOST_CHECK_EQUAL(m.triangles[1].triangles_count, 1u);
	BOOST_CHECK_EQUAL(m.triangles[1].minimal_vertex_index, 4u);
	BOOST_CHECK_EQUAL(m.triangles[1].vertices_count, 3u);
	BOOST_CHECK_EQUAL(data.joints.size(), 1u);          // (no joint for what is appended)

	auto const model_ptr = std::make_shared<edge::StaticModelPTBNT>(renderer());
	edge::StaticModelPTBNT &model = *model_ptr;
	model.load(data, true);
	auto const loaded = std::dynamic_pointer_cast<edge::StaticMeshPTBNT>(model.meshes().at(0));
	BOOST_REQUIRE_EQUAL(loaded->triangles().size(), 2u);
	BOOST_CHECK_EQUAL(loaded->triangles()[1].material_ptr, model.materials().at(1));
	BOOST_CHECK_EQUAL(loaded->vertices()[5].position.x, 11.0f);
}

BOOST_AUTO_TEST_CASE(what_is_no_mesh_is_refused_and_the_model_left_as_it_was)
{
	edge::ModelData data;
	GenericVertex::format_type const F = edge::VERTEX_PTBNT::FORMAT;
	BOOST_CHECK_THROW(edge::add_geometry(data, "m", F, quad(0), {0, 1}), std::invalid_argument);                    // not triangles
	BOOST_CHECK_THROW(edge::add_geometry(data, "m", F, quad(0), {0, 1, 4}), std::invalid_argument);                 // a vertex that is not there
	BOOST_CHECK_THROW(edge::add_geometry(data, "m", F, {}, {}), std::invalid_argument);                             // nothing
	BOOST_CHECK_THROW(edge::add_geometry(data, "m", F, quad(0), {}), std::invalid_argument);
	BOOST_CHECK_THROW(edge::add_geometry(data, "m", F, quad(0), QUAD_INDICES, 0), std::invalid_argument);           // a material the model has not
	BOOST_CHECK_THROW(edge::add_geometry(data, "m", F, quad(0), QUAD_INDICES, -2), std::invalid_argument);
	BOOST_CHECK_THROW(edge::add_geometry(data, "m", edge::VERTEX_PNJWT::FORMAT, quad(0), QUAD_INDICES), std::invalid_argument);   // a skin
	BOOST_CHECK_THROW(edge::add_geometry(data, "m", GenericVertex::FORMAT_TEXCOORDS, quad(0), QUAD_INDICES), std::invalid_argument);   // no position
	BOOST_CHECK_THROW(edge::add_geometry(data, "m", 0, quad(0), QUAD_INDICES), std::invalid_argument);
	std::vector<GenericVertex> bad = quad(0);
	bad[1].position.y = std::numeric_limits<float>::quiet_NaN();
	BOOST_CHECK_THROW(edge::add_geometry(data, "m", F, bad, QUAD_INDICES), std::invalid_argument);
	BOOST_CHECK(data.meshes.empty());
	BOOST_CHECK(data.joints.empty());

	std::size_t const mesh = edge::add_geometry(data, "m", F, quad(0), QUAD_INDICES);
	BOOST_CHECK_THROW(edge::append_geometry(data, mesh + 1, quad(0), QUAD_INDICES), std::out_of_range);
	BOOST_CHECK_THROW(edge::append_geometry(data, mesh, quad(0), {0, 1, 4}), std::invalid_argument);
	BOOST_CHECK_THROW(edge::append_geometry(data, mesh, quad(0), {0, 1}), std::invalid_argument);
	BOOST_CHECK_THROW(edge::append_geometry(data, mesh, quad(0), QUAD_INDICES, 3), std::invalid_argument);
	BOOST_CHECK_THROW(edge::append_geometry(data, mesh, bad, QUAD_INDICES), std::invalid_argument);
	BOOST_CHECK_EQUAL(data.meshes[mesh].vertices.size(), 4u);
	BOOST_CHECK_EQUAL(data.meshes[mesh].indices.size(), 6u);
	BOOST_CHECK_EQUAL(data.meshes[mesh].triangles.size(), 1u);
}

BOOST_AUTO_TEST_SUITE_END()
