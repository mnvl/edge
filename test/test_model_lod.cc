// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

// Contract of levels of detail in a model: edge_convert can give every mesh of the .edge file coarser versions of itself (add_lods()), the
// loaded model knows how many levels it has and how far each strays from the first, and draws any of them: Model::draw(camera, world, level)
// submits the triangles of that level, a level past the last being the last.  Level 0 is what the model always was: the triangles
// it walks unless asked for another level and the file's other contents do not change with the levels.  Model::for_each_triangle(world, level)
// is of the triangles draw(camera, world, level) submits, where that pose puts them.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include <boost/test/unit_test.hpp>

#include <rove/intersect.h>

#include "animated_mesh.h"
#include "model.h"
#include "animated_mesh.h"
#include "camera.h"
#include "mesh_lod.h"
#include "model_cache.h"
#include "model_convert.h"
#include "null_renderer.h"
#include "scheduler.h"
#include "model_data.h"
#include "model_file.h"
#include "model.h"
#include "static_mesh.h"
#include "test_fixture.h"
#include "test_triangles.h"

namespace
{

constexpr edge::MeshType Animated = edge::SKINNED_PTBNJWT;

std::string asset(std::string const &name)
{
	return edge::TestFixture::graphic_sources_path() + "test/data/" + name;
}

struct Fixture
{
	std::shared_ptr<edge::Renderer> renderer = [] { std::shared_ptr<edge::Renderer> r(new edge::NullRenderer(320, 200)); return r; }();
	std::shared_ptr<edge::Scheduler> scheduler = std::make_shared<edge::Scheduler>(renderer);
	std::filesystem::path const dir = edge::unique_temp_directory("edge_model_lod_");
	std::shared_ptr<edge::Camera> camera = [] {
		std::shared_ptr<edge::Camera> c(new edge::Camera());
		c->set_perspective_projection(1.0f, 4.0f / 3.0f, 0.05f, 50.0f);
		c->look_at(rove::vec<3>(0, 1, 3), rove::vec<3>(0, 1, 0), rove::vec<3>(0, 1, 0));
		return c;
	}();


	~Fixture()
	{
		std::error_code ignored;
		std::filesystem::remove_all(dir, ignored);
	}

	std::string out(std::string const &name) const { return (dir / name).string(); }

	template <edge::MeshType M>
	std::shared_ptr<edge::Model> loaded(std::string const &file)
	{
		auto model = std::make_shared<edge::Model>(renderer, M);
		model->load_from_file(file);
		return model;
	}

	/// The triangles the model offers to the scheduler drawn at `lod` (culling not counted: every call is offered).
	uint64_t offered(edge::Model &model, unsigned lod)
	{
		rove::matrix<4,4> identity;
		identity.identity();
		scheduler->clear();
		uint64_t const before = scheduler->offered_triangles_count();
		model.draw(*scheduler, camera, identity, lod);
		edge::flush_in_a_pass(scheduler);
		return scheduler->offered_triangles_count() - before;
	}
};

/// Every corner of every triangle.
std::set<rove::vec<3>> corners(std::vector<WalkedTriangle> const &triangles)
{
	std::set<rove::vec<3>> found;
	for (WalkedTriangle const &walked : triangles)
		for (rove::vec<3> const &v : {walked.triangle.A, walked.triangle.B, walked.triangle.C})
			found.insert(v);
	return found;
}

/// How far the farthest of `from` is from the triangles of `to`.
float farthest_corner(std::set<rove::vec<3>> const &from, std::vector<WalkedTriangle> const &to)
{
	float worst = 0;
	for (rove::vec<3> const &corner : from)
	{
		float nearest = std::numeric_limits<float>::infinity();
		for (WalkedTriangle const &walked : to)
			nearest = std::min(nearest, rove::point_triangle_distance_sq(corner, walked.triangle));
		worst = std::max(worst, std::sqrt(nearest));
	}
	return worst;
}

edge::LodOptions two_levels()
{
	return {{0.5f, 0.2f}, 0};
}

/// test_figure.glb converted once (plain, and with two_levels()): the simplification add_lods() runs is the test suite's expensive part, so
/// every case that only needs to read these two models shares this single conversion instead of repeating it.
struct SharedModels
{
	std::filesystem::path const dir = edge::unique_temp_directory("edge_model_lod_shared_");
	std::string const plain = (dir / "plain.edge").string();
	std::string const lod = (dir / "lod.edge").string();

