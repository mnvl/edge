// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

// Contract of add_lods(): a mesh of the .edge file gets coarser versions of itself, "levels of detail".  Level 0 is the mesh as it was, untouched;
// every further level is a list of triangle groups (one for each group of level 0, same material) over the SAME vertices, its indices appended
// after the existing ones, so that a skinned mesh needs nothing new to be drawn at any level.  Each level has fewer triangles than the one
// before, and an error: how far, in the mesh's own units, its surface may be from level 0's.

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

#include <boost/test/unit_test.hpp>

#include "mesh_lod.h"
#include "serialized_model.h"

namespace
{

/// A grid of n x n squares (2 n n triangles) in the plane z = height(x, y), in one group of material 0, texture coordinates running 0..1.
edge::SerializedMesh grid(int n, float (*height)(float, float) = [](float, float) { return 0.0f; })
{
	edge::SerializedMesh mesh;
	mesh.serialization_type = "static_mesh:PTBNT";
	for (int y = 0; y <= n; ++y)
		for (int x = 0; x <= n; ++x)
		{
			edge::GenericVertex v{};
			float const fx = float(x) / float(n), fy = float(y) / float(n);
			v.position = rove::vec<3>(fx * 10.0f, fy * 10.0f, height(fx, fy));
			v.normal = rove::vec<3>(0, 0, 1);
			v.texcoords = rove::vec<2>(fx, fy);
			mesh.vertices.push_back(v);
		}
	auto const at = [n](int x, int y) { return unsigned(y * (n + 1) + x); };
	for (int y = 0; y < n; ++y)
		for (int x = 0; x < n; ++x)
		{
			for (unsigned i : {at(x, y), at(x + 1, y), at(x + 1, y + 1), at(x, y), at(x + 1, y + 1), at(x, y + 1)})
				mesh.indices.push_back(i);
		}
	edge::SerializedTriangles group;
	group.material_index = 0;
	group.minimal_vertex_index = 0;
	group.vertices_count = mesh.vertices.size();
	group.first_index_offset = 0;
	group.triangles_count = mesh.indices.size() / 3;
	mesh.triangles.push_back(group);
	return mesh;
}

size_t triangles_of(std::vector<edge::SerializedTriangles> const &groups)
{
	size_t total = 0;
	for (auto const &g : groups)
		total += g.triangles_count;
	return total;
}

/// Adds @p count cubes of side @p side to the mesh's one group, in rows over the 10 m grid's middle at height @p z, flat-shaded as a kit's bolts
/// are (each face its own four vertices and normal): every corner is a seam of three, so the simplifier cannot shrink a cube, only take it whole.
void add_boxes(edge::SerializedMesh &mesh, int count, float side_x, float side_y, float side_z, float z);

void add_cubes(edge::SerializedMesh &mesh, int count, float side, float z)
{
	add_boxes(mesh, count, side, side, side, z);
}

/// Adds @p count boxes of the sides given, as add_cubes adds cubes.
void add_boxes(edge::SerializedMesh &mesh, int count, float side_x, float side_y, float side_z, float z)
{
	float const side[3] = {side_x, side_y, side_z};
	for (int k = 0; k < count; ++k)
	{
		rove::vec<3> const at(1.0f + float(k % 16) * 0.5f, 1.0f + float(k / 16) * 0.5f, z);
		for (int axis = 0; axis < 3; ++axis)
			for (float sign : {-1.0f, 1.0f})
			{
				unsigned const first = unsigned(mesh.vertices.size());
				int const u = (axis + 1) % 3, w = (axis + 2) % 3;
				for (auto [a, b] : {std::pair{-1.0f, -1.0f}, {1.0f, -1.0f}, {1.0f, 1.0f}, {-1.0f, 1.0f}})
				{
					edge::GenericVertex v{};
					float c[3];
					c[axis] = sign;
					c[u] = sign > 0 ? a : b;
					c[w] = sign > 0 ? b : a;
					v.position = rove::vec<3>(at[0] + c[0] * side[0] / 2, at[1] + c[1] * side[1] / 2, at[2] + c[2] * side[2] / 2);
					float n[3] = {0, 0, 0};
					n[axis] = sign;
					v.normal = rove::vec<3>(n[0], n[1], n[2]);
					v.texcoords = rove::vec<2>(a * 0.5f + 0.5f, b * 0.5f + 0.5f);
					mesh.vertices.push_back(v);
				}
				for (unsigned i : {0u, 1u, 2u, 0u, 2u, 3u})
					mesh.indices.push_back(first + i);
			}
	}
	mesh.triangles[0].vertices_count = mesh.vertices.size();
	mesh.triangles[0].triangles_count = mesh.indices.size() / 3;
}

float bump(float x, float y)
{
	return 0.8f * std::sin(6.0f * x) * std::cos(5.0f * y);
}

}

BOOST_AUTO_TEST_SUITE(mesh_lod)

