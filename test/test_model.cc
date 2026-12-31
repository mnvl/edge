// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#include <boost/test/unit_test.hpp>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <stdexcept>

#include "animated_mesh.h"
#include "camera.h"
#include "model.h"
#include "model_data.h"
#include "null_renderer.h"
#include "scheduler.h"
#include "static_mesh.h"
#include "test_fixture.h"
#include "test_triangles.h"

namespace
{

std::shared_ptr<edge::Model> make_model()
{
	std::shared_ptr<edge::Renderer> renderer(new edge::NullRenderer(320, 200));
	return std::make_shared<edge::Model>(renderer, edge::STATIC_PTBNT);
}

std::string make_asset_path(std::string const &asset_name)
{
	return edge::TestFixture::graphic_sources_path() + "test/data/" + asset_name;
}

std::shared_ptr<edge::Model> load_model(std::string const &asset_name)
{
	auto model = make_model();
	model->load_from_gltf(make_asset_path(asset_name));
	return model;
}

}

BOOST_AUTO_TEST_SUITE(model)

BOOST_AUTO_TEST_CASE(joint_by_name)
{
	auto model = load_model("test_gltf_loder_joint.glb");
	BOOST_REQUIRE(!model->joints().empty());

	std::string const &name = model->joints()[0]->name;
	if (!name.empty())
	{
		std::shared_ptr<edge::Joint> found = model->joint_by_name(name);
		BOOST_CHECK_EQUAL(found.get(), model->joints()[0].get());
	}
}

BOOST_AUTO_TEST_CASE(joint_by_name_throws_for_missing)
{
	auto model = load_model("test_gltf_loder_plane.glb");
	BOOST_CHECK_THROW(model->joint_by_name("nonexistent"), std::runtime_error);
}

BOOST_AUTO_TEST_CASE(mesh_by_name)
{
	auto model = load_model("test_gltf_loder_plane.glb");
	BOOST_REQUIRE(!model->meshes().empty());

	std::string const &name = model->meshes()[0]->name();
	if (!name.empty())
	{
		std::shared_ptr<edge::Mesh> found = model->mesh_by_name(name);
		BOOST_CHECK_EQUAL(found.get(), model->meshes()[0].get());
	}
}

BOOST_AUTO_TEST_CASE(material_by_name)
{
	auto model = load_model("test_gltf_loder_materials.glb");
	BOOST_REQUIRE(!model->materials().empty());

	std::shared_ptr<edge::Material> found = model->material_by_name("lambert1");
	BOOST_CHECK_EQUAL(found->name(), "lambert1");
}

BOOST_AUTO_TEST_CASE(material_by_name_throws_for_missing)
{
	auto model = load_model("test_gltf_loder_plane.glb");
	BOOST_CHECK_THROW(model->material_by_name("nonexistent"), std::runtime_error);
}

BOOST_AUTO_TEST_CASE(set_always_visible_propagates_to_meshes)
{
	auto model = load_model("test_gltf_loder_plane.glb");
	// Should not throw
	BOOST_CHECK_NO_THROW(model->set_always_visible(true));
	BOOST_CHECK_NO_THROW(model->set_always_visible(false));
}

BOOST_AUTO_TEST_CASE(pose_propagates)
{
	auto model = load_model("test_gltf_loder_joint.glb");
	BOOST_REQUIRE(!model->animations().empty());

	// Get initial joint matrices
	model->pose(0.0f);
	rove::matrix<4,4> mat_at_0 = model->joints()[0]->matrix;

	// Advance time — matrices should change
	model->pose(1000.0f);
	rove::matrix<4,4> mat_at_end = model->joints()[0]->matrix;

	bool changed = false;
	for (std::size_t col = 0; col < 4 && !changed; ++col)
		for (std::size_t row = 0; row < 4 && !changed; ++row)
			if (std::abs(mat_at_0.ij[col][row] - mat_at_end.ij[col][row]) > 1e-4f)
				changed = true;

	BOOST_CHECK(changed);
}

