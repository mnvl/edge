// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

// Black-box tests of compact meshes (serialized_model.h compact_vertices(), SerializedMesh::compact): every float of a vertex but its
// joint weights within half a step of 16 bits over its component's range in the mesh, the ends of each range and a component the same
// throughout as they were, joints and weights and indices exactly; written and read back to the bit; a smaller file; a pose box that
// still holds every vertex; a component that is not a number, and a compact mesh's bytes damaged, refused.

#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include <boost/test/unit_test.hpp>
#include <cereal/archives/binary.hpp>

#include "model.h"
#include "serialized_model.h"
#include "serialized_model_archive.h"

namespace
{

using edge::GenericVertex;
using edge::SerializedMesh;
using edge::SerializedModel;

/// A skinned mesh of @p n vertices (every component a skinned vertex has): smooth positions over some 2 by 1.8 by 0.5 metres, unit
/// normals, tangents and binormals, texture coordinates over the unit square, joints up to @p joints, four weights summing to one;
/// triangles over all of it, a pose box of its positions.
SerializedMesh skinned(std::size_t n, unsigned joints = 60)
{
	std::mt19937 random(7);
	std::uniform_real_distribution<float> unit(0, 1);
	SerializedMesh mesh;
	mesh.serialization_type = "animated_mesh:127";
	mesh.name = "body";
	rove::aabb<3> box;
	box.null();
	for (std::size_t i = 0; i < n; ++i)
	{
		GenericVertex v{};
		float const a = float(i) * 0.013f;
		v.position = rove::vec<3>(std::sin(a) - 0.2f, 0.9f * std::cos(a * 0.7f) + 0.9f, 0.25f * std::sin(a * 3.1f));
		v.normal = rove::vec<3>(std::cos(a), 0, std::sin(a));
		v.tangent = rove::vec<3>(-std::sin(a), 0, std::cos(a));
		v.binormal = rove::vec<3>(0, 1, 0);
		v.texcoords = rove::vec<2>(unit(random), unit(random));
		float left = 1;
		for (int k = 0; k < 4; ++k)
		{
			v.joints[k] = unsigned(random() % joints);
			float const w = k == 3 ? left : left * unit(random);
			v.weights[k] = w;
			left -= w;
		}
		box.extend(v.position);
		mesh.vertices.push_back(v);
	}
	for (std::size_t i = 0; i + 2 < n; ++i)
		for (std::size_t k : {i, i + 1, i + 2})
			mesh.indices.push_back(unsigned(k));
	mesh.pose_bounds = box;
	return mesh;
}

/// The floats of a vertex's components named by @p bits, in order (positions, tangents, ...).
std::vector<float> floats(GenericVertex const &v, bool with_weights)
{
	std::vector<float> out;
	for (int c = 0; c < 3; ++c)
		out.insert(out.end(), {float(v.position[c]), float(v.tangent[c]), float(v.binormal[c]), float(v.normal[c])});
	out.insert(out.end(), {float(v.texcoords[0]), float(v.texcoords[1])});
	if (with_weights)
		for (int k = 0; k < 8; ++k)
			out.push_back(float(v.weights[k]));
	return out;
}

bool same_bits(GenericVertex const &a, GenericVertex const &b)
{
	return std::memcmp(&a, &b, sizeof a) == 0;
}

std::filesystem::path out(std::string const &name)
{
	std::filesystem::path const dir = std::filesystem::temp_directory_path() / "edge_compact_vertices";
	std::filesystem::create_directories(dir);
	return dir / name;
}

SerializedModel model_of(SerializedMesh const &mesh)
{
	SerializedModel model;
	model.meshes.push_back(mesh);
	return model;
}

SerializedModel written_and_read(SerializedMesh const &mesh, std::string const &name)
{
	edge::Model::write_file(model_of(mesh), out(name).string());
	return edge::Model::read_file(out(name).string());
}

}

BOOST_AUTO_TEST_SUITE(compact_meshes)