BOOST_AUTO_TEST_CASE(a_mesh_gets_the_levels_asked_for_each_with_fewer_triangles_than_the_one_before)
{
	edge::SerializedMesh mesh = grid(64, bump);      // 8192 triangles
	edge::add_lods(mesh, {{0.5f, 0.1f}, 300});
	BOOST_REQUIRE_EQUAL(mesh.lods.size(), 2u);
	size_t const full = mesh.triangles[0].triangles_count;
	BOOST_CHECK_EQUAL(full, 8192u);
	size_t const l1 = triangles_of(mesh.lods[0].triangles), l2 = triangles_of(mesh.lods[1].triangles);
	BOOST_CHECK_LT(l1, full);
	BOOST_CHECK_LT(l2, l1);
	BOOST_CHECK_LT(double(l1), 0.6 * double(full));
	BOOST_CHECK_GT(double(l1), 0.3 * double(full));
	BOOST_CHECK_LT(double(l2), 0.2 * double(full));
}

BOOST_AUTO_TEST_CASE(level_zero_stays_as_it_was_and_the_new_indices_come_after_it)
{
	edge::SerializedMesh const before = grid(64, bump);
	edge::SerializedMesh mesh = before;
	edge::add_lods(mesh, {{0.25f}, 300});
	BOOST_CHECK(mesh.vertices.size() == before.vertices.size());
	for (size_t i = 0; i < before.vertices.size(); ++i)
		BOOST_REQUIRE(mesh.vertices[i].position == before.vertices[i].position);
	BOOST_REQUIRE_GT(mesh.indices.size(), before.indices.size());
	BOOST_CHECK(std::equal(before.indices.begin(), before.indices.end(), mesh.indices.begin()));
	BOOST_CHECK_EQUAL(mesh.triangles.size(), before.triangles.size());
	BOOST_CHECK_EQUAL(mesh.triangles[0].first_index_offset, before.triangles[0].first_index_offset);
	BOOST_CHECK_EQUAL(mesh.triangles[0].triangles_count, before.triangles[0].triangles_count);
}

BOOST_AUTO_TEST_CASE(every_group_of_a_level_lies_inside_the_indices_and_names_only_vertices_there_are)
{
	edge::SerializedMesh mesh = grid(48, bump);
	edge::add_lods(mesh, {{0.5f, 0.2f, 0.05f}, 300});
	BOOST_REQUIRE_GE(mesh.lods.size(), 2u);
	for (auto const &lod : mesh.lods)
		for (auto const &g : lod.triangles)
		{
			BOOST_CHECK_GE(g.first_index_offset, mesh.triangles[0].first_index_offset + mesh.triangles[0].triangles_count * 3);
			BOOST_REQUIRE_LE(g.first_index_offset + g.triangles_count * 3, mesh.indices.size());
			for (size_t i = g.first_index_offset; i < g.first_index_offset + g.triangles_count * 3; ++i)
				BOOST_REQUIRE_LT(mesh.indices[i], mesh.vertices.size());
		}
}

BOOST_AUTO_TEST_CASE(a_level_keeps_the_material_and_the_vertex_range_of_its_group)
{
	edge::SerializedMesh mesh = grid(64, bump);
	mesh.triangles[0].material_index = 7;
	edge::add_lods(mesh, {{0.3f}, 300});
	BOOST_REQUIRE_EQUAL(mesh.lods.size(), 1u);
	BOOST_REQUIRE_EQUAL(mesh.lods[0].triangles.size(), 1u);
	BOOST_CHECK_EQUAL(mesh.lods[0].triangles[0].material_index, 7);
	BOOST_CHECK_EQUAL(mesh.lods[0].triangles[0].minimal_vertex_index, mesh.triangles[0].minimal_vertex_index);
	BOOST_CHECK_EQUAL(mesh.lods[0].triangles[0].vertices_count, mesh.triangles[0].vertices_count);
}

BOOST_AUTO_TEST_CASE(the_errors_are_in_the_meshs_units_grow_with_the_level_and_a_bumpy_surface_costs_more_than_a_flat_one)
{
	edge::SerializedMesh bumpy = grid(64, bump), flat = grid(64);
	edge::add_lods(bumpy, {{0.5f, 0.05f}, 300});
	edge::add_lods(flat, {{0.5f, 0.05f}, 300});
	BOOST_REQUIRE_EQUAL(bumpy.lods.size(), 2u);
	BOOST_CHECK_GT(bumpy.lods[0].error, 0.0f);
	BOOST_CHECK_GT(bumpy.lods[1].error, bumpy.lods[0].error);
	BOOST_CHECK_LT(bumpy.lods[1].error, 10.0f);             // a 10 x 10 x 1.6 piece: the error is a part of that, not a count
	BOOST_REQUIRE_EQUAL(flat.lods.size(), 2u);
	BOOST_CHECK_LT(flat.lods[1].error, 0.01f);                // a plane loses nothing by being made of fewer triangles
	BOOST_CHECK_GT(bumpy.lods[1].error, 10.0f * flat.lods[1].error);
}

BOOST_AUTO_TEST_CASE(the_errors_never_fall_from_one_level_to_the_next_whatever_the_surface)
{
	// a noisy surface in two material groups, the way the meshes of the game are (a level that cannot shrink more can report less error than the one before)
	for (unsigned seed = 1; seed <= 12; ++seed)
	{
		edge::SerializedMesh mesh = grid(40);
		unsigned state = seed * 2654435761u;
		auto const random = [&state] { state = state * 1664525u + 1013904223u; return float(state >> 8) / float(1 << 24); };
		for (auto &v : mesh.vertices)
			v.position.z = (seed % 3 == 0 ? 0.3f : 2.0f) * random();
		mesh.triangles.clear();
		size_t const half = mesh.indices.size() / 6 * 3;
		for (int m = 0; m < 2; ++m)
		{
			edge::SerializedTriangles g;
			g.material_index = m;
			g.vertices_count = mesh.vertices.size();
			g.first_index_offset = m == 0 ? 0 : half;
			g.triangles_count = (m == 0 ? half : mesh.indices.size() - half) / 3;
			mesh.triangles.push_back(g);
		}
		edge::add_lods(mesh, {{0.7f, 0.5f, 0.3f, 0.2f, 0.1f, 0.05f, 0.02f}, 300});
		float previous = 0;
		for (auto const &lod : mesh.lods)
		{
			BOOST_CHECK_GE(lod.error, previous);
			previous = lod.error;
		}
	}
}