	SharedModels()
	{
		edge::convert_gltf_to_edge(asset("test_figure.glb"), plain, edge::GltfOptions());
		edge::convert_gltf_to_edge(asset("test_figure.glb"), lod, edge::GltfOptions(), two_levels());
	}

	~SharedModels()
	{
		std::error_code ignored;
		std::filesystem::remove_all(dir, ignored);
	}
};

SharedModels const &shared_models()
{
	static SharedModels const instance;
	return instance;
}

}

BOOST_FIXTURE_TEST_SUITE(model_lod, Fixture)

BOOST_AUTO_TEST_CASE(a_converted_model_has_the_levels_asked_for_and_a_plain_one_has_just_the_first)
{
	auto plain = loaded<Animated>(shared_models().plain);
	auto lod = loaded<Animated>(shared_models().lod);
	BOOST_CHECK_EQUAL(plain->lod_count(), 1u);
	BOOST_CHECK_EQUAL(lod->lod_count(), 3u);
	BOOST_CHECK_EQUAL(plain->lod_error(0), 0.0f);
	BOOST_CHECK_GT(lod->lod_error(1), 0.0f);
	BOOST_CHECK_GE(lod->lod_error(2), lod->lod_error(1));
}

BOOST_AUTO_TEST_CASE(drawing_a_level_submits_the_triangles_of_that_level)
{
	auto plain = loaded<Animated>(shared_models().plain);
	auto lod = loaded<Animated>(shared_models().lod);
	uint64_t const full = offered(*plain, 0);
	BOOST_CHECK_GT(full, 50000u);
	BOOST_CHECK_EQUAL(offered(*lod, 0), full);              // level 0 is what the model was
	uint64_t const l1 = offered(*lod, 1), l2 = offered(*lod, 2);
	BOOST_CHECK_LT(double(l1), 0.6 * double(full));
	BOOST_CHECK_GT(double(l1), 0.3 * double(full));
	BOOST_CHECK_LT(l2, l1);
	BOOST_CHECK_LT(double(l2), 0.3 * double(full));
	BOOST_CHECK_GT(l2, 0u);
}

BOOST_AUTO_TEST_CASE(a_level_past_the_last_draws_the_last_and_a_model_without_levels_draws_itself)
{
	auto plain = loaded<Animated>(shared_models().plain);
	auto lod = loaded<Animated>(shared_models().lod);
	BOOST_CHECK_EQUAL(offered(*lod, 7), offered(*lod, 2));
	BOOST_CHECK_EQUAL(offered(*plain, 3), offered(*plain, 0));
}

BOOST_AUTO_TEST_CASE(a_chooser_gives_every_mesh_its_own_level_and_sees_the_mesh_and_where_it_is_placed)
{
	auto lod = loaded<Animated>(shared_models().lod);
	rove::matrix<4,4> identity;
	identity.identity();
	size_t asked = 0;
	scheduler->clear();
	uint64_t const before = scheduler->offered_triangles_count();
	lod->draw(*scheduler, camera, identity, [&](edge::Mesh const &mesh, rove::obb<3> const &bounds) {
		++asked;
		BOOST_CHECK_EQUAL(mesh.lod_count(), 3u);
		BOOST_CHECK_GT(bounds.radius(), 0.0f);
		return 1u;
	});
	edge::flush_in_a_pass(scheduler);
	BOOST_CHECK_EQUAL(asked, lod->meshes().size());
	uint64_t const chosen = scheduler->offered_triangles_count() - before;
	BOOST_CHECK_EQUAL(chosen, offered(*lod, 1));
	// by mesh: the first at level 2, the rest at 0
	scheduler->clear();
	uint64_t const b2 = scheduler->offered_triangles_count();
	edge::Mesh const *first = lod->meshes()[0].get();
	lod->draw(*scheduler, camera, identity, [&](edge::Mesh const &mesh, rove::obb<3> const &) { return &mesh == first ? 2u : 0u; });
	edge::flush_in_a_pass(scheduler);
	uint64_t const mixed = scheduler->offered_triangles_count() - b2;
	BOOST_CHECK_LT(mixed, offered(*lod, 0));
	BOOST_CHECK_GT(mixed, offered(*lod, 2));
}