BOOST_AUTO_TEST_CASE(add_joint)
{
	auto model = make_model();
	BOOST_CHECK(model->joints().empty());

	std::shared_ptr<edge::Joint> j = model->add_joint();
	BOOST_REQUIRE(j);
	BOOST_CHECK_EQUAL(model->joints().size(), 1u);
	BOOST_CHECK_EQUAL(j->index, 0u);
}

BOOST_AUTO_TEST_CASE(clear_empties_all)
{
	auto model = load_model("test_gltf_loder_joint.glb");
	BOOST_REQUIRE(!model->joints().empty());
	BOOST_REQUIRE(!model->meshes().empty());

	model->clear();
	BOOST_CHECK(model->joints().empty());
	BOOST_CHECK(model->meshes().empty());
	BOOST_CHECK(model->animations().empty());
	BOOST_CHECK(model->materials().empty());
}

// The plane is two triangles of four corners, placed by its node and then by the world matrix; each is of mesh 0.
BOOST_AUTO_TEST_CASE(the_triangles_of_a_static_model_are_walked_placed)
{
	auto model = load_model("test_gltf_loder_plane.glb");
	rove::matrix<4,4> identity, moved;
	identity.identity();
	moved.identity();
	moved.translate(10.0f, 0.0f, 0.0f);

	std::vector<WalkedTriangle> const here = triangles_of(*model, identity), there = triangles_of(*model, moved);
	BOOST_REQUIRE_EQUAL(here.size(), 2u);
	BOOST_REQUIRE_EQUAL(there.size(), 2u);
	rove::aabb<3> const bounds = model->bounds(identity);
	for (std::size_t i = 0; i < 2; ++i)
	{
		BOOST_CHECK_EQUAL(here[i].mesh, 0);
		BOOST_CHECK_GT(here[i].triangle.area(), 0.0f);
		rove::vec<3> const *const a[] = {&here[i].triangle.A, &here[i].triangle.B, &here[i].triangle.C};
		rove::vec<3> const *const b[] = {&there[i].triangle.A, &there[i].triangle.B, &there[i].triangle.C};
		for (int c = 0; c < 3; ++c)
		{
			BOOST_CHECK_SMALL(b[c]->x - a[c]->x - 10.0f, 1e-5f);
			BOOST_CHECK_SMALL(b[c]->y - a[c]->y, 1e-5f);
			for (int k = 0; k < 3; ++k)
				BOOST_CHECK(a[c]->i[k] >= bounds.lo.i[k] - 1e-5f && a[c]->i[k] <= bounds.hi.i[k] + 1e-5f);
		}
	}
}

// ============================================================================
// bounds(world) tests
// ============================================================================

namespace {

rove::matrix<4,4> identity_matrix()
{
	rove::matrix<4,4> m;
	m.identity();
	return m;
}

void check_non_degenerate(rove::aabb<3> const &b)
{
	BOOST_CHECK_LE(b.lo.x, b.hi.x);
	BOOST_CHECK_LE(b.lo.y, b.hi.y);
	BOOST_CHECK_LE(b.lo.z, b.hi.z);
	float const extent = (b.hi.x - b.lo.x) + (b.hi.y - b.lo.y) + (b.hi.z - b.lo.z);
	BOOST_CHECK_GT(extent, 0.0f);
}

void check_close(rove::aabb<3> const &a, rove::aabb<3> const &b)
{
	BOOST_CHECK_SMALL(std::abs(a.lo.x - b.lo.x), 1e-3f);
	BOOST_CHECK_SMALL(std::abs(a.lo.y - b.lo.y), 1e-3f);
	BOOST_CHECK_SMALL(std::abs(a.lo.z - b.lo.z), 1e-3f);
	BOOST_CHECK_SMALL(std::abs(a.hi.x - b.hi.x), 1e-3f);
	BOOST_CHECK_SMALL(std::abs(a.hi.y - b.hi.y), 1e-3f);
	BOOST_CHECK_SMALL(std::abs(a.hi.z - b.hi.z), 1e-3f);
}

}  // namespace