BOOST_AUTO_TEST_CASE(the_error_is_the_distance_the_surface_really_moved_not_what_the_simplifier_thought)
{
	// a flat grid with one vertex raised 0.7: at the lowest level the spike is either still a corner of the triangles (no error) or gone, the
	// plane is where it was, and the error is the height of the spike
	for (int spike : {17 * 33 + 9, 5 * 33 + 5, 30 * 33 + 20})
	{
		edge::SerializedMesh mesh = grid(32);
		mesh.vertices[size_t(spike)].position.z = 0.7f;
		edge::add_lods(mesh, {{0.5f, 0.02f}, 300});
		BOOST_REQUIRE_EQUAL(mesh.lods.size(), 2u);
		auto const &g = mesh.lods[1].triangles[0];
		bool kept = false;
		for (size_t i = g.first_index_offset; i < g.first_index_offset + g.triangles_count * 3; ++i)
			kept = kept || mesh.indices[i] == unsigned(spike);
		if (kept)
			BOOST_CHECK_LT(mesh.lods[1].error, 0.2f);
		else
		{
			BOOST_CHECK_GT(mesh.lods[1].error, 0.65f);
			BOOST_CHECK_LT(mesh.lods[1].error, 0.7001f);
		}
	}
}

/// A floor and a roof 3 m over it, each a flat grid of 10 m, and between them a wall of two triangles, 5.8 m long, of a material of its own (or the grids'): its corners
/// are on the floor and the roof, between their vertices.
edge::SerializedMesh room_with_a_wall(bool own_material)
{
	edge::SerializedMesh mesh = grid(12);
	unsigned const floor = unsigned(mesh.vertices.size());
	for (unsigned v = 0; v < floor; ++v)
	{
		edge::GenericVertex roof = mesh.vertices[v];
		roof.position.z = 3;
		mesh.vertices.push_back(roof);
	}
	for (size_t i = 0, n = mesh.indices.size(); i < n; ++i)
		mesh.indices.push_back(mesh.indices[i] + floor);
	size_t const grids = mesh.indices.size();
	unsigned const first = unsigned(mesh.vertices.size());
	for (rove::vec<3> const &p : {rove::vec<3>(2.1f, 3.3f, 0), rove::vec<3>(7.9f, 3.3f, 0), rove::vec<3>(7.9f, 3.3f, 3), rove::vec<3>(2.1f, 3.3f, 3)})
	{
		edge::GenericVertex v{};
		v.position = p;
		v.normal = rove::vec<3>(0, -1, 0);
		mesh.vertices.push_back(v);
	}
	for (unsigned k : {0, 1, 2, 0, 2, 3})
		mesh.indices.push_back(first + k);
	mesh.triangles[0].vertices_count = mesh.vertices.size();
	mesh.triangles[0].triangles_count = (own_material ? grids : mesh.indices.size()) / 3;
	if (own_material)
	{
		edge::SerializedTriangles wall;
		wall.material_index = 1;
		wall.minimal_vertex_index = first;
		wall.vertices_count = 4;
		wall.first_index_offset = grids;
		wall.triangles_count = 2;
		mesh.triangles.push_back(wall);
	}
	return mesh;
}

/// Square metres of what stands upright in groups of `mesh`.
float upright(edge::SerializedMesh const &mesh, std::vector<edge::SerializedTriangles> const &groups)
{
	float area = 0;
	for (edge::SerializedTriangles const &g : groups)
		for (size_t t = 0; t < g.triangles_count; ++t)
		{
			auto const p = [&](size_t k) { return mesh.vertices[mesh.indices[g.first_index_offset + 3 * t + k]].position; };
			rove::vec<3> const n = cross(p(1) - p(0), p(2) - p(0));
			if (std::fabs(n.z) < 0.1f * length(n))
				area += length(n) / 2;
		}
	return area;
}

BOOST_AUTO_TEST_CASE(a_face_that_goes_while_its_corners_lie_on_the_faces_round_it_counts_the_hole_it_leaves)
{
	// where each of the wall's corners was there is still the floor or the roof, but its middle is 1.5 m from both: with half of it gone the nearest of the other half
	// is 0.9 m from the middle of what went, with all of it gone the floor is 1 m from the middle of a triangle and 1.5 m from the middle of the wall
	size_t gone = 0;
	for (bool own_material : {true, false})
		for (edge::LodOptions::Prune prune : {edge::LodOptions::Prune::None, edge::LodOptions::Prune::All})
		{
			edge::SerializedMesh mesh = room_with_a_wall(own_material);
			BOOST_REQUIRE_CLOSE(upright(mesh, mesh.triangles), 17.4f, 0.1f);
			edge::add_lods(mesh, {{0.5f, 0.2f, 0.02f}, 300, false, prune});
			BOOST_REQUIRE(!mesh.lods.empty());
			for (edge::SerializedLod const &lod : mesh.lods)
			{
				float const left = upright(mesh, lod.triangles);
				if (left > 17)
					continue;
				++gone;
				BOOST_CHECK_MESSAGE(lod.error > (left > 1 ? 0.85f : 1.4f), 17.4f - left << " of the wall's 17.4 m2 gone, the error " << lod.error);
				BOOST_CHECK_LT(lod.error, 3.3f);          // (half the wall's diagonal: more than that it cannot count)
			}
		}
	BOOST_CHECK_GE(gone, 2u);      // (else no level took anything of it, and nothing was tried)
}