BOOST_AUTO_TEST_CASE(compact_vertices_puts_every_float_within_half_a_step_of_its_range_and_keeps_joints_weights_and_indices)
{
	SerializedMesh const whole = skinned(5000, 300);          // (joints past a byte)
	SerializedMesh mesh = whole;
	edge::compact_vertices(mesh);
	BOOST_CHECK(mesh.compact);
	BOOST_REQUIRE_EQUAL(mesh.vertices.size(), whole.vertices.size());
	BOOST_CHECK(mesh.indices == whole.indices);
	std::size_t const components = floats(whole.vertices[0], false).size();
	std::vector<float> lo(components, std::numeric_limits<float>::infinity()), hi(components, -std::numeric_limits<float>::infinity());
	for (GenericVertex const &v : whole.vertices)
	{
		std::vector<float> const f = floats(v, false);
		for (std::size_t c = 0; c < components; ++c)
			lo[c] = std::min(lo[c], f[c]), hi[c] = std::max(hi[c], f[c]);
	}
	std::size_t moved = 0;
	std::vector<bool> low_kept(components, false), high_kept(components, false);
	for (std::size_t i = 0; i < whole.vertices.size(); ++i)
	{
		GenericVertex const &a = whole.vertices[i], &b = mesh.vertices[i];
		std::vector<float> const fa = floats(a, false), fb = floats(b, false);
		for (std::size_t c = 0; c < components; ++c)
		{
			// half a step, and the few roundings of a float of the range's size
			float const half_step = (hi[c] - lo[c]) / 65535 / 2, roundings = 4 * std::numeric_limits<float>::epsilon() * std::max(std::abs(lo[c]), std::abs(hi[c]));
			BOOST_CHECK_MESSAGE(std::abs(fa[c] - fb[c]) <= half_step + roundings, "vertex " << i << " float " << c << ": " << fa[c] << " to " << fb[c]);
			BOOST_CHECK(fb[c] >= lo[c] && fb[c] <= hi[c]);
			moved += fa[c] != fb[c];
			low_kept[c] = low_kept[c] || (fa[c] == lo[c] && fb[c] == lo[c]);
			high_kept[c] = high_kept[c] || (fa[c] == hi[c] && fb[c] == hi[c]);
		}
		for (int k = 0; k < 8; ++k)
		{
			BOOST_CHECK_EQUAL(a.joints[k], b.joints[k]);
			BOOST_CHECK(std::memcmp(&a.weights[k], &b.weights[k], sizeof a.weights[k]) == 0);
		}
	}
	BOOST_CHECK(moved > whole.vertices.size());          // (rounded, not kept)
	for (std::size_t c = 0; c < components; ++c)
		BOOST_CHECK_MESSAGE(low_kept[c] && high_kept[c], "float " << c << ": an end of its range moved");
}

BOOST_AUTO_TEST_CASE(compact_vertices_keeps_a_component_the_same_throughout_and_twice_is_once)
{
	SerializedMesh mesh = skinned(300);          // (every binormal (0, 1, 0))
	edge::compact_vertices(mesh);
	for (GenericVertex const &v : mesh.vertices)
		BOOST_CHECK(v.binormal[0] == 0 && v.binormal[1] == 1 && v.binormal[2] == 0);
	SerializedMesh again = mesh;
	edge::compact_vertices(again);
	BOOST_REQUIRE_EQUAL(again.vertices.size(), mesh.vertices.size());
	for (std::size_t i = 0; i < mesh.vertices.size(); ++i)
		BOOST_CHECK_MESSAGE(same_bits(again.vertices[i], mesh.vertices[i]), "vertex " << i);
	BOOST_CHECK(again.pose_bounds->lo == mesh.pose_bounds->lo && again.pose_bounds->hi == mesh.pose_bounds->hi);
}

BOOST_AUTO_TEST_CASE(compact_vertices_leaves_the_pose_box_holding_every_vertex)
{
	SerializedMesh mesh = skinned(4000);
	edge::compact_vertices(mesh);
	BOOST_REQUIRE(mesh.pose_bounds);
	for (GenericVertex const &v : mesh.vertices)
		for (int c = 0; c < 3; ++c)
			BOOST_CHECK(v.position[c] >= mesh.pose_bounds->lo[c] && v.position[c] <= mesh.pose_bounds->hi[c]);
}

BOOST_AUTO_TEST_CASE(compact_vertices_refuses_a_float_that_is_not_a_number_and_leaves_the_mesh)
{
	for (float const bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()})
	{
		SerializedMesh mesh = skinned(50);
		mesh.vertices[17].texcoords[1] = bad;
		SerializedMesh const before = mesh;
		BOOST_CHECK_THROW(edge::compact_vertices(mesh), std::invalid_argument);
		BOOST_CHECK(!mesh.compact);
		for (std::size_t i = 0; i < mesh.vertices.size(); ++i)
			BOOST_CHECK(same_bits(mesh.vertices[i], before.vertices[i]));
	}
}

