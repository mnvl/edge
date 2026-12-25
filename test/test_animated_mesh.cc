// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#include <cmath>
#include <boost/test/unit_test.hpp>

#include "animated_mesh.h"
#include "serialized_model.h"
#include "animated_model.h"
#include "mesh.h"
#include "null_renderer.h"
#include "scheduler.h"
#include "test_fixture.h"

namespace
{

std::shared_ptr<edge::AnimatedModelPTBNJWT> make_model()
{
	std::shared_ptr<edge::Renderer> renderer(new edge::NullRenderer(320, 200));
	std::shared_ptr<edge::Scheduler> scheduler(new edge::Scheduler(renderer));
	return std::make_shared<edge::AnimatedModelPTBNJWT>(renderer);
}

std::string make_asset_path(std::string const &asset_name)
{
	return edge::TestFixture::graphic_sources_path() + "test/data/" + asset_name;
}

std::shared_ptr<edge::AnimatedModelPTBNJWT> load_model(std::string const &asset_name)
{
	auto model = make_model();
	model->load_from_gltf(make_asset_path(asset_name));
	return model;
}

float matrix_max_delta(rove::matrix<4,4> const &a, rove::matrix<4,4> const &b)
{
	float max_delta = 0.0f;
	for (std::size_t col = 0; col < 4; ++col)
		for (std::size_t row = 0; row < 4; ++row)
			max_delta = std::max(max_delta, std::abs(a.ij[col][row] - b.ij[col][row]));
	return max_delta;
}

}

BOOST_AUTO_TEST_SUITE(animated_mesh)

BOOST_AUTO_TEST_CASE(joint_model_has_skin_data)
{
	auto model = load_model("test_gltf_loder_joint.glb");
	BOOST_REQUIRE(!model->meshes().empty());

	edge::AnimatedMeshPTBNJWT const *mesh = dynamic_cast<edge::AnimatedMeshPTBNJWT const *>(model->meshes()[0].get());
	BOOST_REQUIRE(mesh);

	// Animated mesh should have joint index transform and inverted bind matrices
	BOOST_CHECK(!mesh->joint_index_transform().empty());
	BOOST_CHECK(!mesh->inverted_bind_matrices().empty());
}

BOOST_AUTO_TEST_CASE(bind_shape_matrix_is_identity_for_joint_model)
{
	auto model = load_model("test_gltf_loder_joint.glb");
	BOOST_REQUIRE(!model->meshes().empty());

	edge::AnimatedMeshPTBNJWT const *mesh = dynamic_cast<edge::AnimatedMeshPTBNJWT const *>(model->meshes()[0].get());
	BOOST_REQUIRE(mesh);

	rove::matrix<4,4> identity;
	identity.identity();

	BOOST_CHECK_SMALL(matrix_max_delta(mesh->bind_shape_matrix(), identity), 1e-4f);
}

BOOST_AUTO_TEST_CASE(vertex_weights_normalized)
{
	auto model = load_model("test_gltf_loder_joint.glb");
	BOOST_REQUIRE(!model->meshes().empty());

	edge::AnimatedMeshPTBNJWT const *mesh = dynamic_cast<edge::AnimatedMeshPTBNJWT const *>(model->meshes()[0].get());
	BOOST_REQUIRE(mesh);

	for (auto const &v : mesh->vertices())
	{
		float weight_sum = 0.0f;
		for (std::size_t j = 0; j < 8; ++j)
		{
			weight_sum += v.weights.i[j];
		}
		BOOST_CHECK_SMALL(std::abs(weight_sum - 1.0f), 1e-4f);
	}
}