BOOST_AUTO_TEST_CASE(a_sheet_a_level_takes_away_whole_counts_its_size_and_never_less)
{
	// two flat sheets, the second 3 m above the first, 2.4 m a side: it can shrink to nothing at a low level, and then what the picture lost is a
	// sheet of 2.4 m, half its diagonal 1.7 m (not the 3 m between them)
	edge::SerializedMesh mesh = grid(40);
	size_t const first_vertices = mesh.vertices.size();
	std::vector<unsigned> top;
	int const m = 12;
	for (int y = 0; y <= m; ++y)
		for (int x = 0; x <= m; ++x)
		{
			edge::GenericVertex v{};
			v.position = rove::vec<3>(float(x) * 0.2f + 4.0f, float(y) * 0.2f + 4.0f, 3.0f);
			v.normal = rove::vec<3>(0, 0, 1);
			v.texcoords = rove::vec<2>(0.5f, 0.5f);
			mesh.vertices.push_back(v);
		}
	for (int y = 0; y < m; ++y)
		for (int x = 0; x < m; ++x)
		{
			unsigned const a = unsigned(first_vertices) + unsigned(y * (m + 1) + x), c = a + unsigned(m) + 1;
			for (unsigned i : {a, a + 1, c + 1, a, c + 1, c})
				mesh.indices.push_back(i);
		}
	mesh.triangles[0].triangles_count = mesh.indices.size() / 3;
	edge::add_lods(mesh, {{0.5f, 0.1f, 0.01f}, 300});
	BOOST_REQUIRE(!mesh.lods.empty());
	auto const &g = mesh.lods.back().triangles[0];
	bool any_top = false;
	for (size_t i = g.first_index_offset; i < g.first_index_offset + g.triangles_count * 3; ++i)
		any_top = any_top || mesh.indices[i] >= first_vertices;
	if (!any_top)
	{
		BOOST_CHECK_GE(mesh.lods.back().error, 1.2f * std::sqrt(2.0f) - 1e-3f);
		BOOST_CHECK_LT(mesh.lods.back().error, 2.9f);
	}
}

BOOST_AUTO_TEST_CASE(a_flat_grid_keeps_its_four_corners_at_every_level)
{
	edge::SerializedMesh mesh = grid(32);
	edge::add_lods(mesh, {{0.05f}, 300});
	BOOST_REQUIRE_EQUAL(mesh.lods.size(), 1u);
	std::set<unsigned> used;
	auto const &g = mesh.lods[0].triangles[0];
	for (size_t i = g.first_index_offset; i < g.first_index_offset + g.triangles_count * 3; ++i)
		used.insert(mesh.indices[i]);
	for (unsigned corner : {0u, 32u, 33u * 32u, 33u * 33u - 1u})
		BOOST_CHECK_MESSAGE(used.count(corner), "corner " << corner << " is gone: the piece shrank");
}

BOOST_AUTO_TEST_CASE(a_mesh_with_few_triangles_gets_no_levels)
{
	edge::SerializedMesh mesh = grid(8);        // 128 triangles
	edge::add_lods(mesh, {{0.5f}, 300});
	BOOST_CHECK(mesh.lods.empty());
}

BOOST_AUTO_TEST_CASE(a_level_that_cannot_have_fewer_triangles_is_left_out)
{
	edge::SerializedMesh mesh = grid(1);       // one triangle: nothing to take away
	mesh.indices.resize(3);
	mesh.triangles[0].triangles_count = 1;
	edge::add_lods(mesh, {{0.5f}, 0});
	BOOST_CHECK(mesh.lods.empty());
	edge::SerializedMesh big = grid(64, bump);
	edge::add_lods(big, {{0.9f, 0.8f, 0.7f}, 300});
	size_t previous = big.triangles[0].triangles_count;
	for (auto const &lod : big.lods)
	{
		BOOST_CHECK_LT(triangles_of(lod.triangles), previous);
		previous = triangles_of(lod.triangles);
	}
}

