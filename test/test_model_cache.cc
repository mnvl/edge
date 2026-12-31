// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <boost/test/unit_test.hpp>

#include "animated_mesh.h"
#include "model.h"
#include "animated_mesh.h"
#include "model_cache.h"
#include "null_renderer.h"
#include "static_mesh.h"
#include "model.h"
#include "static_mesh.h"
#include "test_fixture.h"
#include "test_triangles.h"

namespace
{

std::string asset(std::string const &name)
{
	return edge::TestFixture::graphic_sources_path() + "test/data/" + name;
}

std::shared_ptr<edge::Renderer> make_renderer()
{
	std::shared_ptr<edge::Renderer> renderer(new edge::NullRenderer(320, 200));
	return renderer;
}

template <class V>
edge::BasicStaticMesh<V> const &static_mesh(std::shared_ptr<edge::Mesh> const &mesh)
{
	auto const *result = dynamic_cast<edge::BasicStaticMesh<V> const *>(mesh.get());
	BOOST_REQUIRE(result);
	return *result;
}

template <class V>
std::vector<char> vertex_bytes(std::shared_ptr<edge::Mesh> const &mesh)
{
	std::shared_ptr<edge::VertexBuffer> const &buffer = static_mesh<V>(mesh).vertex_buffer();
	auto buffer_mapping = buffer->read();
	char const *begin = buffer_mapping.as<char const>().data();
	std::vector<char> bytes(begin, begin + buffer->size());
	buffer_mapping.unmap();
	return bytes;
}

std::vector<rove::matrix<4,4>> joint_matrices(edge::Model const &model)
{
	std::vector<rove::matrix<4,4>> result;
	for (auto const &joint : model.joints())
	{
		result.push_back(joint->matrix);
	}
	return result;
}

bool same_matrices(std::vector<rove::matrix<4,4>> const &a, std::vector<rove::matrix<4,4>> const &b)
{
	return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(a[0])) == 0;
}

struct CacheFixture
{
	std::shared_ptr<edge::Renderer> renderer = make_renderer();
	edge::ModelCache cache{renderer};
};

}

BOOST_FIXTURE_TEST_SUITE(model_cache, CacheFixture)

BOOST_AUTO_TEST_CASE(instances_share_geometry_and_textures_but_not_materials)
{
	auto a = cache.load(asset("test_gltf_loder_directions.glb"), edge::STATIC_PTBNT);
	auto b = cache.load(asset("test_gltf_loder_directions.glb"), edge::STATIC_PTBNT);

	BOOST_REQUIRE(a != b);
	BOOST_CHECK_EQUAL(cache.prototypes_count(), 1u);
	BOOST_CHECK(a->renderer() == renderer);

	BOOST_REQUIRE(!a->meshes().empty());
	BOOST_REQUIRE_EQUAL(a->meshes().size(), b->meshes().size());
	for (std::size_t i = 0; i < a->meshes().size(); ++i)
	{
		auto const &ma = static_mesh<edge::VERTEX_PTBNT>(a->meshes()[i]);
		auto const &mb = static_mesh<edge::VERTEX_PTBNT>(b->meshes()[i]);
		BOOST_CHECK(a->meshes()[i] != b->meshes()[i]);
		BOOST_CHECK(ma.vertex_buffer() == mb.vertex_buffer());
		BOOST_CHECK(ma.index_buffer() == mb.index_buffer());
		BOOST_CHECK(a->meshes()[i]->model() == a.get());
		BOOST_CHECK(b->meshes()[i]->model() == b.get());
	}

	BOOST_REQUIRE(!a->materials().empty());
	BOOST_REQUIRE_EQUAL(a->materials().size(), b->materials().size());
	std::size_t textured = 0;
	for (std::size_t i = 0; i < a->materials().size(); ++i)
	{
		std::shared_ptr<edge::Material> const &ma = a->materials()[i];
		std::shared_ptr<edge::Material> const &mb = b->materials()[i];
		BOOST_CHECK(ma != mb);
		BOOST_CHECK_EQUAL(ma->name(), mb->name());
		BOOST_REQUIRE_EQUAL(ma->diffuse_textures_count(), mb->diffuse_textures_count());
		for (std::size_t t = 0; t < ma->diffuse_textures_count(); ++t)
		{
			BOOST_CHECK(ma->diffuse_texture(t) == mb->diffuse_texture(t));
			++textured;
		}
	}
	// The asset has a texture; without one the sharing check above is vacuous.
	BOOST_CHECK_GT(textured, 0u);
}

