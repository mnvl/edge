// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#pragma once

#include <cstddef>
#include <vector>

#include "serialized_model.h"

namespace edge
{

struct LodOptions
{
	/// The share of level 0's triangles each further level aims at, each between 0 and 1 (not either) and smaller than the one before.
	std::vector<float> ratios;
	/// A mesh of fewer triangles than this (all its groups together) gets no levels: it costs nothing to draw.
	std::size_t min_triangles = 300;
	/// The vertices on the mesh's open edge (where a triangle has no neighbour) are kept at every level: for meshes that meet others along it, the tiles
	/// of a ground (mesh_tiles.h), so that no crack opens between a tile at one level and its neighbour at another.
	bool lock_border = false;
	/// Which levels may take away whole a piece of the mesh not joined to the rest (a bolt, a rung, a railing of a model built of many):
	/// meshoptimizer's pruning.  The simplifier cannot shrink a small closed piece with hard corners, so without this such pieces keep a
	/// level of a model made of hundreds of them near its full count.  How a piece taken away counts in the level's error: add_lods().
	enum class Prune
	{
		None,
		/// A level that is stuck without it: one that misses its ratio (by more than a tenth) and keeps more than STUCK of the triangles of
		/// the level before.  What is taken away whole counts more in a level's error than what shrinks, so a level that shrinks well is
		/// better left its pieces: it is good to draw from nearer.
		Stuck,
		/// Every level.
		All,
	};
	Prune prune = Prune::None;
	static constexpr float STUCK = 0.75f;
	/// Empty, or one for each ratio, rising: the most a level may move the surface, in the mesh's own units (the simplifier's estimate, which the
	/// measured `error` may pass a little).  A level stops short of its ratio where it would move more, and pruning takes away no piece larger.
	/// Without bounds a level reaches its ratio whatever it costs: a model of many pieces that cannot shrink loses whole hull plates to get there.
	std::vector<float> max_errors;
};

/// Gives @p mesh levels of detail: for each ratio of @p options a version of every triangle group of the mesh with about that share of its
/// triangles, made by edge collapse (meshoptimizer) with the texture coordinates, normals and skin weights counted in the error, so that a seam of the
/// texture or a joint's influence is kept for as long as it can be.  The levels use the mesh's own vertices (a skinned mesh needs no
/// more joints, weights or clips): their indices are appended to the mesh's, and each level is a list of groups with the material and
/// vertex range of the group it comes from, in the same order.  Vertices that two groups share are not moved or dropped, so that
/// no crack opens between the materials of a level.  Level 0, the mesh as it is, is not touched.
///
/// A level that does not have fewer triangles than the one before (nothing more could be taken away) is left out, and so are all after it.
/// No level is of no triangles: where pruning would take every piece, fewer may go, the largest last.
/// Its `error` is how far the level is from level 0, in the mesh's own units (measured, not what the simplifier says), and no less than the level
/// before's: of each piece of level 0 (its vertices joined by triangles, those at one position one) that the level keeps any of, the farthest any of
/// its vertices, of the middles of its triangles and of the middles of their edges is from the level's surface (a face may go while its corners lie on what is
/// left); of each piece the level takes away whole, that or half the diagonal of its box, whichever is less.  What
/// a level loses on the screen is what moved, or what is gone: a bolt taken away is a bolt missing, however far it stood from the rest, and a sign
/// taken off a wall moves the surface by its thickness, however wide it was.  Throws std::invalid_argument for
/// ratios that are not in (0, 1) and falling, std::logic_error for a mesh that has levels already, std::runtime_error for a group that
/// lies outside the mesh's indices or an index outside its vertices.
void add_lods(SerializedMesh &mesh, LodOptions const &options);

}
