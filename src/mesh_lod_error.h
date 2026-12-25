// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#pragma once

#include <vector>

namespace edge
{

/// How far a level of detail is from level 0, the mesh as it is: measured on the two surfaces, not what the simplifier says.
///
/// Level 0 is looked at in points: the vertices it uses, the middles of its triangles and of their edges (a face may go while each of its
/// corners lies on what is left round it: by its corners alone a wall gone was no error).  Of each piece of it (its vertices joined by
/// triangles, those at one position one) that a level keeps any of, a point counts its distance from the level's surface; of a piece the
/// level takes away whole, that or half the diagonal of the piece's box, whichever is less: what the picture loses is the piece, however
/// far it stood from what is left, and no more than the way to it, from against a surface.
class LevelError
{
public:
	struct Point
	{
		double x, y, z;
	};

	/// @p positions: x, y, z of every vertex.  @p level0: the triangles, vertices three by three.
	LevelError(std::vector<float> positions, std::vector<unsigned> const &level0);

	/// The farthest any point of level 0 counts for @p level, triangles of level 0's vertices: in the units of the positions.
	double of(std::vector<unsigned> const &level) const;

private:
	std::vector<float> positions_;
	std::vector<Point> points_;
	std::vector<unsigned> point_pieces_;       // the piece each of points_ is of
	std::vector<unsigned> piece_of_;           // a vertex's piece; none for one no triangle uses
	std::vector<double> piece_size_;           // half the diagonal of its box
};

}