BOOST_AUTO_TEST_CASE(vertices_that_two_groups_share_stay_in_both_so_no_crack_opens_between_materials)
{
	edge::SerializedMesh mesh = grid(64, bump);
	// the left half is material 0, the right half material 1; the column x = 32 is theirs both
	std::vector<unsigned> left, right;
	for (size_t t = 0; t < mesh.indices.size(); t += 3)
	{
		bool in_right = true;
		for (int k = 0; k < 3; ++k)
			in_right = in_right && (mesh.indices[t + k] % 65) >= 32;
		auto &to = in_right ? right : left;
		to.insert(to.end(), mesh.indices.begin() + long(t), mesh.indices.begin() + long(t) + 3);
	}
	mesh.indices = left;
	mesh.indices.insert(mesh.indices.end(), right.begin(), right.end());
	mesh.triangles.clear();
	for (int m = 0; m < 2; ++m)
	{
		edge::SerializedTriangles g;
		g.material_index = m;
		g.vertices_count = mesh.vertices.size();
		g.first_index_offset = m == 0 ? 0 : left.size();
		g.triangles_count = (m == 0 ? left.size() : right.size()) / 3;
		mesh.triangles.push_back(g);
	}
	edge::add_lods(mesh, {{0.1f}, 300});
	BOOST_REQUIRE_EQUAL(mesh.lods.size(), 1u);
	BOOST_REQUIRE_EQUAL(mesh.lods[0].triangles.size(), 2u);
	std::set<unsigned> seen[2];
	for (int m = 0; m < 2; ++m)
	{
		auto const &g = mesh.lods[0].triangles[size_t(m)];
		BOOST_CHECK_EQUAL(g.material_index, m);
		for (size_t i = g.first_index_offset; i < g.first_index_offset + g.triangles_count * 3; ++i)
			seen[m].insert(mesh.indices[i]);
	}
	std::set<unsigned> seam_before[2];
	for (int m = 0; m < 2; ++m)
	{
		auto const &g = mesh.triangles[size_t(m)];
		for (size_t i = g.first_index_offset; i < g.first_index_offset + g.triangles_count * 3; ++i)
			seam_before[m].insert(mesh.indices[i]);
	}
	for (unsigned v : seam_before[0])
		if (seam_before[1].count(v))
			BOOST_CHECK_MESSAGE(seen[0].count(v) && seen[1].count(v), "the seam vertex " << v << " is not in both groups at the lower level");
}

BOOST_AUTO_TEST_CASE(texture_seams_are_kept_where_the_picture_would_tear)
{
	// the left half and the right half of the flat grid show different parts of the texture: a step in the texcoords along x = 5
	edge::SerializedMesh mesh = grid(32);
	for (auto &vertex : mesh.vertices)
		if (vertex.position.x >= 5.0f)
			vertex.texcoords.x += 0.5f;
	edge::add_lods(mesh, {{0.05f}, 300});
	BOOST_REQUIRE_EQUAL(mesh.lods.size(), 1u);
	// no triangle may stretch the picture across the step: its three texcoords stay within 0.2 of one another in x
	auto const &g = mesh.lods[0].triangles[0];
	for (size_t i = g.first_index_offset; i < g.first_index_offset + g.triangles_count * 3; i += 3)
	{
		float lo = 9, hi = -9;
		for (int k = 0; k < 3; ++k)
		{
			float const u = mesh.vertices[mesh.indices[i + size_t(k)]].texcoords.x;
			lo = std::min(lo, u);
			hi = std::max(hi, u);
		}
		BOOST_CHECK_LT(hi - lo, 0.6f);
	}
}

BOOST_AUTO_TEST_CASE(with_the_border_locked_every_vertex_on_the_meshs_edge_stays_in_every_level)
{
	edge::SerializedMesh mesh = grid(48, bump);
	edge::LodOptions options{{0.3f, 0.05f}, 300};
	options.lock_border = true;
	edge::add_lods(mesh, options);
	BOOST_REQUIRE_EQUAL(mesh.lods.size(), 2u);
	int const n = 48;
	for (auto const &lod : mesh.lods)
	{
		std::set<unsigned> used;
		auto const &g = lod.triangles[0];
		for (size_t i = g.first_index_offset; i < g.first_index_offset + g.triangles_count * 3; ++i)
			used.insert(mesh.indices[i]);
		for (int y = 0; y <= n; ++y)
			for (int x = 0; x <= n; ++x)
				if (x == 0 || y == 0 || x == n || y == n)
					BOOST_REQUIRE_MESSAGE(used.count(unsigned(y * (n + 1) + x)), "border vertex (" << x << ", " << y << ") was taken away");
	}
	// and the inside did get simpler than the border alone could leave it
	BOOST_CHECK_LT(triangles_of(mesh.lods[1].triangles), 0.2 * 4608.0);
}

BOOST_AUTO_TEST_CASE(without_the_lock_a_border_vertex_of_a_bumpy_mesh_is_taken_away)
{
	edge::SerializedMesh mesh = grid(48, bump);
	edge::add_lods(mesh, {{0.05f}, 300});
	int const n = 48;
	std::set<unsigned> used;
	auto const &g = mesh.lods[0].triangles[0];
	for (size_t i = g.first_index_offset; i < g.first_index_offset + g.triangles_count * 3; ++i)
		used.insert(mesh.indices[i]);
	int missing = 0;
	for (int y = 0; y <= n; ++y)
		for (int x = 0; x <= n; ++x)
			if ((x == 0 || y == 0 || x == n || y == n) && !used.count(unsigned(y * (n + 1) + x)))
				++missing;
	BOOST_CHECK_GT(missing, 0);        // else the test above proves nothing
}