/// Right after a gltf load -- no pose() -- the bounds are the
/// mesh's, not a degenerate box.
BOOST_AUTO_TEST_CASE(bounds_non_degenerate_after_gltf_load)
{
	auto model = load_model("test_gltf_loder_plane.glb");
	check_non_degenerate(model->bounds(identity_matrix()));
}

/// A binary save/load roundtrip keeps the bounds.
BOOST_AUTO_TEST_CASE(bounds_survive_a_file_roundtrip)
{
	auto source = load_model("test_gltf_loder_plane.glb");

	std::filesystem::path const tmp =
		std::filesystem::temp_directory_path() / "edge_bounds_roundtrip.bin";
	source->save_to_file(tmp.string());

	auto loaded = make_model();
	loaded->load_from_file(tmp.string());
	std::error_code ec;
	std::filesystem::remove(tmp, ec);

	rove::aabb<3> const lb = loaded->bounds(identity_matrix());
	check_non_degenerate(lb);
	check_close(source->bounds(identity_matrix()), lb);
}

/// A model with no meshes has no bounds: bounds() says so rather than
/// return an empty or made-up box.
BOOST_AUTO_TEST_CASE(bounds_of_a_cleared_model_throw)
{
	auto model = load_model("test_gltf_loder_plane.glb");
	check_non_degenerate(model->bounds(identity_matrix()));

	model->clear();
	BOOST_CHECK_THROW((void)model->bounds(identity_matrix()), std::runtime_error);
}

/// clear() then load_from_gltf() gives the bounds of the new geometry.
BOOST_AUTO_TEST_CASE(bounds_after_reload_following_clear)
{
	auto model = load_model("test_gltf_loder_plane.glb");
	rove::aabb<3> const before = model->bounds(identity_matrix());
	model->clear();

	model->load_from_gltf(make_asset_path("test_gltf_loder_plane.glb"));
	rove::aabb<3> const after = model->bounds(identity_matrix());
	check_non_degenerate(after);
	check_close(before, after);
}

/// A skinned plane (test_gltf_loder_joint.glb): the bounds are its skinned
/// vertices, a non-degenerate box.
BOOST_AUTO_TEST_CASE(bounds_valid_for_a_skinned_model)
{
	std::shared_ptr<edge::Renderer> renderer(new edge::NullRenderer(320, 200));
	auto model = std::make_shared<edge::Model>(renderer, edge::SKINNED_PTBNJWT);
	model->load_from_gltf(make_asset_path("test_gltf_loder_joint.glb"));
	model->pose(0.0f);
	check_non_degenerate(model->bounds(identity_matrix()));
}

/// An instance of a model shares its geometry and pose, so its bounds are
/// the source's.
BOOST_AUTO_TEST_CASE(instance_has_the_bounds_of_its_source)
{
	std::shared_ptr<edge::Renderer> renderer(new edge::NullRenderer(320, 200));
	auto source = std::make_shared<edge::Model>(renderer, edge::STATIC_PTBNT);
	source->load_from_gltf(make_asset_path("test_gltf_loder_plane.glb"));

	edge::Model copy{std::shared_ptr<edge::Model const>(source)};
	check_close(source->bounds(identity_matrix()), copy.bounds(identity_matrix()));
}

/// The multi-mesh materials asset: the bounds cover both meshes, the second
/// of which its node moves 2 along x.
BOOST_AUTO_TEST_CASE(bounds_cover_every_mesh_of_the_materials_asset)
{
	auto model = load_model("test_gltf_loder_materials.glb");
	rove::aabb<3> const b = model->bounds(identity_matrix());
	check_non_degenerate(b);
	BOOST_CHECK_GE(b.hi.x, 2.0f);
}