BOOST_AUTO_TEST_CASE(skinned_vertices_change_positions)
{
	auto model = load_model("test_gltf_loder_animation.glb");
	BOOST_REQUIRE(!model->meshes().empty());
	BOOST_REQUIRE(!model->animations().empty());

	edge::AnimatedMeshPTBNJWT const *mesh = dynamic_cast<edge::AnimatedMeshPTBNJWT const *>(model->meshes()[0].get());
	BOOST_REQUIRE(mesh);

	// Set to start
	model->pose(-1000.0f);
	std::vector<edge::VERTEX_PTBNJWT> const verts_start = mesh->skinned_vertices(model->joints());

	// Set to end
	model->pose(1000.0f);
	std::vector<edge::VERTEX_PTBNJWT> const verts_end = mesh->skinned_vertices(model->joints());

	BOOST_REQUIRE_EQUAL(verts_start.size(), verts_end.size());

	bool has_motion = false;
	for (std::size_t i = 0; i < verts_start.size(); ++i)
	{
		float dx = verts_start[i].position.x - verts_end[i].position.x;
		float dy = verts_start[i].position.y - verts_end[i].position.y;
		float dz = verts_start[i].position.z - verts_end[i].position.z;
		if (std::abs(dx) + std::abs(dy) + std::abs(dz) > 1e-4f)
		{
			has_motion = true;
			break;
		}
	}
	BOOST_CHECK(has_motion);
}

BOOST_AUTO_TEST_CASE(a_vertex_skinned_by_a_palette_kept_is_the_one_of_the_pose_the_palette_was_of)
{
	auto model = load_model("test_gltf_loder_animation.glb");
	auto const *mesh = dynamic_cast<edge::AnimatedMeshPTBNJWT const *>(model->meshes().at(0).get());
	BOOST_REQUIRE(mesh);
	model->pose(-1000.0f);
	std::vector<rove::matrix<4,4>> const kept = mesh->skin_matrices();
	std::vector<edge::VERTEX_PTBNJWT> const then = mesh->skinned_vertices(model->joints());
	model->pose(1000.0f);
	std::vector<edge::VERTEX_PTBNJWT> const now = mesh->skinned_vertices(model->joints());
	size_t moved = 0;
	for (std::size_t i = 0; i < then.size(); ++i)
	{
		edge::VERTEX_PTBNJWT const v = mesh->skinned_vertex(mesh->vertices()[i], kept);
		BOOST_REQUIRE(v.position == then[i].position && v.normal == then[i].normal && v.tangent == then[i].tangent && v.binormal == then[i].binormal);
		moved += v.position != now[i].position;
	}
	BOOST_CHECK_GT(moved, 0u);
	// a palette of another skin is refused, not read past its end
	BOOST_CHECK_THROW(mesh->skinned_vertex(mesh->vertices()[0], std::span<rove::matrix<4,4> const>()), std::runtime_error);
}

BOOST_AUTO_TEST_CASE(a_box_given_is_what_holds_a_mesh_posed_by_hand)
{
	auto model = load_model("test_gltf_loder_animation.glb");
	auto *mesh = dynamic_cast<edge::AnimatedMeshPTBNJWT *>(model->meshes().at(0).get());
	BOOST_REQUIRE(mesh);
	auto const box = [&] { return mesh->conservative_bounds(model->joints(), *model->joints().front(), rove::matrix<4,4>()).bounds(); };
	model->pose(0.5f);
	rove::aabb<3> const worked_out = box();          // (from the vertices and the pose)
	rove::aabb<3> const given(rove::vec<3>(-7, -8, -9), rove::vec<3>(20, 30, 40));
	mesh->set_pose_bounds(given);
	BOOST_CHECK_SMALL((box().lo - given.lo).length() + (box().hi - given.hi).length(), 1e-3f);
	model->pose(0.7f);           // in every pose after it too
	BOOST_CHECK_SMALL((box().lo - given.lo).length() + (box().hi - given.hi).length(), 1e-3f);
	// new vertices forget it
	model->pose(0.5f);
	std::vector<edge::VERTEX_PTBNJWT> const own(mesh->vertices().begin(), mesh->vertices().end());
	mesh->set_own_vertices(own);
	BOOST_CHECK_SMALL((box().lo - worked_out.lo).length() + (box().hi - worked_out.hi).length(), 1e-3f);
	// and the box of the clips is not one given: a pose made by hand is not held to it
	model->compute_pose_bounds();
	BOOST_CHECK_SMALL((box().lo - worked_out.lo).length() + (box().hi - worked_out.hi).length(), 1e-3f);
}