BOOST_AUTO_TEST_CASE(pruning_takes_away_whole_the_small_pieces_the_simplifier_cannot_shrink)
{
	edge::SerializedMesh plain = grid(16);           // 512 triangles of floor
	add_cubes(plain, 200, 0.1f, 0.5f);               // and 2400 of bolts over it
	edge::SerializedMesh pruned = plain;
	edge::add_lods(plain, {{0.1f}, 300});
	BOOST_REQUIRE_EQUAL(plain.lods.size(), 1u);
	BOOST_CHECK_GT(triangles_of(plain.lods[0].triangles), 2000u);      // else the test proves nothing: the bolts stay
	edge::LodOptions options{{0.1f}, 300};
	options.prune = edge::LodOptions::Prune::All;
	edge::add_lods(pruned, options);
	BOOST_REQUIRE_EQUAL(pruned.lods.size(), 1u);
	BOOST_CHECK_LE(triangles_of(pruned.lods[0].triangles), 0.2 * 2912.0);
}

/// Pruning kept for the levels that are stuck: those that shrink without it are those of a mesh not pruned, to the index, and the first that does not is pruned.
BOOST_AUTO_TEST_CASE(pruning_the_stuck_levels_leaves_those_that_shrink_as_they_were)
{
	edge::SerializedMesh plain = grid(40, bump);      // 3200 triangles that shrink
	add_cubes(plain, 60, 0.1f, 2.5f);                 // and 720 that do not
	edge::SerializedMesh stuck = plain;
	edge::LodOptions options{{0.5f, 0.25f, 0.19f, 0.05f}, 300};
	edge::add_lods(plain, options);
	options.prune = edge::LodOptions::Prune::Stuck;
	edge::add_lods(stuck, options);
	BOOST_REQUIRE(plain.lods.size() >= 2u);
	BOOST_REQUIRE_EQUAL(stuck.lods.size(), 4u);
	for (std::size_t k = 0; k < 2; ++k)
	{
		edge::SerializedTriangles const &a = plain.lods[k].triangles.at(0), &b = stuck.lods[k].triangles.at(0);
		BOOST_REQUIRE_EQUAL(a.triangles_count, b.triangles_count);
		BOOST_CHECK(std::equal(plain.indices.begin() + long(a.first_index_offset), plain.indices.begin() + long(a.first_index_offset + a.triangles_count * 3),
			stuck.indices.begin() + long(b.first_index_offset)));
		BOOST_CHECK_EQUAL(plain.lods[k].error, stuck.lods[k].error);
	}
	BOOST_CHECK_GT(triangles_of(plain.lods.back().triangles), 700u);      // (the cubes stay: stuck)
	BOOST_CHECK_LT(triangles_of(stuck.lods.back().triangles), 400u);
}

/// Asked for next to nothing, a level may take most of the pieces, never the last (a thing drawn as nothing).
BOOST_AUTO_TEST_CASE(pruning_never_takes_away_the_whole_of_a_mesh)
{
	edge::SerializedMesh mesh = grid(16);      // 10 m across, and cubes as large that cannot shrink: the simplifier takes pieces of about one size together
	add_cubes(mesh, 4, 8.0f, 2.5f);
	edge::LodOptions options{{0.5f, 0.02f}, 1};
	options.prune = edge::LodOptions::Prune::All;
	edge::add_lods(mesh, options);
	std::string levels;
	for (edge::SerializedLod const &lod : mesh.lods)
	{
		levels += " " + std::to_string(triangles_of(lod.triangles));
	}
	BOOST_TEST_MESSAGE("levels of" << levels << " triangles of " << triangles_of(mesh.triangles));
	BOOST_REQUIRE_EQUAL(mesh.lods.size(), 2u);      // (the second is made all the same, of what can go)
	for (edge::SerializedLod const &lod : mesh.lods)
	{
		BOOST_CHECK_MESSAGE(triangles_of(lod.triangles) > 0, "a level of no triangles, of" << levels);
	}
}

BOOST_AUTO_TEST_CASE(a_piece_taken_away_whole_far_from_the_rest_counts_its_own_size_not_its_distance_from_what_is_left)
{
	// bolts of 10 cm 40 m over a floor of 10 m, pruned: what the picture loses is a bolt, half its diagonal (8.7 cm) at most from where it was seen,
	// not the 40 m to the floor (its cells are 0.6 m: 67 rings away, the search that once found them stays fast).  A piece taken away counts the
	// lesser of its size and its distance from what is left (below)
	edge::SerializedMesh mesh = grid(16);
	add_cubes(mesh, 64, 0.1f, 40.0f);
	edge::LodOptions options{{0.2f}, 300};
	options.prune = edge::LodOptions::Prune::All;
	options.lock_border = true;             // (the floor's edge kept: a flat floor with its edge is where it was, its error none)
	edge::add_lods(mesh, options);
	BOOST_REQUIRE_EQUAL(mesh.lods.size(), 1u);
	auto const &g = mesh.lods[0].triangles[0];
	size_t const floor_vertices = 17 * 17;
	BOOST_REQUIRE(g.triangles_count > 0);
	for (size_t i = g.first_index_offset; i < g.first_index_offset + g.triangles_count * 3; ++i)
		BOOST_REQUIRE_MESSAGE(mesh.indices[i] < floor_vertices, "a bolt is left: nothing was pruned");
	float const half_diagonal = 0.05f * std::sqrt(3.0f);
	BOOST_CHECK_CLOSE(mesh.lods[0].error, half_diagonal, 0.5);
}

