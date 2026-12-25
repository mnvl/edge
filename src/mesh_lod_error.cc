// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#include "mesh_lod_error.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <unordered_map>
#include <utility>

namespace edge
{

namespace
{

using Vec = LevelError::Point;

constexpr long NEAR_RINGS = 6;             // rings of cells searched round a point before every triangle is (farthest_from_surface)
constexpr std::size_t STRIDE = 101;        // the points are gone through a hundredth of them at a time

Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec operator*(Vec a, double k) { return {a.x * k, a.y * k, a.z * k}; }
double dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

/// The distance from point p to triangle abc (Ericson, Real-Time Collision Detection).
double distance_to_triangle(Vec p, Vec a, Vec b, Vec c)
{
	Vec const ab = b - a, ac = c - a, ap = p - a;
	double const d1 = dot(ab, ap), d2 = dot(ac, ap);
	Vec closest = a;
	if (d1 <= 0 && d2 <= 0)
	{
		closest = a;
	}
	else
	{
		Vec const bp = p - b;
		double const d3 = dot(ab, bp), d4 = dot(ac, bp);
		Vec const cp = p - c;
		double const d5 = dot(ab, cp), d6 = dot(ac, cp);
		double const vc = d1 * d4 - d3 * d2, vb = d5 * d2 - d1 * d6, va = d3 * d6 - d5 * d4;
		if (d3 >= 0 && d4 <= d3)
		{
			closest = b;
		}
		else if (vc <= 0 && d1 >= 0 && d3 <= 0)
		{
			closest = a + ab * (d1 / (d1 - d3));
		}
		else if (d6 >= 0 && d5 <= d6)
		{
			closest = c;
		}
		else if (vb <= 0 && d2 >= 0 && d6 <= 0)
		{
			closest = a + ac * (d2 / (d2 - d6));
		}
		else if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0)
		{
			closest = b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
		}
		else
		{
			double const denominator = 1.0 / (va + vb + vc);
			closest = a + ab * (vb * denominator) + ac * (vc * denominator);
		}
	}
	Vec const d = p - closest;
	return std::sqrt(dot(d, d));
}

/// The farthest any of `points` is from the surface of `indices` (triangles over `positions`), each point's distance no more than
/// its `caps` (as many; infinity: none): a uniform grid of the triangles, searched in rings of cells round the point until nothing farther out can be
/// nearer, or nothing nearer than its cap.
double farthest_from_surface(std::vector<float> const &positions, std::vector<Vec> const &points, std::vector<double> const &caps,
	std::vector<unsigned> const &indices)
{
	if (indices.empty())
	{
		double worst = 0;
		for (double cap : caps)
		{
			worst = std::max(worst, cap);
		}
		return worst;
	}
	auto const at = [&](unsigned v) { return Vec{positions[v * 3], positions[v * 3 + 1], positions[v * 3 + 2]}; };
	Vec lo = at(indices[0]), hi = lo;
	double edge_sum = 0;
	for (std::size_t i = 0; i < indices.size(); ++i)
	{
		Vec const p = at(indices[i]);
		lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
		hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
		Vec const d = p - at(indices[i / 3 * 3 + (i + 1) % 3]);
		edge_sum += std::sqrt(dot(d, d));
	}
	double const cell = std::max(edge_sum / double(indices.size()), 1e-9);
	auto const cell_of = [&](double v, double low) { return static_cast<long>(std::floor((v - low) / cell)); };
	auto const key = [](long x, long y, long z) {
		return (static_cast<std::uint64_t>(x + 1048576) << 42) | (static_cast<std::uint64_t>(y + 1048576) << 21) | static_cast<std::uint64_t>(z + 1048576);
	};
	std::unordered_map<std::uint64_t, std::vector<unsigned>> grid;
	for (std::size_t t = 0; t < indices.size(); t += 3)
	{
		Vec const a = at(indices[t]), b = at(indices[t + 1]), c = at(indices[t + 2]);
		long const x0 = cell_of(std::min({a.x, b.x, c.x}), lo.x), x1 = cell_of(std::max({a.x, b.x, c.x}), lo.x);
		long const y0 = cell_of(std::min({a.y, b.y, c.y}), lo.y), y1 = cell_of(std::max({a.y, b.y, c.y}), lo.y);
		long const z0 = cell_of(std::min({a.z, b.z, c.z}), lo.z), z1 = cell_of(std::max({a.z, b.z, c.z}), lo.z);
		for (long x = x0; x <= x1; ++x)
			for (long y = y0; y <= y1; ++y)
				for (long z = z0; z <= z1; ++z)
					grid[key(x, y, z)].push_back(static_cast<unsigned>(t));
	}
	long const span = std::max({cell_of(hi.x, lo.x), cell_of(hi.y, lo.y), cell_of(hi.z, lo.z)}) + 2;
	double worst = 0;
	// from all over the mesh first: the sooner a far one is met, the sooner the search for each of the rest stops
	for (std::size_t k = 0, n = 0, from = 0; k < points.size(); ++k, n += STRIDE)
	{
		if (n >= points.size())
		{
			n = ++from;
		}
		double const cap = caps[n];
		if (cap <= worst)
		{
			continue;          // (it cannot be the farthest)
		}
		Vec const p = points[n];
		long const cx = cell_of(p.x, lo.x), cy = cell_of(p.y, lo.y), cz = cell_of(p.z, lo.z);
		double best = std::numeric_limits<double>::infinity();
		for (long ring = 0; ring <= span + std::max({std::labs(cx), std::labs(cy), std::labs(cz)}) + 2; ++ring)
		{
			// a point far from every triangle (a piece pruned away) would visit ring after ring, each a cube of cells: past a few, every
			// triangle once is cheaper, and as exact
			if (ring > NEAR_RINGS)
			{
				for (std::size_t t = 0; t < indices.size(); t += 3)
					best = std::min(best, distance_to_triangle(p, at(indices[t]), at(indices[t + 1]), at(indices[t + 2])));
				break;
			}
			for (long x = cx - ring; x <= cx + ring; ++x)
				for (long y = cy - ring; y <= cy + ring; ++y)
					for (long z = cz - ring; z <= cz + ring; ++z)
					{
						if (std::max({std::labs(x - cx), std::labs(y - cy), std::labs(z - cz)}) != ring)
							continue;
						auto const found = grid.find(key(x, y, z));
						if (found == grid.end())
							continue;
						for (unsigned t : found->second)
							best = std::min(best, distance_to_triangle(p, at(indices[t]), at(indices[t + 1]), at(indices[t + 2])));
					}
			if (best <= std::max(worst, double(ring) * cell))
				break;         // (the nearest there is, or near enough that it is not the farthest)
			if (double(ring) * cell >= cap)
				break;         // (what is left unsearched is at least this far: no nearer than the cap)
		}
		worst = std::max(worst, std::min(best, cap));
	}
	return worst;
}

/// The pieces of level 0: its vertices joined by its triangles, those at the same position one (a seam of the texture or a hard edge does not cut a
/// piece).  `of` gives each vertex its piece (NONE for a vertex no triangle uses), `size` each piece half the diagonal of its box: what the picture
/// loses where a level takes the piece away whole.
struct Pieces
{
	static constexpr unsigned NONE = ~0u;
	std::vector<unsigned> of;
	std::vector<double> size;
};

Pieces pieces_of(std::vector<float> const &positions, std::vector<unsigned> const &level0)
{
	std::size_t const count = positions.size() / 3;
	std::vector<unsigned> parent(count);
	for (unsigned v = 0; v < count; ++v)
	{
		parent[v] = v;
	}
	auto const root = [&](unsigned v) {
		while (parent[v] != v)
		{
			parent[v] = parent[parent[v]];
			v = parent[v];
		}
		return v;
	};
	auto const join = [&](unsigned a, unsigned b) {
		a = root(a);
		b = root(b);
		if (a != b)
		{
			parent[std::max(a, b)] = std::min(a, b);
		}
	};
	std::vector<char> used(count, 0);
	for (std::size_t i = 0; i < level0.size(); i += 3)
	{
		join(level0[i], level0[i + 1]);
		join(level0[i], level0[i + 2]);
		used[level0[i]] = used[level0[i + 1]] = used[level0[i + 2]] = 1;
	}
	std::map<std::array<float, 3>, unsigned> at;          // the first used vertex at each position
	for (unsigned v = 0; v < count; ++v)
	{
		if (!used[v])
		{
			continue;
		}
		auto const [it, first] = at.emplace(std::array<float, 3>{positions[v * 3], positions[v * 3 + 1], positions[v * 3 + 2]}, v);
		if (!first)
		{
			join(it->second, v);
		}
	}
	Pieces pieces;
	pieces.of.assign(count, Pieces::NONE);
	std::vector<unsigned> number(count, Pieces::NONE);
	std::vector<Vec> lo, hi;
	for (unsigned v = 0; v < count; ++v)
	{
		if (!used[v])
		{
			continue;
		}
		unsigned const r = root(v);
		if (number[r] == Pieces::NONE)
		{
			number[r] = static_cast<unsigned>(lo.size());
			Vec const p{positions[v * 3], positions[v * 3 + 1], positions[v * 3 + 2]};
			lo.push_back(p);
			hi.push_back(p);
		}
		unsigned const k = number[r];
		pieces.of[v] = k;
		lo[k] = {std::min(lo[k].x, double(positions[v * 3])), std::min(lo[k].y, double(positions[v * 3 + 1])), std::min(lo[k].z, double(positions[v * 3 + 2]))};
		hi[k] = {std::max(hi[k].x, double(positions[v * 3])), std::max(hi[k].y, double(positions[v * 3 + 1])), std::max(hi[k].z, double(positions[v * 3 + 2]))};
	}
	for (std::size_t k = 0; k < lo.size(); ++k)
	{
		Vec const d = hi[k] - lo[k];
		pieces.size.push_back(0.5 * std::sqrt(dot(d, d)));
	}
	return pieces;
}

}