BOOST_AUTO_TEST_CASE(triangles_draw_with_the_instances_own_materials)
{
	auto a = cache.load(asset("test_gltf_loder_materials.glb"), edge::STATIC_PTBNT);
	auto b = cache.load(asset("test_gltf_loder_materials.glb"), edge::STATIC_PTBNT);

	std::size_t checked = 0;
	for (auto const &mesh : a->meshes())
	{
		for (auto const &triangles : mesh->triangles())
		{
			BOOST_REQUIRE(triangles.material_ptr);
			bool in_a = false;
			for (auto const &material : a->materials())
				in_a = in_a || material == triangles.material_ptr;
			for (auto const &material : b->materials())
				BOOST_CHECK(material != triangles.material_ptr);
			BOOST_CHECK(in_a);
			++checked;
		}
	}
	BOOST_CHECK_GT(checked, 1u);
}

BOOST_AUTO_TEST_CASE(material_state_set_on_one_instance_stays_there)
{
	auto a = cache.load(asset("test_gltf_loder_materials.glb"), edge::STATIC_PTBNT);
	auto b = cache.load(asset("test_gltf_loder_materials.glb"), edge::STATIC_PTBNT);
	rove::vec<4> const before = b->materials()[0]->extra_parameter(0);

	a->set_materials_extra_parameter(0, rove::vec<4>(7.0f, 0.0f, 0.0f, 0.0f));
	a->materials()[0]->set_cull_mode(edge::Material::CullMode::CW);

	BOOST_CHECK_EQUAL(a->materials()[0]->extra_parameter(0).x, 7.0f);
	BOOST_CHECK_EQUAL(b->materials()[0]->extra_parameter(0).x, before.x);
	BOOST_CHECK(b->materials()[0]->cull_mode() != edge::Material::CullMode::CW);

	// And a third instance starts from the file, not from what a did.
	auto c = cache.load(asset("test_gltf_loder_materials.glb"), edge::STATIC_PTBNT);
	BOOST_CHECK_EQUAL(c->materials()[0]->extra_parameter(0).x, before.x);
}

BOOST_AUTO_TEST_CASE(an_instance_matches_a_direct_load)
{
	auto direct = std::make_shared<edge::Model>(renderer, edge::SKINNED_PTBNJWT);
	direct->load_from_gltf(asset("test_figure.glb"));
	auto instance = cache.load(asset("test_figure.glb"), edge::SKINNED_PTBNJWT);
	// A second instance, so the one compared is not the first copy made.
	instance = cache.load(asset("test_figure.glb"), edge::SKINNED_PTBNJWT);

	BOOST_REQUIRE_EQUAL(instance->meshes().size(), direct->meshes().size());
	BOOST_REQUIRE_EQUAL(instance->joints().size(), direct->joints().size());
	BOOST_REQUIRE_EQUAL(instance->animations().size(), direct->animations().size());
	BOOST_REQUIRE_EQUAL(instance->materials().size(), direct->materials().size());
	for (std::size_t i = 0; i < direct->meshes().size(); ++i)
	{
		BOOST_CHECK(vertex_bytes<edge::VERTEX_PTBNJWT>(instance->meshes()[i]) ==
			vertex_bytes<edge::VERTEX_PTBNJWT>(direct->meshes()[i]));
	}

	for (float t : {0.0f, 0.37f, 1.2f})
	{
		direct->pose(t);
		instance->pose(t);
		BOOST_CHECK(same_matrices(joint_matrices(*instance), joint_matrices(*direct)));
	}

	rove::matrix<4,4> world;
	world.identity();
	rove::aabb<3> const a = instance->bounds(world);
	rove::aabb<3> const b = direct->bounds(world);
	BOOST_CHECK(std::memcmp(&a, &b, sizeof(a)) == 0);
	BOOST_CHECK_EQUAL(triangles_of(*instance, world).size(), triangles_of(*direct, world).size());
}