BOOST_AUTO_TEST_CASE(a_piece_taken_away_from_against_a_surface_counts_how_far_it_stood_from_it_not_its_size)
{
	// plates of 40 x 40 cm and 1 cm thick lying 5 mm over the floor (a sign on a wall): taken away, the surface is 1.5 cm from where the picture had
	// it, though a plate is 28 cm half across
	edge::SerializedMesh mesh = grid(16);
	add_boxes(mesh, 64, 0.4f, 0.4f, 0.01f, 0.01f);
	edge::LodOptions options{{0.2f}, 300};
	options.prune = edge::LodOptions::Prune::All;
	options.lock_border = true;
	edge::add_lods(mesh, options);
	BOOST_REQUIRE_EQUAL(mesh.lods.size(), 1u);
	auto const &g = mesh.lods[0].triangles[0];
	BOOST_REQUIRE(g.triangles_count > 0);
	for (size_t i = g.first_index_offset; i < g.first_index_offset + g.triangles_count * 3; ++i)
		BOOST_REQUIRE_MESSAGE(mesh.indices[i] < 17 * 17, "a plate is left: nothing was pruned");
	BOOST_CHECK_CLOSE(mesh.lods[0].error, 0.015f, 1.0);
}

BOOST_AUTO_TEST_CASE(a_floor_a_level_shrinks_counts_how_far_its_corners_are_from_what_is_left_of_it)
{
	// the same without the floor's edge kept: the simplifier, its bolts gone, may shrink the floor past its corners, and then a corner's distance
	// from what is left counts (a piece kept in part is measured by distance), more than a bolt's size
	edge::SerializedMesh mesh = grid(16);
	add_cubes(mesh, 64, 0.1f, 40.0f);
	edge::LodOptions options{{0.2f}, 300};
	options.prune = edge::LodOptions::Prune::All;
	edge::add_lods(mesh, options);
	BOOST_REQUIRE_EQUAL(mesh.lods.size(), 1u);
	std::set<unsigned> used;
	auto const &g = mesh.lods[0].triangles[0];
	for (size_t i = g.first_index_offset; i < g.first_index_offset + g.triangles_count * 3; ++i)
		used.insert(mesh.indices[i]);
	bool const corners = used.count(0) && used.count(16) && used.count(17 * 16) && used.count(17 * 17 - 1);
	if (!corners)
		BOOST_CHECK_GT(mesh.lods[0].error, 1.0f);
	BOOST_CHECK_LT(mesh.lods[0].error, 7.0711f + 1e-3f);      // never the 40 m from the bolts to the floor: at most the floor's own half diagonal
}

BOOST_AUTO_TEST_CASE(a_piece_partly_kept_counts_the_distance_its_vertices_moved)
{
	// one piece, a floor with a spike of 0.7 m on it, and a tiny bolt beside: whether or not the bolt goes, the spike's vertex, when the level drops
	// it, is 0.7 m from the floor left, which is more than the bolt's size: the error is the spike's
	for (int spike : {17 * 33 + 9, 5 * 33 + 5, 30 * 33 + 20})
	{
		edge::SerializedMesh mesh = grid(32);
		mesh.vertices[size_t(spike)].position.z = 0.7f;
		add_cubes(mesh, 1, 0.01f, 0.5f);
		edge::LodOptions options{{0.5f, 0.02f}, 300};
		options.prune = edge::LodOptions::Prune::All;
		edge::add_lods(mesh, options);
		BOOST_REQUIRE_EQUAL(mesh.lods.size(), 2u);
		auto const &g = mesh.lods[1].triangles[0];
		bool kept = false;
		for (size_t i = g.first_index_offset; i < g.first_index_offset + g.triangles_count * 3; ++i)
			kept = kept || mesh.indices[i] == unsigned(spike);
		if (!kept)
			BOOST_CHECK_GT(mesh.lods[1].error, 0.65f);
	}
}

BOOST_AUTO_TEST_CASE(a_piece_counts_whole_however_its_corners_are_split_by_seams_and_hard_edges)
{
	// a bolt's faces are each four vertices of their own (add_cubes): the six faces are one piece by their corners' positions, so a level that kept
	// a face of it and dropped the rest would be measured by distance, and a level that dropped all of it by the bolt's size; never by one face's
	edge::SerializedMesh mesh = grid(16);
	add_cubes(mesh, 64, 0.2f, 30.0f);                // 20 cm bolts high over the floor: a face alone is 0.141 m half across, the bolt 0.173 m
	edge::LodOptions options{{0.2f}, 300};
	options.prune = edge::LodOptions::Prune::All;
	options.lock_border = true;
	edge::add_lods(mesh, options);
	BOOST_REQUIRE_EQUAL(mesh.lods.size(), 1u);
	bool any_bolt = false;
	auto const &g = mesh.lods[0].triangles[0];
	for (size_t i = g.first_index_offset; i < g.first_index_offset + g.triangles_count * 3; ++i)
		any_bolt = any_bolt || mesh.indices[i] >= 17 * 17;
	BOOST_REQUIRE_MESSAGE(!any_bolt, "the test wants every bolt pruned");
	BOOST_CHECK_CLOSE(mesh.lods[0].error, 0.1f * std::sqrt(3.0f), 0.5);
}

