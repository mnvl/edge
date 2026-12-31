// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#pragma once

// What Model::for_each_triangle() visits, kept: the tests count them, compare their corners and box them.

#include <vector>

#include <rove/aabb.h>
#include <rove/matrix.h>
#include <rove/triangle.h>

#include "model.h"

struct WalkedTriangle
{
	rove::triangle<3> triangle;
	int mesh;
};

inline std::vector<WalkedTriangle> triangles_of(edge::Model const &model, rove::matrix<4,4> const &world, unsigned lod = 0)
{
	std::vector<WalkedTriangle> found;
	model.for_each_triangle(world, lod, [&](rove::triangle<3> const &t, int mesh) { found.push_back({t, mesh}); });
	return found;
}

/// The least corner of the box round them.
inline rove::vec<3> least_corner(std::vector<WalkedTriangle> const &triangles)
{
	BOOST_REQUIRE(!triangles.empty());
	rove::vec<3> lo = triangles.front().triangle.A;
	for (WalkedTriangle const &t : triangles)
		for (rove::vec<3> const &p : {t.triangle.A, t.triangle.B, t.triangle.C})
			for (int i = 0; i < 3; ++i)
				lo.i[i] = std::min(lo.i[i], p.i[i]);
	return lo;
}