BOOST_AUTO_TEST_CASE(each_instance_poses_alone)
{
	auto a = cache.load(asset("test_gltf_loder_animation.glb"), edge::SKINNED_PTBNJWT);
	auto b = cache.load(asset("test_gltf_loder_animation.glb"), edge::SKINNED_PTBNJWT);
	BOOST_REQUIRE(!a->animations().empty());

	a->pose(-1000.0f);
	b->pose(-1000.0f);
	auto const b_start = joint_matrices(*b);

	// Through the Animation, not the model: pose rebuilds the joints of
	// the model the animation is bound to, which has to be a, not the
	// prototype and not b.
	a->animations()[0]->pose(1000.0f);
	BOOST_CHECK(!same_matrices(joint_matrices(*a), b_start));
	BOOST_CHECK(same_matrices(joint_matrices(*b), b_start));

	for (std::size_t i = 0; i < a->joints().size(); ++i)
	{
		BOOST_CHECK(a->joints()[i] != b->joints()[i]);
		if (auto parent = a->joints()[i]->parent.lock())
		{
			bool in_a = false;
			for (auto const &joint : a->joints())
				in_a = in_a || joint == parent;
			BOOST_CHECK(in_a);
		}
	}
}

BOOST_AUTO_TEST_CASE(model_type_is_part_of_the_key)
{
	auto as_static = cache.load(asset("test_gltf_loder_animation.glb"), edge::STATIC_PTBNT);
	auto as_animated = cache.load(asset("test_gltf_loder_animation.glb"), edge::SKINNED_PTBNJWT);
	BOOST_CHECK_EQUAL(cache.prototypes_count(), 2u);
	BOOST_CHECK(dynamic_cast<edge::StaticMeshPTBNT const *>(as_static->meshes()[0].get()));
	BOOST_CHECK(dynamic_cast<edge::AnimatedMeshPTBNJWT const *>(as_animated->meshes()[0].get()));
}

BOOST_AUTO_TEST_CASE(edge_files_load_through_the_cache)
{
	std::string const path = "model_cache_test.edge";
	{
		auto source = std::make_shared<edge::Model>(renderer, edge::STATIC_PTBNT);
		source->load_from_gltf(asset("test_gltf_loder_directions.glb"));
		source->save_to_file(path);
	}
	auto direct = std::make_shared<edge::Model>(renderer, edge::STATIC_PTBNT);
	direct->load_from_file(path);
	auto instance = cache.load(path, edge::STATIC_PTBNT);
	std::remove(path.c_str());

	BOOST_REQUIRE_EQUAL(instance->meshes().size(), direct->meshes().size());
	BOOST_CHECK(vertex_bytes<edge::VERTEX_PTBNT>(instance->meshes()[0]) ==
		vertex_bytes<edge::VERTEX_PTBNT>(direct->meshes()[0]));
}

BOOST_AUTO_TEST_CASE(a_failed_load_caches_nothing)
{
	BOOST_CHECK_THROW(cache.load(asset("no_such_model.glb"), edge::STATIC_PTBNT), std::exception);
	BOOST_CHECK_EQUAL(cache.prototypes_count(), 0u);
	BOOST_CHECK_THROW(cache.load(asset("no_such_model.glb"), edge::STATIC_PTBNT), std::exception);

	BOOST_CHECK_THROW(cache.load(
		asset("test_gltf_loder_animation_invalid_times.gltf"), edge::STATIC_PTBNT), std::exception);
	BOOST_CHECK_EQUAL(cache.prototypes_count(), 0u);
}