BOOST_AUTO_TEST_CASE(a_model_needs_a_renderer)
{
	BOOST_CHECK_THROW(std::make_shared<edge::Model>(std::shared_ptr<edge::Renderer>(), edge::STATIC_PTBNT), std::invalid_argument);
	BOOST_CHECK_THROW(std::make_shared<edge::Model>(std::shared_ptr<edge::Renderer>(), edge::STATIC_PTBNT), std::invalid_argument);
	BOOST_CHECK_THROW(std::make_shared<edge::Model>(std::shared_ptr<edge::Renderer>(), edge::SKINNED_PTBNJWT), std::invalid_argument);
}

// The scheduler is the draw's, not the model's: one model draws into whichever scheduler of its renderer it is given, and each
// gets what was drawn into it and nothing else.

namespace
{

std::shared_ptr<edge::Camera> camera_at_the_origin()
{
	auto camera = std::make_shared<edge::Camera>();
	camera->set_perspective_projection(1.5f, 1.0f, 0.01f, 1000.0f);
	camera->look_at(rove::vec<3>(0.0f, 0.0f, 5.0f), rove::vec<3>(0.0f, 0.0f, 0.0f), rove::vec<3>(0.0f, 1.0f, 0.0f));
	return camera;
}

/// What a flush of @p scheduler is given, culled or not.
std::uint64_t offered(std::shared_ptr<edge::Scheduler> const &scheduler)
{
	std::uint64_t const before = scheduler->offered_calls_count();
	edge::flush_in_a_pass(scheduler);
	return scheduler->offered_calls_count() - before;
}

template <edge::MeshType M>
void check_draws_go_to_the_scheduler_given(std::string const &asset_name)
{
	std::shared_ptr<edge::Renderer> renderer(new edge::NullRenderer(320, 200));
	auto model = std::make_shared<edge::Model>(renderer, M);
	model->load_from_gltf(make_asset_path(asset_name));
	model->pose(0.0f);
	auto a = std::make_shared<edge::Scheduler>(renderer);
	auto b = std::make_shared<edge::Scheduler>(renderer);
	auto const camera = camera_at_the_origin();

	model->draw(*a, camera, identity_matrix());
	std::uint64_t const one = offered(a);
	BOOST_REQUIRE_GT(one, 0u);
	BOOST_CHECK_EQUAL(offered(b), 0u);

	model->draw(*a, camera, identity_matrix());
	model->draw(*a, camera, identity_matrix());
	model->draw(*b, camera, identity_matrix());
	BOOST_CHECK_EQUAL(offered(a), 2 * one);
	BOOST_CHECK_EQUAL(offered(b), one);

	model->draw(*b, camera, identity_matrix(), [](edge::Mesh const &, rove::obb<3> const &) { return 0u; });
	BOOST_CHECK_EQUAL(offered(b), one);
	BOOST_CHECK_EQUAL(offered(a), 0u);

	// one instanced call for each triangle group, whatever the number of instances
	model->draw_instances(*a, camera, {identity_matrix(), identity_matrix(), identity_matrix()});
	BOOST_CHECK_EQUAL(offered(a), one);
	BOOST_CHECK_EQUAL(offered(b), 0u);
}

}

BOOST_AUTO_TEST_CASE(a_static_model_draws_into_the_scheduler_it_is_given)
{
	check_draws_go_to_the_scheduler_given<edge::STATIC_PTBNT>("test_gltf_loder_materials.glb");
}

BOOST_AUTO_TEST_CASE(a_skinned_model_draws_into_the_scheduler_it_is_given)
{
	check_draws_go_to_the_scheduler_given<edge::SKINNED_PTBNJWT>("test_figure.glb");
}

BOOST_AUTO_TEST_CASE(a_scheduler_of_another_renderer_is_refused_and_given_nothing)
{
	std::shared_ptr<edge::Renderer> renderer(new edge::NullRenderer(320, 200));
	std::shared_ptr<edge::Renderer> other(new edge::NullRenderer(320, 200));
	auto model = std::make_shared<edge::Model>(renderer, edge::STATIC_PTBNT);
	model->load_from_gltf(make_asset_path("test_gltf_loder_plane.glb"));
	auto foreign = std::make_shared<edge::Scheduler>(other);
	auto const camera = camera_at_the_origin();

	BOOST_CHECK_THROW(model->draw(*foreign, camera, identity_matrix()), std::invalid_argument);
	BOOST_CHECK_THROW(model->draw(*foreign, camera, identity_matrix(),
		[](edge::Mesh const &, rove::obb<3> const &) { return 0u; }), std::invalid_argument);
	BOOST_CHECK_THROW(model->draw_instances(*foreign, camera, {identity_matrix()}), std::invalid_argument);
	BOOST_CHECK_EQUAL(offered(foreign), 0u);
}

