// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#include <boost/test/unit_test.hpp>

#include "mesh.h"
#include "model.h"
#include "static_mesh.h"
#include "null_renderer.h"
#include "scheduler.h"

namespace
{

std::shared_ptr<edge::Model> make_model()
{
	std::shared_ptr<edge::Renderer> renderer(new edge::NullRenderer(320, 200));
	std::shared_ptr<edge::Scheduler> scheduler(new edge::Scheduler(renderer));
	return std::make_shared<edge::Model>(renderer, edge::STATIC_PTBNT);
}

}

BOOST_AUTO_TEST_SUITE(mesh)

BOOST_AUTO_TEST_CASE(morph_targets_count_defaults_to_zero)
{
	auto model = make_model();
	std::shared_ptr<edge::Mesh> mesh = model->add_mesh();
	BOOST_CHECK_EQUAL(mesh->morph_targets_count(), 0u);
}

BOOST_AUTO_TEST_CASE(triangles_list_initially_empty)
{
	auto model = make_model();
	std::shared_ptr<edge::Mesh> mesh = model->add_mesh();
	BOOST_CHECK(mesh->triangles().empty());
}

BOOST_AUTO_TEST_CASE(a_mesh_says_what_it_is_and_it_is_what_its_model_takes)
{
	auto model = make_model();
	std::shared_ptr<edge::Mesh> mesh = model->add_mesh();
	BOOST_CHECK(!mesh->type().skinned);
	BOOST_CHECK(mesh->type() == model->mesh_type());
	BOOST_CHECK(mesh->type().format != 0);
}

BOOST_AUTO_TEST_CASE(name_settable)
{
	auto model = make_model();
	std::shared_ptr<edge::Mesh> mesh = model->add_mesh();
	mesh->set_name("test_name");
	BOOST_CHECK_EQUAL(mesh->name(), "test_name");
}

BOOST_AUTO_TEST_CASE(model_pointer)
{
	auto model = make_model();
	std::shared_ptr<edge::Mesh> mesh = model->add_mesh();
	BOOST_CHECK(mesh->model() != nullptr);
	BOOST_CHECK_EQUAL(mesh->model(), model.get());
}

BOOST_AUTO_TEST_SUITE_END()