BOOST_AUTO_TEST_CASE(instances_outlive_a_cleared_cache)
{
	auto a = cache.load(asset("cone.glb"), edge::STATIC_PTBNT);
	auto const bytes = vertex_bytes<edge::VERTEX_PTBNT>(a->meshes()[0]);
	cache.clear();
	BOOST_CHECK_EQUAL(cache.prototypes_count(), 0u);
	BOOST_CHECK(vertex_bytes<edge::VERTEX_PTBNT>(a->meshes()[0]) == bytes);

	// Cleared means read again: the new instance has buffers of its own.
	auto b = cache.load(asset("cone.glb"), edge::STATIC_PTBNT);
	BOOST_CHECK_EQUAL(cache.prototypes_count(), 1u);
	BOOST_CHECK(static_mesh<edge::VERTEX_PTBNT>(a->meshes()[0]).vertex_buffer() !=
		static_mesh<edge::VERTEX_PTBNT>(b->meshes()[0]).vertex_buffer());
}

// The cache holds its prototypes weakly and each instance holds its prototype: a model is read once for as long as anything draws
// it, and its GPU memory goes with its last instance.

namespace
{

std::weak_ptr<edge::VertexBuffer> buffer_of(std::shared_ptr<edge::Model> const &model)
{
	return static_mesh<edge::VERTEX_PTBNT>(model->meshes()[0]).vertex_buffer();
}

}

BOOST_AUTO_TEST_CASE(a_model_stays_cached_while_an_instance_of_it_lives)
{
	auto a = cache.load(asset("cone.glb"), edge::STATIC_PTBNT);
	auto b = cache.load(asset("cone.glb"), edge::STATIC_PTBNT);
	auto const buffer = buffer_of(a).lock();
	a.reset();
	auto c = cache.load(asset("cone.glb"), edge::STATIC_PTBNT);
	BOOST_CHECK(buffer_of(c).lock() == buffer);
	BOOST_CHECK_EQUAL(cache.prototypes_count(), 1u);
}

BOOST_AUTO_TEST_CASE(a_model_no_instance_uses_is_released)
{
	auto a = cache.load(asset("cone.glb"), edge::STATIC_PTBNT);
	std::weak_ptr<edge::VertexBuffer> const buffer = buffer_of(a);
	BOOST_REQUIRE(!buffer.expired());
	a.reset();
	BOOST_CHECK(buffer.expired());
	BOOST_CHECK_EQUAL(cache.prototypes_count(), 0u);
}

BOOST_AUTO_TEST_CASE(a_released_model_is_read_again)
{
	auto a = cache.load(asset("cone.glb"), edge::STATIC_PTBNT);
	auto const bytes = vertex_bytes<edge::VERTEX_PTBNT>(a->meshes()[0]);
	a.reset();
	auto b = cache.load(asset("cone.glb"), edge::STATIC_PTBNT);
	BOOST_CHECK(vertex_bytes<edge::VERTEX_PTBNT>(b->meshes()[0]) == bytes);
	BOOST_CHECK_EQUAL(cache.prototypes_count(), 1u);
}

BOOST_AUTO_TEST_CASE(sweep_drops_the_entries_of_released_models)
{
	auto a = cache.load(asset("cone.glb"), edge::STATIC_PTBNT);
	auto b = cache.load(asset("test_gltf_loder_directions.glb"), edge::STATIC_PTBNT);
	auto const b_buffer = buffer_of(b);
	a.reset();
	BOOST_CHECK_EQUAL(cache.sweep(), 1u);
	BOOST_CHECK_EQUAL(cache.sweep(), 0u);
	BOOST_CHECK_EQUAL(cache.prototypes_count(), 1u);
	// the live entry kept: loaded again, the same buffers
	auto c = cache.load(asset("test_gltf_loder_directions.glb"), edge::STATIC_PTBNT);
	BOOST_CHECK(buffer_of(c).lock() == b_buffer.lock());
}