LevelError::LevelError(std::vector<float> positions, std::vector<unsigned> const &level0):
	positions_(std::move(positions))
{
	Pieces pieces = pieces_of(positions_, level0);
	piece_of_ = std::move(pieces.of);
	piece_size_ = std::move(pieces.size);

	auto const at = [&](unsigned v) { return Vec{positions_[v * 3], positions_[v * 3 + 1], positions_[v * 3 + 2]}; };
	auto const add = [&](Vec const &point, unsigned vertex) {
		points_.push_back(point);
		point_pieces_.push_back(piece_of_[vertex]);
	};
	std::vector<char> seen(positions_.size() / 3, 0);
	for (unsigned v : level0)
	{
		if (!seen[v])
		{
			seen[v] = 1;
			add(at(v), v);
		}
	}
	std::set<std::pair<unsigned, unsigned>> edges;        // (an edge of two triangles once)
	for (std::size_t t = 0; t < level0.size(); t += 3)
	{
		unsigned const *const v = &level0[t];
		add((at(v[0]) + at(v[1]) + at(v[2])) * (1.0 / 3), v[0]);
		for (int k = 0; k < 3; ++k)
		{
			unsigned const a = v[k], b = v[(k + 1) % 3];
			if (edges.emplace(std::min(a, b), std::max(a, b)).second)
			{
				add((at(a) + at(b)) * 0.5, a);
			}
		}
	}
}

double LevelError::of(std::vector<unsigned> const &level) const
{
	std::vector<char> kept(piece_size_.size(), 0);
	for (unsigned v : level)
	{
		kept[piece_of_[v]] = 1;
	}
	std::vector<double> caps;
	caps.reserve(points_.size());
	for (unsigned piece : point_pieces_)
	{
		caps.push_back(kept[piece] ? std::numeric_limits<double>::infinity() : piece_size_[piece]);
	}
	return farthest_from_surface(positions_, points_, caps, level);
}

}