BOOST_AUTO_TEST_CASE(a_scheduler_whose_renderer_is_gone_is_refused)
{
	std::shared_ptr<edge::Renderer> renderer(new edge::NullRenderer(320, 200));
	auto model = std::make_shared<edge::Model>(renderer, edge::STATIC_PTBNT);
	model->load_from_gltf(make_asset_path("test_gltf_loder_plane.glb"));
	std::shared_ptr<edge::Scheduler> orphan;
	{
		std::shared_ptr<edge::Renderer> gone(new edge::NullRenderer(320, 200));
		orphan = std::make_shared<edge::Scheduler>(gone);
	}
	BOOST_REQUIRE(!orphan->renderer());
	BOOST_CHECK_THROW(model->draw(*orphan, camera_at_the_origin(), identity_matrix()), std::invalid_argument);
}

// --- a model is of meshes of one type, the one it is made with ---------------------------------------------------------------------

BOOST_AUTO_TEST_CASE(a_model_is_of_the_mesh_type_it_is_made_with_and_makes_meshes_of_it)
{
	std::shared_ptr<edge::Renderer> renderer(new edge::NullRenderer(320, 200));
	edge::MeshType const types[] = {edge::STATIC_PNT, edge::STATIC_PTBNT, edge::STATIC_PTBNTC, edge::SKINNED_PNJWT, edge::SKINNED_PTBNJWT,
		edge::SKINNED_PTBNJWTC};
	for (edge::MeshType const &type : types)
	{
		BOOST_TEST_CONTEXT(edge::describe(type))
		{
			BOOST_TEST(edge::Model::has_meshes_of(type));
			auto const model = std::make_shared<edge::Model>(renderer, type);
			BOOST_CHECK(model->mesh_type() == type);
			BOOST_TEST(model->meshes().empty());
			std::shared_ptr<edge::Mesh> const mesh = model->add_mesh();
			BOOST_REQUIRE(mesh);
			BOOST_CHECK(mesh->type() == type);
			BOOST_REQUIRE(model->meshes().size() == 1u);
			BOOST_CHECK(model->meshes()[0] == mesh);
			BOOST_CHECK(mesh->model() == model.get());
			// an instance is of its prototype's type
			BOOST_CHECK(edge::Model(std::shared_ptr<edge::Model const>(model)).mesh_type() == type);
		}
	}
	static_assert(edge::STATIC_PTBNT == edge::MeshType{false, edge::VERTEX_PTBNT::FORMAT} && edge::STATIC_PTBNT != edge::SKINNED_PTBNJWT &&
		edge::STATIC_PNT < edge::SKINNED_PNJWT, "mesh types compare at compile time");
	// the six are six
	for (std::size_t a = 0; a < 6; ++a)
		for (std::size_t b = a + 1; b < 6; ++b)
			BOOST_CHECK(types[a] != types[b]);
	BOOST_CHECK(dynamic_cast<edge::StaticMeshPTBNT *>(std::make_shared<edge::Model>(renderer, edge::STATIC_PTBNT)->add_mesh().get()));
	BOOST_CHECK(dynamic_cast<edge::AnimatedMeshPTBNJWTC *>(std::make_shared<edge::Model>(renderer, edge::SKINNED_PTBNJWTC)->add_mesh().get()));
}