BOOST_AUTO_TEST_CASE(a_prototype_held_outside_the_cache_stays_cached)
{
	auto a = cache.load(asset("cone.glb"), edge::STATIC_PTBNT);
	std::shared_ptr<edge::Model const> const held = a->prototype();
	auto const buffer = buffer_of(a);
	a.reset();
	BOOST_CHECK_EQUAL(cache.sweep(), 0u);
	BOOST_CHECK_EQUAL(cache.prototypes_count(), 1u);
	auto b = cache.load(asset("cone.glb"), edge::STATIC_PTBNT);
	BOOST_CHECK(b->prototype() == held);
	BOOST_CHECK(buffer_of(b).lock() == buffer.lock());
}

BOOST_AUTO_TEST_CASE(a_cleared_instance_releases_its_prototype)
{
	auto a = cache.load(asset("cone.glb"), edge::STATIC_PTBNT);
	a->clear();
	BOOST_CHECK_EQUAL(cache.prototypes_count(), 0u);
	BOOST_CHECK_EQUAL(cache.sweep(), 1u);
}

BOOST_AUTO_TEST_CASE(a_model_loaded_on_its_own_holds_nothing)
{
	auto direct = std::make_shared<edge::Model>(renderer, edge::STATIC_PTBNT);
	direct->load_from_gltf(asset("cone.glb"));
	BOOST_CHECK(!direct->prototype());
	auto instance = cache.load(asset("cone.glb"), edge::STATIC_PTBNT);
	BOOST_REQUIRE(instance->prototype());
	instance->clear();
	BOOST_CHECK(!instance->prototype());
}

// An instance is made of its prototype's shared_ptr, and holds it for as long as it lives.

BOOST_AUTO_TEST_CASE(an_instance_of_a_shared_prototype_holds_it)
{
	auto prototype = std::make_shared<edge::Model>(renderer, edge::STATIC_PTBNT);
	prototype->load_from_gltf(asset("cone.glb"));
	std::weak_ptr<edge::Model> watch = prototype;
	auto instance = std::make_shared<edge::Model>(std::shared_ptr<edge::Model const>(prototype));
	BOOST_CHECK(instance->prototype() == prototype);
	prototype.reset();
	BOOST_CHECK(!watch.expired());
	instance.reset();
	BOOST_CHECK(watch.expired());
}

BOOST_FIXTURE_TEST_CASE(a_file_loaded_as_two_mesh_types_is_two_prototypes_each_of_its_type, CacheFixture)
{
	auto a = cache.load(asset("cone.glb"), edge::STATIC_PTBNT);
	auto b = cache.load(asset("cone.glb"), edge::STATIC_PNT);
	auto c = cache.load(asset("cone.glb"), edge::STATIC_PTBNT);
	BOOST_CHECK(a->mesh_type() == edge::STATIC_PTBNT);
	BOOST_CHECK(b->mesh_type() == edge::STATIC_PNT);
	BOOST_CHECK(a->prototype() != b->prototype());
	BOOST_CHECK(a->prototype() == c->prototype());
	BOOST_CHECK_EQUAL(cache.prototypes_count(), 2u);
	BOOST_CHECK(dynamic_cast<edge::StaticMeshPNT const *>(b->meshes().at(0).get()));
	BOOST_CHECK_THROW(cache.load(asset("cone.glb"), edge::MeshType{true, edge::VERTEX_PNT::FORMAT}), std::invalid_argument);
	BOOST_CHECK_EQUAL(cache.prototypes_count(), 2u);
}

BOOST_AUTO_TEST_CASE(a_null_prototype_is_refused)
{
	BOOST_CHECK_THROW(edge::Model(std::shared_ptr<edge::Model const>()),
		std::invalid_argument);
}

// The CPU copies of the geometry (vertices(), indices()) are the prototype's, not copied into each instance:
// a scene of a few hundred placed objects loads without copying each one's vertices.  An instance's mesh given geometry of its own
// has it alone.