/// The box for poses made by hand is for those alone: before any, the mesh is culled by its clips' box, and that is the one saved.
BOOST_AUTO_TEST_CASE(a_box_for_poses_made_by_hand_leaves_the_clips_box_as_it_is)
{
	auto model = load_model("test_gltf_loder_animation.glb");
	auto *mesh = dynamic_cast<edge::AnimatedMeshPTBNJWT *>(model->meshes().at(0).get());
	BOOST_REQUIRE(mesh);
	auto const box = [&] { return mesh->conservative_bounds(model->joints(), *model->joints().front(), rove::matrix<4,4>()).bounds(); };
	auto const same = [](rove::aabb<3> const &a, rove::aabb<3> const &b) { return (a.lo - b.lo).length() + (a.hi - b.hi).length() < 1e-3f; };
	rove::aabb<3> const clips = mesh->pose_bounds();
	rove::aabb<3> const given(rove::vec<3>(-7, -8, -9), rove::vec<3>(20, 30, 40));
	BOOST_REQUIRE(!model->posed_by_hand());
	mesh->set_hand_pose_bounds(given);
	BOOST_CHECK(same(box(), clips));
	model->pose(0.5f);
	BOOST_CHECK(same(box(), given));
	BOOST_CHECK(same(mesh->pose_bounds(), clips));
	edge::SerializedMesh saved;
	mesh->save_geometry(saved);
	BOOST_REQUIRE(saved.pose_bounds);
	BOOST_CHECK(same(*saved.pose_bounds, clips));
	// the clips' box worked out again leaves the one given
	model->compute_pose_bounds();
	BOOST_CHECK(same(box(), given));
	// and geometry loaded over it is of other vertices
	mesh->load_geometry(saved, true);
	BOOST_CHECK(!same(box(), given));
	BOOST_CHECK(same(mesh->pose_bounds(), clips));
}

/// Whatever the mesh is held as, and in the pose it stands in already: the boxes are of the vertices it has now.
BOOST_AUTO_TEST_CASE(vertices_set_through_the_static_mesh_forget_the_boxes_of_the_old_ones)
{
	auto model = load_model("test_gltf_loder_animation.glb");
	auto *mesh = dynamic_cast<edge::AnimatedMeshPTBNJWT *>(model->meshes().at(0).get());
	BOOST_REQUIRE(mesh);
	auto const box = [&] { return mesh->conservative_bounds(model->joints(), *model->joints().front(), rove::matrix<4,4>()).bounds(); };
	model->pose(0.5f);
	rove::aabb<3> const before = box();
	std::vector<edge::VERTEX_PTBNJWT> larger(mesh->vertices().begin(), mesh->vertices().end());
	for (edge::VERTEX_PTBNJWT &v : larger)
		v.position = v.position * 10.0f;
	static_cast<edge::StaticMeshPTBNJWT &>(*mesh).set_own_vertices(larger);
	BOOST_CHECK_THROW(mesh->pose_bounds(), std::logic_error);
	BOOST_CHECK_GT((box().hi - box().lo).length(), 2 * (before.hi - before.lo).length());
	for (edge::VERTEX_PTBNJWT const &v : mesh->skinned_vertices(model->joints()))
		for (std::size_t k = 0; k < 3; ++k)
			BOOST_REQUIRE(v.position.i[k] >= box().lo.i[k] - 1e-2f && v.position.i[k] <= box().hi.i[k] + 1e-2f);
}