BOOST_AUTO_TEST_CASE(a_model_of_a_type_no_mesh_is_of_is_refused)
{
	std::shared_ptr<edge::Renderer> renderer(new edge::NullRenderer(320, 200));
	edge::MeshType const none[] = {
		edge::MeshType(),                                                    // no component
		{true, edge::VERTEX_PTBNT::FORMAT},                                  // a skin without joints and weights
		{true, edge::VERTEX_PNT::FORMAT},
		{false, edge::VERTEX_PTBNJWT::FORMAT},                               // joints and weights and no skin
		{false, edge::VERTEX_PT::FORMAT},                                    // a vertex of edge's that no model's mesh has
		{false, edge::VERTEX_PTBNT::FORMAT | (1u << 30)},                    // a component edge does not know
		{false, edge::GenericVertex::FORMAT_POSITION},
	};
	for (edge::MeshType const &type : none)
	{
		BOOST_TEST_CONTEXT("skinned " << type.skinned << ", format " << type.format)
		{
			BOOST_TEST(!edge::Model::has_meshes_of(type));
			BOOST_CHECK_THROW(edge::Model(renderer, type), std::invalid_argument);
		}
	}
	BOOST_CHECK_THROW(edge::Model(std::shared_ptr<edge::Renderer>(), edge::STATIC_PTBNT), std::invalid_argument);
}

BOOST_AUTO_TEST_CASE(a_model_loads_data_of_its_type_alone)
{
	std::shared_ptr<edge::Renderer> renderer(new edge::NullRenderer(320, 200));
	auto const source = std::make_shared<edge::Model>(renderer, edge::STATIC_PTBNT);
	source->load_from_gltf(make_asset_path("test_gltf_loder_plane.glb"));
	edge::ModelData const data = source->serialize();
	BOOST_REQUIRE(!data.meshes.empty());
	BOOST_CHECK(data.meshes[0].type == edge::STATIC_PTBNT);
	for (edge::MeshType const &type : {edge::STATIC_PNT, edge::STATIC_PTBNTC, edge::SKINNED_PTBNJWT})
	{
		auto const other = std::make_shared<edge::Model>(renderer, type);
		BOOST_CHECK_THROW(other->load(data, true), std::runtime_error);
	}
	auto const same = std::make_shared<edge::Model>(renderer, edge::STATIC_PTBNT);
	same->load(data, true);
	BOOST_TEST(same->meshes().size() == source->meshes().size());
}

BOOST_AUTO_TEST_CASE(pose_bounds_of_a_model_that_is_not_skinned_are_nothing_to_work_out)
{
	std::shared_ptr<edge::Renderer> renderer(new edge::NullRenderer(320, 200));
	auto const model = std::make_shared<edge::Model>(renderer, edge::STATIC_PTBNT);
	model->load_from_gltf(make_asset_path("test_gltf_loder_plane.glb"));
	rove::aabb<3> const before = model->bounds(identity_matrix());
	model->compute_pose_bounds(0.5f);
	check_close(before, model->bounds(identity_matrix()));
}

BOOST_AUTO_TEST_SUITE_END()

// ============================================================================
// Model-level frustum culling tests
//
// These use a model of STATIC_PTBNT: Model::draw() and its frustum guard.
// ============================================================================

namespace
{

/// Shared fixture that creates a NullRenderer + Scheduler pair, loads a plane
/// model as one of STATIC_PTBNT, and provides helper cameras and world matrices
/// for frustum cull testing.
struct FrustumCullFixture
{
	std::shared_ptr<edge::Renderer> renderer;
	std::shared_ptr<edge::Scheduler> scheduler;

	FrustumCullFixture()
	{
		renderer = std::make_shared<edge::NullRenderer>(320, 200);
		scheduler = std::make_shared<edge::Scheduler>(renderer);
	}

	/// Loads the plane test asset into a model of STATIC_PTBNT of the shared renderer;
	/// the tests draw it into @c scheduler.
	std::shared_ptr<edge::Model> load_plane() const
	{
		auto model = std::make_shared<edge::Model>(renderer, edge::STATIC_PTBNT);
		model->load_from_gltf(make_asset_path("test_gltf_loder_plane.glb"));
		model->pose(0.0f);
		return model;
	}