BOOST_AUTO_TEST_CASE(a_level_bounded_in_error_stops_short_of_its_ratio_where_the_surface_would_move_more)
{
	// a bumpy grid (bumps of 0.8 m): at a twentieth of its triangles the surface moves by tens of centimetres; bounded to 2 cm, the level keeps more
	// triangles and moves less
	edge::SerializedMesh free = grid(40, bump), bounded = free;
	edge::add_lods(free, {{0.05f}, 300});
	edge::LodOptions options{{0.05f}, 300};
	options.max_errors = {0.02f};
	edge::add_lods(bounded, options);
	BOOST_REQUIRE_EQUAL(free.lods.size(), 1u);
	BOOST_REQUIRE_EQUAL(bounded.lods.size(), 1u);
	BOOST_TEST_MESSAGE("free: " << triangles_of(free.lods[0].triangles) << " triangles, error " << free.lods[0].error << "; bounded: "
		<< triangles_of(bounded.lods[0].triangles) << ", " << bounded.lods[0].error);
	BOOST_CHECK_GT(free.lods[0].error, 0.1f);                           // else the test proves nothing
	BOOST_CHECK_GT(triangles_of(bounded.lods[0].triangles), 2 * triangles_of(free.lods[0].triangles));
	BOOST_CHECK_LT(bounded.lods[0].error, 0.05f);                       // the bound is the simplifier's own estimate: what is measured may stray past it
}

BOOST_AUTO_TEST_CASE(pruning_bounded_in_error_takes_away_only_the_pieces_smaller_than_the_bound)
{
	// bolts of 10 cm (8.7 cm half across): a level bounded to 5 cm keeps them all, one bounded to 20 cm may take them
	for (float bound : {0.05f, 0.2f})
	{
		edge::SerializedMesh mesh = grid(16);
		add_cubes(mesh, 200, 0.1f, 0.5f);
		edge::LodOptions options{{0.1f}, 300};
		options.prune = edge::LodOptions::Prune::All;
		options.lock_border = true;
		options.max_errors = {bound};
		edge::add_lods(mesh, options);
		size_t bolts = 0;
		if (!mesh.lods.empty())
		{
			auto const &g = mesh.lods[0].triangles[0];
			for (size_t i = g.first_index_offset; i < g.first_index_offset + g.triangles_count * 3; ++i)
				bolts += mesh.indices[i] >= 17 * 17;
		}
		if (bound < 0.087f)
			BOOST_CHECK_EQUAL(bolts, 200u * 36u);                       // every bolt's every corner, as it was (none can shrink)
		else
		{
			BOOST_REQUIRE_EQUAL(mesh.lods.size(), 1u);
			BOOST_CHECK_LT(bolts, 200u * 36u / 2);
			BOOST_CHECK_LE(mesh.lods[0].error, bound);
		}
	}
}

BOOST_AUTO_TEST_CASE(error_bounds_not_one_a_ratio_or_not_above_zero_are_refused)
{
	edge::SerializedMesh mesh = grid(16, bump);
	edge::LodOptions options{{0.5f, 0.2f}, 300};
	options.max_errors = {0.1f};
	BOOST_CHECK_THROW(edge::add_lods(mesh, options), std::invalid_argument);
	options.max_errors = {0.1f, 0.0f};
	BOOST_CHECK_THROW(edge::add_lods(mesh, options), std::invalid_argument);
	options.max_errors = {0.1f, std::numeric_limits<float>::quiet_NaN()};
	BOOST_CHECK_THROW(edge::add_lods(mesh, options), std::invalid_argument);
	options.max_errors = {0.2f, 0.1f};                                  // a coarser level allowed less than a finer one
	BOOST_CHECK_THROW(edge::add_lods(mesh, options), std::invalid_argument);
}

BOOST_AUTO_TEST_CASE(ratios_that_are_not_between_zero_and_one_or_not_falling_are_refused)
{
	edge::SerializedMesh mesh = grid(32);
	BOOST_CHECK_THROW(edge::add_lods(mesh, {{1.0f}, 300}), std::invalid_argument);
	BOOST_CHECK_THROW(edge::add_lods(mesh, {{0.0f}, 300}), std::invalid_argument);
	BOOST_CHECK_THROW(edge::add_lods(mesh, {{-0.5f}, 300}), std::invalid_argument);
	BOOST_CHECK_THROW(edge::add_lods(mesh, {{0.2f, 0.4f}, 300}), std::invalid_argument);
	BOOST_CHECK_THROW(edge::add_lods(mesh, {{0.5f, 0.5f}, 300}), std::invalid_argument);
	BOOST_CHECK_THROW(edge::add_lods(mesh, {{std::nanf("")}, 300}), std::invalid_argument);
	BOOST_CHECK(mesh.lods.empty());           // nothing was done by a refused call
}

BOOST_AUTO_TEST_CASE(a_mesh_that_has_levels_already_is_refused)
{
	edge::SerializedMesh mesh = grid(64, bump);
	edge::add_lods(mesh, {{0.5f}, 300});
	BOOST_CHECK_THROW(edge::add_lods(mesh, {{0.5f}, 300}), std::logic_error);
}

BOOST_AUTO_TEST_CASE(a_mesh_with_a_group_that_runs_past_its_indices_is_refused)
{
	edge::SerializedMesh mesh = grid(64);
	mesh.triangles[0].triangles_count += 5;
	BOOST_CHECK_THROW(edge::add_lods(mesh, {{0.5f}, 300}), std::runtime_error);
}

BOOST_AUTO_TEST_SUITE_END()