BOOST_AUTO_TEST_CASE(instances_share_the_cpu_geometry)
{
	auto a = cache.load(asset("test_gltf_loder_directions.glb"), edge::STATIC_PTBNT);
	auto b = cache.load(asset("test_gltf_loder_directions.glb"), edge::STATIC_PTBNT);
	BOOST_REQUIRE(!a->meshes().empty());
	for (std::size_t i = 0; i < a->meshes().size(); ++i)
	{
		auto const &ma = static_mesh<edge::VERTEX_PTBNT>(a->meshes()[i]);
		auto const &mb = static_mesh<edge::VERTEX_PTBNT>(b->meshes()[i]);
		BOOST_REQUIRE(!ma.vertices().empty() && !ma.indices().empty());
		BOOST_CHECK(ma.vertices().data() == mb.vertices().data());
		BOOST_CHECK(ma.indices().data() == mb.indices().data());
	}
	auto animated_a = cache.load(asset("test_gltf_loder_animation.glb"), edge::SKINNED_PTBNJWT);
	auto animated_b = cache.load(asset("test_gltf_loder_animation.glb"), edge::SKINNED_PTBNJWT);
	auto const *pa = dynamic_cast<edge::AnimatedMeshPTBNJWT const *>(animated_a->meshes()[0].get());
	auto const *pb = dynamic_cast<edge::AnimatedMeshPTBNJWT const *>(animated_b->meshes()[0].get());
	BOOST_REQUIRE(pa && pb && !pa->vertices().empty());
	BOOST_CHECK(pa->vertices().data() == pb->vertices().data());
	BOOST_CHECK(pa->indices().data() == pb->indices().data());
}

BOOST_AUTO_TEST_CASE(geometry_given_to_an_instance_is_its_own)
{
	auto a = cache.load(asset("cone.glb"), edge::STATIC_PTBNT);
	auto b = cache.load(asset("cone.glb"), edge::STATIC_PTBNT);
	auto const &ma = static_mesh<edge::VERTEX_PTBNT>(a->meshes()[0]);
	auto const &mb = static_mesh<edge::VERTEX_PTBNT>(b->meshes()[0]);
	std::vector<edge::BasicStaticMesh<edge::VERTEX_PTBNT>::index_type> const original(ma.indices().begin(), ma.indices().end());
	BOOST_REQUIRE_GT(original.size(), 3u);
	std::vector<unsigned> reversed(original.rbegin(), original.rend());
	b->meshes()[0]->set_indices(reversed);

	BOOST_CHECK(std::equal(mb.indices().begin(), mb.indices().end(), reversed.begin(), reversed.end()));
	BOOST_CHECK(std::ranges::equal(ma.indices(), original));
	BOOST_CHECK(ma.indices().data() != mb.indices().data());
	// the prototype's are as they were: another instance has them, shared with the first
	auto c = cache.load(asset("cone.glb"), edge::STATIC_PTBNT);
	auto const &mc = static_mesh<edge::VERTEX_PTBNT>(c->meshes()[0]);
	BOOST_CHECK(std::ranges::equal(mc.indices(), original));
	BOOST_CHECK(mc.indices().data() == ma.indices().data());
}

BOOST_AUTO_TEST_SUITE_END()

// A cache made with Keep::ALWAYS holds its models itself: a file is read once for the cache's life, whether or not an instance of
// it lives (a scene generator places a few hundred models in a scene and lets them go, then places them again in the next);
// sweep() lets go of the ones nothing else holds, and clear() of all.

struct KeepingCacheFixture
{
	std::shared_ptr<edge::Renderer> renderer = make_renderer();
	edge::ModelCache cache{renderer, edge::GltfOptions(), edge::ModelCache::Keep::ALWAYS};
};

BOOST_FIXTURE_TEST_SUITE(model_cache_keeping_its_models, KeepingCacheFixture)