	/// Camera at (0,0,5) looking toward the origin with a wide FOV and large
	/// far plane — a model at the origin is solidly inside this frustum.
	std::shared_ptr<edge::Camera> camera_facing_model() const
	{
		std::shared_ptr<edge::Camera> cam(new edge::Camera());
		cam->set_perspective_projection(1.5f, 1.0f, 0.01f, 1000.0f);
		cam->look_at(
			rove::vec<3>(0.0f, 0.0f, 5.0f),
			rove::vec<3>(0.0f, 0.0f, 0.0f),
			rove::vec<3>(0.0f, 1.0f, 0.0f));
		return cam;
	}

	/// Camera at (0,0,5000) looking further along +Z with a short far plane
	/// (100 units).  The frustum spans z ≈ [4999.9, 5100] — the origin is
	/// far outside.
	std::shared_ptr<edge::Camera> camera_facing_away() const
	{
		std::shared_ptr<edge::Camera> cam(new edge::Camera());
		cam->set_perspective_projection(1.0f, 1.0f, 0.1f, 100.0f);
		cam->look_at(
			rove::vec<3>(0.0f, 0.0f, 5000.0f),
			rove::vec<3>(0.0f, 0.0f, 5100.0f),
			rove::vec<3>(0.0f, 1.0f, 0.0f));
		return cam;
	}

	/// Identity world matrix — model stays at the origin.
	rove::matrix<4,4> identity_world() const
	{
		rove::matrix<4,4> m;
		m.identity();
		return m;
	}

	/// World matrix that translates the model 100 000 units along X.
	/// Even a wide-FOV camera centred near the origin cannot see this.
	/// Translation is stored in column 3 (column-major convention).
	rove::matrix<4,4> far_world() const
	{
		rove::matrix<4,4> m;
		m.identity();
		m.ij[3][0] = 100000.0f;
		return m;
	}

	/// Total draw calls that reached the scheduler in the last flush.
	std::size_t total_calls() const
	{
		return scheduler->visible_calls_count() +
		       scheduler->invisible_calls_count();
	}
};

}  // namespace

BOOST_AUTO_TEST_SUITE(model_frustum_cull)

/// When the model is at the origin and the camera is looking at it,
/// draw calls must be submitted and counted as visible.
BOOST_FIXTURE_TEST_CASE(draw_submits_draw_calls_when_model_in_frustum, FrustumCullFixture)
{
	auto model = load_plane();
	model->draw(*scheduler, camera_facing_model(), identity_world());
	edge::flush_in_a_pass(scheduler);

	BOOST_CHECK_GT(total_calls(), 0u);
	BOOST_CHECK_GT(scheduler->visible_calls_count(), 0u);
}

/// When the model is translated far outside the camera frustum, draw calls
/// are still submitted but the per-draw-call frustum test culls them.
BOOST_FIXTURE_TEST_CASE(draw_culls_draw_calls_when_model_outside_frustum, FrustumCullFixture)
{
	auto model = load_plane();
	model->draw(*scheduler, camera_facing_model(), far_world());
	edge::flush_in_a_pass(scheduler);

	BOOST_CHECK_EQUAL(scheduler->visible_calls_count(), 0u);
	BOOST_CHECK_GT(scheduler->invisible_calls_count(), 0u);
}

/// With the camera pointing away from the origin, the model at the origin is
/// outside the frustum.  Draw calls are submitted but culled.
BOOST_FIXTURE_TEST_CASE(draw_culls_draw_calls_camera_facing_away, FrustumCullFixture)
{
	auto model = load_plane();
	model->draw(*scheduler, camera_facing_away(), identity_world());
	edge::flush_in_a_pass(scheduler);

	BOOST_CHECK_EQUAL(scheduler->visible_calls_count(), 0u);
	BOOST_CHECK_GT(scheduler->invisible_calls_count(), 0u);
}

