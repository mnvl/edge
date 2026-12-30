// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#include <cmath>
#include <cstring>
#include <boost/test/unit_test.hpp>

#include "static_model.h"
#include "null_renderer.h"
#include "scheduler.h"
#include "test_fixture.h"

namespace
{

std::shared_ptr<edge::StaticModelPTBNT> make_model()
{
	std::shared_ptr<edge::Renderer> renderer(new edge::NullRenderer(320, 200));
	std::shared_ptr<edge::Scheduler> scheduler(new edge::Scheduler(renderer));
	return std::make_shared<edge::StaticModelPTBNT>(renderer);
}

std::string make_asset_path(std::string const &asset_name)
{
	return edge::TestFixture::graphic_sources_path() + "test/data/" + asset_name;
}

}

BOOST_AUTO_TEST_SUITE(static_mesh)

BOOST_AUTO_TEST_CASE(serialization_type_contains_format)
{
	auto model = make_model();
	std::shared_ptr<edge::Mesh> mesh = model->add_mesh();
	std::string type = mesh->serialization_type();
	// Should contain the vertex format number
	BOOST_CHECK(type.find("static_mesh:") == 0);
	BOOST_CHECK(type.size() > std::string("static_mesh:").size());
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