BOOST_AUTO_TEST_CASE(a_compact_mesh_comes_back_from_its_file_to_the_bit)
{
	for (std::size_t const n : {std::size_t(3), std::size_t(70000)})          // (indices in 16 bits, and past them)
		BOOST_TEST_CONTEXT(n << " vertices")
		{
			SerializedMesh mesh = skinned(n, n == 3 ? 4 : 300);
			edge::compact_vertices(mesh);
			SerializedModel const read = written_and_read(mesh, "round.edge");
			BOOST_REQUIRE_EQUAL(read.meshes.size(), 1u);
			SerializedMesh const &back = read.meshes[0];
			BOOST_CHECK(back.compact);
			BOOST_REQUIRE_EQUAL(back.vertices.size(), mesh.vertices.size());
			for (std::size_t i = 0; i < mesh.vertices.size(); ++i)
				if (!same_bits(back.vertices[i], mesh.vertices[i]))
				{
					BOOST_ERROR("vertex " << i << " not as written");
					break;
				}
			BOOST_CHECK(back.indices == mesh.indices);
			BOOST_CHECK(back.pose_bounds->lo == mesh.pose_bounds->lo && back.pose_bounds->hi == mesh.pose_bounds->hi);
		}
}

BOOST_AUTO_TEST_CASE(a_mesh_marked_compact_but_not_made_so_is_written_as_compact_vertices_would_leave_it)
{
	SerializedMesh marked = skinned(2000);
	marked.compact = true;
	SerializedMesh made = skinned(2000);
	edge::compact_vertices(made);
	SerializedModel const read = written_and_read(marked, "marked.edge");
	SerializedMesh const &back = read.meshes.at(0);
	BOOST_REQUIRE_EQUAL(back.vertices.size(), made.vertices.size());
	for (std::size_t i = 0; i < made.vertices.size(); ++i)
		BOOST_CHECK_MESSAGE(same_bits(back.vertices[i], made.vertices[i]), "vertex " << i);
}

BOOST_AUTO_TEST_CASE(a_mesh_not_compact_comes_back_whole)
{
	SerializedMesh const mesh = skinned(2000);
	SerializedModel const read = written_and_read(mesh, "whole.edge");
	SerializedMesh const &back = read.meshes.at(0);
	BOOST_CHECK(!back.compact);
	BOOST_REQUIRE_EQUAL(back.vertices.size(), mesh.vertices.size());
	for (std::size_t i = 0; i < mesh.vertices.size(); ++i)
		BOOST_CHECK(same_bits(back.vertices[i], mesh.vertices[i]));
}

BOOST_AUTO_TEST_CASE(a_compact_mesh_takes_the_file_well_under_two_thirds_of_its_whole_bytes)
{
	SerializedMesh const whole = skinned(20000);
	SerializedMesh compact = whole;
	edge::compact_vertices(compact);
	edge::Model::write_file(model_of(whole), out("size_whole.edge").string());
	edge::Model::write_file(model_of(compact), out("size_compact.edge").string());
	auto const a = std::filesystem::file_size(out("size_whole.edge")), b = std::filesystem::file_size(out("size_compact.edge"));
	BOOST_CHECK_MESSAGE(b * 3 < a * 2, "compact " << b << " bytes, whole " << a);
}

BOOST_AUTO_TEST_CASE(a_compact_mesh_whose_bytes_are_damaged_is_refused)
{
	// the file's last mesh ends with its lods (none: a u64 count), its morph targets (none) before them; before those its indices
	// (a u64 length, a u8 width, the indices) and before those its vertices.  Damaged: the index width, a range's ends, cut short.
	SerializedMesh mesh = skinned(40);
	edge::compact_vertices(mesh);
	edge::Model::write_file(model_of(mesh), out("damaged.edge").string());
	std::ifstream in(out("damaged.edge"), std::ios::binary);
	std::string const whole((std::istreambuf_iterator<char>(in)), {});
	std::size_t const indices = mesh.indices.size() * 2 + 1;          // (16 bits each, after their width)
	std::size_t const width_at = whole.size() - 8 - 8 - 8 - 8 - indices;          // (joints, animations, lods, morph targets: none of each)
	BOOST_REQUIRE_EQUAL(int(whole[width_at]), 2);
	auto const refused = [&](std::string const &bytes, std::string const &what) {
		std::ofstream(out("damaged_copy.edge"), std::ios::binary | std::ios::trunc) << bytes;
		BOOST_CHECK_MESSAGE([&] {
			try
			{
				edge::Model::read_file(out("damaged_copy.edge").string());
				return false;
			}
			catch (std::runtime_error const &)
			{
				return true;
			}
		}(), what << " read");
	};
	for (char const width : {char(0), char(1), char(3), char(8)})
	{
		std::string bytes = whole;
		bytes[width_at] = width;
		refused(bytes, "an index width of " + std::to_string(int(width)));
	}
	std::string big = whole;
	std::uint16_t const past = 40;          // (an index past the vertices)
	std::memcpy(big.data() + width_at + 1, &past, 2);
	refused(big, "an index past the vertices");
}

BOOST_AUTO_TEST_SUITE_END()