BOOST_AUTO_TEST_CASE(a_model_no_instance_uses_stays_cached)
{
	auto a = cache.load(asset("cone.glb"), edge::STATIC_PTBNT);
	std::weak_ptr<edge::VertexBuffer> const buffer = model_cache::buffer_of(a);
	a.reset();
	BOOST_CHECK(!buffer.expired());
	BOOST_CHECK_EQUAL(cache.prototypes_count(), 1u);
	auto b = cache.load(asset("cone.glb"), edge::STATIC_PTBNT);
	BOOST_CHECK(model_cache::buffer_of(b).lock() == buffer.lock());
	BOOST_CHECK_EQUAL(cache.prototypes_count(), 1u);
}

BOOST_AUTO_TEST_CASE(a_file_is_read_once_for_the_caches_life)
{
	std::string const path = "model_cache_keeping_test.edge";
	{
		auto source = std::make_shared<edge::Model>(renderer, edge::STATIC_PTBNT);
		source->load_from_gltf(asset("cone.glb"));
		source->save_to_file(path);
	}
	int reads = 0;
	cache.read_edge_files_with([&reads](std::string const &filename) {
		++reads;
		std::ifstream file(filename, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	});
	for (int i = 0; i < 3; ++i)
		BOOST_REQUIRE(!cache.load(path, edge::STATIC_PTBNT)->meshes().empty());     // each let go at once
	std::remove(path.c_str());
	BOOST_CHECK_EQUAL(reads, 1);
}

BOOST_AUTO_TEST_CASE(sweep_releases_the_models_nothing_else_holds)
{
	auto a = cache.load(asset("cone.glb"), edge::STATIC_PTBNT);
	auto b = cache.load(asset("test_gltf_loder_directions.glb"), edge::STATIC_PTBNT);
	std::weak_ptr<edge::VertexBuffer> const a_buffer = model_cache::buffer_of(a), b_buffer = model_cache::buffer_of(b);
	BOOST_CHECK_EQUAL(cache.sweep(), 0u);           // both have instances
	a.reset();
	BOOST_CHECK(!a_buffer.expired());               // kept until swept
	BOOST_CHECK_EQUAL(cache.sweep(), 1u);
	BOOST_CHECK_EQUAL(cache.sweep(), 0u);
	BOOST_CHECK(a_buffer.expired());
	BOOST_CHECK_EQUAL(cache.prototypes_count(), 1u);
	auto c = cache.load(asset("test_gltf_loder_directions.glb"), edge::STATIC_PTBNT);
	BOOST_CHECK(model_cache::buffer_of(c).lock() == b_buffer.lock());
}

BOOST_AUTO_TEST_CASE(a_prototype_held_outside_the_cache_is_not_swept)
{
	auto a = cache.load(asset("cone.glb"), edge::STATIC_PTBNT);
	std::shared_ptr<edge::Model const> const held = a->prototype();
	a.reset();
	BOOST_CHECK_EQUAL(cache.sweep(), 0u);
	BOOST_CHECK(cache.load(asset("cone.glb"), edge::STATIC_PTBNT)->prototype() == held);
}

BOOST_AUTO_TEST_CASE(clear_releases_every_model_and_keeps_the_instances)
{
	auto a = cache.load(asset("cone.glb"), edge::STATIC_PTBNT);
	std::weak_ptr<edge::VertexBuffer> const buffer = model_cache::buffer_of(a);
	cache.clear();
	BOOST_CHECK_EQUAL(cache.prototypes_count(), 0u);
	BOOST_CHECK(!buffer.expired());
	a.reset();
	BOOST_CHECK(buffer.expired());
}

BOOST_AUTO_TEST_CASE(a_failed_load_caches_nothing)
{
	BOOST_CHECK_THROW(cache.load(asset("no_such_model.glb"), edge::STATIC_PTBNT), std::exception);
	BOOST_CHECK_EQUAL(cache.prototypes_count(), 0u);
	BOOST_CHECK_EQUAL(cache.sweep(), 0u);
}

BOOST_AUTO_TEST_SUITE_END()