/// set_always_visible(true) propagates to per-draw-call level,
/// so draw calls are always counted as visible.
BOOST_FIXTURE_TEST_CASE(draw_bypasses_cull_when_always_visible, FrustumCullFixture)
{
	auto model = load_plane();
	model->set_always_visible(true);
	model->draw(*scheduler, camera_facing_model(), far_world());
	edge::flush_in_a_pass(scheduler);

	BOOST_CHECK_GT(scheduler->visible_calls_count(), 0u);
}

/// set_always_visible(true) bypasses per-draw-call cull even when the
/// camera is pointing away from the model.
BOOST_FIXTURE_TEST_CASE(always_visible_bypasses_cull_with_camera_facing_away, FrustumCullFixture)
{
	auto model = load_plane();
	model->set_always_visible(true);
	model->draw(*scheduler, camera_facing_away(), identity_world());
	edge::flush_in_a_pass(scheduler);

	BOOST_CHECK_GT(scheduler->visible_calls_count(), 0u);
}

/// After toggling always_visible back to false, per-draw-call frustum culling
/// is re-enabled.  A model positioned outside the frustum must be culled.
BOOST_FIXTURE_TEST_CASE(draw_re_enables_cull_after_set_always_visible_false, FrustumCullFixture)
{
	auto model = load_plane();
	model->set_always_visible(true);
	model->set_always_visible(false);
	model->draw(*scheduler, camera_facing_model(), far_world());
	edge::flush_in_a_pass(scheduler);

	BOOST_CHECK_EQUAL(scheduler->visible_calls_count(), 0u);
	BOOST_CHECK_GT(scheduler->invisible_calls_count(), 0u);
}

/// clear() must reset always_visible_ to false.  After clear() + reload,
/// a model outside the frustum must be culled at the draw-call level.
BOOST_FIXTURE_TEST_CASE(clear_resets_always_visible_so_cull_applies_after_reload, FrustumCullFixture)
{
	auto model = load_plane();
	model->set_always_visible(true);
	model->clear();

	// Reload geometry — always_visible_ must remain false (set by clear()).
	model->load_from_gltf(make_asset_path("test_gltf_loder_plane.glb"));
	model->pose(0.0f);

	model->draw(*scheduler, camera_facing_model(), far_world());
	edge::flush_in_a_pass(scheduler);

	BOOST_CHECK_EQUAL(scheduler->visible_calls_count(), 0u);
	BOOST_CHECK_GT(scheduler->invisible_calls_count(), 0u);
}

/// A second sequential draw() call with the same model (no flush in between)
/// must accumulate draw calls in the scheduler.
BOOST_FIXTURE_TEST_CASE(draw_called_twice_accumulates_calls, FrustumCullFixture)
{
	auto model = load_plane();
	model->draw(*scheduler, camera_facing_model(), identity_world());
	model->draw(*scheduler, camera_facing_model(), identity_world());
	edge::flush_in_a_pass(scheduler);

	// Two draws of the same model — each submitted its per-mesh draw calls.
	BOOST_CHECK_GT(total_calls(), 1u);
}

/// When the world matrix positions the model inside the frustum (identity),
/// draw calls are visible.  When drawn again with a far world matrix,
/// those draw calls are culled by the per-draw-call frustum test.
BOOST_FIXTURE_TEST_CASE(world_matrix_determines_cull_per_draw_call, FrustumCullFixture)
{
	auto model = load_plane();

	// First draw: model at origin — visible.
	model->draw(*scheduler, camera_facing_model(), identity_world());
	edge::flush_in_a_pass(scheduler);
	BOOST_REQUIRE_GT(scheduler->visible_calls_count(), 0u);

	// Second draw: same model translated far away — culled.
	model->draw(*scheduler, camera_facing_model(), far_world());
	edge::flush_in_a_pass(scheduler);
	BOOST_CHECK_EQUAL(scheduler->visible_calls_count(), 0u);
	BOOST_CHECK_GT(scheduler->invisible_calls_count(), 0u);
}

BOOST_AUTO_TEST_SUITE_END()