BOOST_AUTO_TEST_CASE(own_vertices_are_what_the_generic_ones_would_have_been_and_a_copy_of_the_mesh_keeps_its_own)
{
	auto model = load_model("test_gltf_loder_animation.glb"), other = load_model("test_gltf_loder_animation.glb");
	auto *mesh = dynamic_cast<edge::AnimatedMeshPTBNJWT *>(model->meshes().at(0).get());
	auto *generic = dynamic_cast<edge::AnimatedMeshPTBNJWT *>(other->meshes().at(0).get());
	BOOST_REQUIRE(mesh);
	BOOST_REQUIRE(generic);
	std::vector<edge::VERTEX_PTBNJWT> const before(mesh->vertices().begin(), mesh->vertices().end());
	std::shared_ptr<edge::Mesh> const copy = mesh->shallow_copy();
	mesh->set_pose_bounds(rove::aabb<3>(rove::vec<3>(0, 0, 0), rove::vec<3>(1, 1, 1)));

	std::vector<edge::VERTEX_PTBNJWT> moved = before;
	std::vector<edge::GenericVertex> as_generic(moved.size());
	for (std::size_t i = 0; i < moved.size(); ++i)
	{
		moved[i].position += rove::vec<3>(float(i % 7), 100, -3);
		moved[i].texcoords.x += 0.25f;
		std::swap(moved[i].tangent, moved[i].binormal);
		edge::VERTEX_PTBNJWT const &v = moved[i];
		edge::GenericVertex &g = as_generic[i];
		g.position = v.position, g.normal = v.normal, g.tangent = v.tangent, g.binormal = v.binormal, g.texcoords = v.texcoords;
		for (std::size_t k = 0; k < 8; ++k)
			g.joints.i[k] = v.joints.i[k], g.weights.i[k] = v.weights.i[k];
	}
	mesh->set_own_vertices(moved);
	generic->set_vertices(as_generic.data(), edge::VERTEX_PTBNJWT::FORMAT, as_generic.size());

	BOOST_REQUIRE_EQUAL(mesh->vertices().size(), generic->vertices().size());
	for (std::size_t i = 0; i < moved.size(); ++i)
	{
		edge::VERTEX_PTBNJWT const &a = mesh->vertices()[i], &b = generic->vertices()[i];
		BOOST_REQUIRE(a.position == b.position && a.normal == b.normal && a.tangent == b.tangent && a.binormal == b.binormal && a.texcoords == b.texcoords);
		for (std::size_t k = 0; k < 8; ++k)
			BOOST_REQUIRE(a.joints.i[k] == b.joints.i[k] && a.weights.i[k] == b.weights.i[k]);
		BOOST_REQUIRE(dynamic_cast<edge::AnimatedMeshPTBNJWT const &>(*copy).vertices()[i].position == before[i].position);
	}
	BOOST_CHECK_THROW(mesh->pose_bounds(), std::logic_error);      // (it was of the old vertices)

	mesh->set_own_vertices(std::span(moved).first(5));            // (another count)
	BOOST_CHECK_EQUAL(mesh->vertices().size(), 5u);
	BOOST_CHECK_THROW(mesh->set_own_vertices({}), std::invalid_argument);
	BOOST_CHECK_EQUAL(mesh->vertices().size(), 5u);
}

BOOST_AUTO_TEST_CASE(joint_index_transform_valid_indices)
{
	auto model = load_model("test_gltf_loder_animation.glb");
	BOOST_REQUIRE(!model->meshes().empty());

	edge::AnimatedMeshPTBNJWT const *mesh = dynamic_cast<edge::AnimatedMeshPTBNJWT const *>(model->meshes()[0].get());
	BOOST_REQUIRE(mesh);

	for (unsigned long i : mesh->joint_index_transform())
	{
		BOOST_CHECK_LT(i, model->joints().size());
	}
}

BOOST_AUTO_TEST_CASE(joint_count_within_shader_limit)
{
	auto model = load_model("test_gltf_loder_joint.glb");
	BOOST_REQUIRE(!model->meshes().empty());

	edge::AnimatedMeshPTBNJWT const *mesh = dynamic_cast<edge::AnimatedMeshPTBNJWT const *>(model->meshes()[0].get());
	BOOST_REQUIRE(mesh);

	BOOST_CHECK_LE(mesh->joint_index_transform().size(), edge::MAX_JOINT_MATRICES);
}

BOOST_AUTO_TEST_CASE(animation_changes_joint_matrices)
{
	auto model = load_model("test_gltf_loder_animation.glb");
	BOOST_REQUIRE(!model->animations().empty());

	model->pose(-1000.0f);
	std::vector<rove::matrix<4,4>> matrices_start;
	for (auto const &j : model->joints())
		matrices_start.push_back(j->matrix);

	model->pose(1000.0f);

	bool has_motion = false;
	for (std::size_t i = 0; i < model->joints().size(); ++i)
	{
		if (matrix_max_delta(matrices_start[i], model->joints()[i]->matrix) > 1e-4f)
		{
			has_motion = true;
			break;
		}
	}
	BOOST_CHECK(has_motion);
}

BOOST_AUTO_TEST_SUITE_END()