BOOST_AUTO_TEST_CASE(a_mesh_reports_the_error_of_each_of_its_levels_and_a_level_past_the_last_is_the_last)
{
	auto lod = loaded<Animated>(shared_models().lod);
	edge::Mesh const &mesh = *lod->meshes()[0];
	BOOST_CHECK_EQUAL(mesh.lod_error(0), 0.0f);
	BOOST_CHECK_GT(mesh.lod_error(1), 0.0f);
	BOOST_CHECK_GE(mesh.lod_error(2), mesh.lod_error(1));
	BOOST_CHECK_EQUAL(mesh.lod_error(9), mesh.lod_error(2));
}

BOOST_AUTO_TEST_CASE(the_levels_survive_saving_and_loading_again_and_an_instance_from_the_cache)
{
	auto lod = loaded<Animated>(shared_models().lod);
	lod->save_to_file(out("again.edge"));
	auto again = loaded<Animated>(out("again.edge"));
	BOOST_CHECK_EQUAL(again->lod_count(), lod->lod_count());
	for (unsigned k = 0; k < 3; ++k)
	{
		BOOST_CHECK_EQUAL(again->lod_error(k), lod->lod_error(k));
		BOOST_CHECK_EQUAL(offered(*again, k), offered(*lod, k));
	}
	edge::ModelCache cache(renderer);
	auto instance = cache.load(shared_models().lod, Animated);
	BOOST_CHECK_EQUAL(instance->lod_count(), 3u);
	for (unsigned k = 0; k < 3; ++k)
		BOOST_CHECK_EQUAL(offered(*instance, k), offered(*lod, k));
}

BOOST_AUTO_TEST_CASE(a_levels_materials_are_the_models_own_not_the_prototypes)
{
	edge::ModelCache cache(renderer);
	auto a = cache.load(shared_models().lod, Animated);
	auto b = cache.load(shared_models().lod, Animated);
	for (auto const &mesh : a->meshes())
		for (auto const &lod : mesh->lods())
			for (auto const &group : lod.triangles)
			{
				BOOST_REQUIRE(group.material_ptr);
				bool owned = false;
				for (auto const &material : a->materials())
					owned = owned || material == group.material_ptr;
				BOOST_CHECK(owned);
				for (auto const &material : b->materials())
					BOOST_CHECK(material != group.material_ptr);
			}
}

BOOST_AUTO_TEST_CASE(the_triangles_walked_at_a_level_are_the_ones_drawn_at_it)
{
	auto plain = loaded<Animated>(shared_models().plain);
	auto lod = loaded<Animated>(shared_models().lod);
	rove::matrix<4,4> identity;
	identity.identity();
	for (unsigned level : {0u, 1u, 2u, 7u})  // 7: past the last, which is the last
		BOOST_CHECK_EQUAL(triangles_of(*lod, identity, level).size(), offered(*lod, level));
	BOOST_CHECK_LT(triangles_of(*lod, identity, 2).size(), triangles_of(*lod, identity, 1).size());
	BOOST_CHECK_EQUAL(triangles_of(*lod, identity).size(), offered(*lod, 0));        // no level asked for is level 0
	BOOST_CHECK_EQUAL(triangles_of(*plain, identity, 3).size(), offered(*plain, 0)); // no levels: itself
}

BOOST_AUTO_TEST_CASE(the_triangles_of_a_level_are_in_the_pose_and_at_the_place_the_first_levels_are)
{
	auto lod = loaded<Animated>(shared_models().lod);
	rove::matrix<4,4> world;
	world.identity();
	world.rotate(rove::vec<3>(0, 0, 1), 0.7f);
	world.translate(3.0f, -2.0f, 0.5f);
	std::set<rove::vec<3>> before;
	for (float time : {0.1f, 0.6f})
	{
		lod->pose(time);
		auto const full = triangles_of(*lod, world, 0);
		auto const coarse = triangles_of(*lod, world, 2);
		// A level's triangles are the mesh's own vertices, each where the pose puts it: every corner is one of level 0's, to the bit.
		std::set<rove::vec<3>> const all = corners(full), kept = corners(coarse);
		BOOST_CHECK_LT(kept.size(), all.size());
		BOOST_CHECK(std::includes(all.begin(), all.end(), kept.begin(), kept.end(), all.value_comp()));
		BOOST_CHECK(kept != before);  // the pose moved it
		before = kept;
	}
}

BOOST_AUTO_TEST_CASE(the_triangles_of_a_level_have_the_meshs_number)
{
	auto lod = loaded<Animated>(shared_models().lod);
	rove::matrix<4,4> identity;
	identity.identity();
	std::set<int> full, coarse;
	for (WalkedTriangle const &walked : triangles_of(*lod, identity, 0))
		full.insert(walked.mesh);
	for (WalkedTriangle const &walked : triangles_of(*lod, identity, 2))
		coarse.insert(walked.mesh);
	BOOST_CHECK(!full.empty() && *full.begin() == 0 && *full.rbegin() == int(full.size()) - 1);      // counted from 0, none left out
	BOOST_CHECK(coarse == full);
}

BOOST_AUTO_TEST_CASE(the_triangles_walked_are_of_level_zero_unless_another_is_asked_for)
{
	// a static model of a welded grid of 8192 triangles, with and without levels
	std::shared_ptr<edge::Renderer> r = renderer;
	auto plane = std::make_shared<edge::Model>(r, edge::STATIC_PTBNT);
	plane->load_from_gltf(asset("test_gltf_loder_plane.glb"));
	edge::ModelData model = plane->serialize();
	edge::MeshData &mesh = model.meshes.at(0);
	int const n = 64;
	mesh.vertices.clear();
	mesh.indices.clear();
	for (int y = 0; y <= n; ++y)
		for (int x = 0; x <= n; ++x)
		{
			edge::GenericVertex v{};
			v.position = rove::vec<3>(float(x), float(y), 0.8f * std::sin(0.4f * float(x)) * std::cos(0.3f * float(y)));
			v.normal = rove::vec<3>(0, 0, 1);
			v.texcoords = rove::vec<2>(float(x) / n, float(y) / n);
			mesh.vertices.push_back(v);
		}
	for (int y = 0; y < n; ++y)
		for (int x = 0; x < n; ++x)
			for (int k : {0, 1, n + 2, 0, n + 2, n + 1})
				mesh.indices.push_back(unsigned(y * (n + 1) + x + k));
	mesh.triangles.resize(1);
	mesh.triangles[0].first_index_offset = 0;
	mesh.triangles[0].triangles_count = mesh.indices.size() / 3;
	mesh.triangles[0].minimal_vertex_index = 0;
	mesh.triangles[0].vertices_count = mesh.vertices.size();
	edge::Model::write_file(model, out("plain.edge"));
	edge::add_lods(mesh, two_levels());
	edge::Model::write_file(model, out("lod.edge"));
	auto plain = loaded<edge::STATIC_PTBNT>(out("plain.edge"));
	auto lod = loaded<edge::STATIC_PTBNT>(out("lod.edge"));
	BOOST_REQUIRE_EQUAL(lod->lod_count(), 3u);
	rove::matrix<4,4> identity;
	identity.identity();
	BOOST_CHECK_EQUAL(triangles_of(*plain, identity).size(), 8192u);
	BOOST_CHECK_EQUAL(triangles_of(*lod, identity).size(), 8192u);
	BOOST_CHECK_EQUAL(offered(*plain, 0), 8192u);
	auto const full = triangles_of(*lod, identity, 0);
	std::set<rove::vec<3>> const all = corners(full);
	for (unsigned level : {1u, 2u})
	{
		auto const walked = triangles_of(*lod, identity, level);
		BOOST_CHECK_EQUAL(walked.size(), offered(*lod, level));
		BOOST_CHECK_LT(walked.size(), 8192u);
		// The level strays no farther from level 0's vertices than it says (a hair for the measuring of it).
		BOOST_CHECK_LE(farthest_corner(all, walked), lod->lod_error(level) + 1e-4f);
	}
	BOOST_CHECK_EQUAL(triangles_of(*plain, identity, 2).size(), 8192u);
}

BOOST_AUTO_TEST_CASE(a_model_converted_with_tiles_is_many_meshes_with_the_same_triangles)
{
	edge::convert_gltf_to_edge(asset("cylinder_30_degrees.glb"), out("whole.edge"), edge::GltfOptions());
	edge::convert_gltf_to_edge(asset("cylinder_30_degrees.glb"), out("tiled.edge"), edge::GltfOptions(), edge::LodOptions(), 0.5f);
	auto whole = loaded<edge::STATIC_PTBNT>(out("whole.edge"));
	auto tiled = loaded<edge::STATIC_PTBNT>(out("tiled.edge"));
	BOOST_CHECK_EQUAL(whole->meshes().size(), 1u);
	BOOST_CHECK_GT(tiled->meshes().size(), 3u);
	BOOST_CHECK_EQUAL(offered(*tiled, 0), offered(*whole, 0));
	rove::matrix<4,4> identity;
	identity.identity();
	BOOST_CHECK_EQUAL(triangles_of(*tiled, identity).size(), triangles_of(*whole, identity).size());
	BOOST_CHECK_THROW(edge::convert_gltf_to_edge(asset("test_figure.glb"), out("bad.edge"), edge::GltfOptions(), edge::LodOptions(), 0.5f), std::invalid_argument);
	BOOST_CHECK(!std::filesystem::exists(out("bad.edge")));
}

BOOST_AUTO_TEST_CASE(a_level_that_runs_past_the_files_indices_is_refused_on_load)
{
	auto lod = loaded<Animated>(shared_models().lod);
	lod->save_to_file(out("ok.edge"));
	// damage: load, edit the structures, write back
	edge::ModelData model = edge::Model::read_file(out("ok.edge"));
	model.meshes.at(0).lods.at(0).triangles.at(0).triangles_count += 100000;
	edge::Model::write_file(model, out("bad.edge"));
	auto bad = std::make_shared<edge::Model>(renderer, Animated);
	BOOST_CHECK_THROW(bad->load_from_file(out("bad.edge")), std::runtime_error);
}

BOOST_AUTO_TEST_CASE(a_level_with_another_number_of_groups_than_the_meshs_is_refused_on_load)
{
	auto lod = loaded<Animated>(shared_models().lod);
	lod->save_to_file(out("ok.edge"));
	edge::ModelData model = edge::Model::read_file(out("ok.edge"));
	model.meshes.at(0).lods.at(0).triangles.pop_back();
	edge::Model::write_file(model, out("bad.edge"));
	auto bad = std::make_shared<edge::Model>(renderer, Animated);
	BOOST_CHECK_THROW(bad->load_from_file(out("bad.edge")), std::runtime_error);
}

BOOST_AUTO_TEST_SUITE_END()
