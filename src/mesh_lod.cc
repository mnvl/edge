// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#include "mesh_lod.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>

#include <meshoptimizer.h>

#include "mesh_lod_error.h"

namespace edge
{

namespace
{

// what the error counts besides the position, which is measured against the mesh's extent: a normal turned all the way round, a texture
// coordinate run across the whole texture, a skin weight changed from 0 to 1, each cost about this much of the extent
constexpr float NORMAL_WEIGHT = 0.5f;
constexpr float TEXCOORD_WEIGHT = 1.0f;
constexpr float SKIN_WEIGHT = 1.0f;
constexpr std::size_t ATTRIBUTES = 3 + 2 + 4;
constexpr int PRUNE_HALVINGS = 6;      // how many times the error allowed is halved for a level pruned to nothing, before nothing is pruned
constexpr double MISSED = 1.1;         // a level of more than this many times the triangles asked for has missed its ratio (LodOptions::Prune::Stuck)

void validate(SerializedMesh const &mesh, LodOptions const &options)
{
	float previous = 1;
	for (float ratio : options.ratios)
	{
		if (!(ratio > 0 && ratio < previous))
		{
			throw std::invalid_argument("a level of detail's ratio is " + std::to_string(ratio) + ": the ratios must be in (0, 1) and fall");
		}
		previous = ratio;
	}
	if (!options.max_errors.empty())
	{
		if (options.max_errors.size() != options.ratios.size())
		{
			throw std::invalid_argument(std::to_string(options.max_errors.size()) + " error bounds for " + std::to_string(options.ratios.size()) +
				" levels of detail: one a level, or none");
		}
		float least = 0;
		for (float bound : options.max_errors)
		{
			if (!(bound > 0 && bound >= least && std::isfinite(bound)))
			{
				throw std::invalid_argument("a level of detail's error bound is " + std::to_string(bound) + ": the bounds must be above zero and rise");
			}
			least = bound;
		}
	}
	if (!mesh.lods.empty())
	{
		throw std::logic_error("mesh '" + mesh.name + "' has levels of detail already");
	}
	for (SerializedTriangles const &group : mesh.triangles)
	{
		if (group.first_index_offset + group.triangles_count * 3 > mesh.indices.size())
		{
			throw std::runtime_error("mesh '" + mesh.name + "' has a triangle group that runs past its indices");
		}
	}
	for (unsigned index : mesh.indices)
	{
		if (index >= mesh.vertices.size())
		{
			throw std::runtime_error("mesh '" + mesh.name + "' has an index past its vertices");
		}
	}
}

std::size_t triangles_of(SerializedMesh const &mesh)
{
	std::size_t total = 0;
	for (SerializedTriangles const &group : mesh.triangles)
	{
		total += group.triangles_count;
	}
	return total;
}

std::vector<float> positions_of(SerializedMesh const &mesh)
{
	std::vector<float> positions;
	positions.reserve(mesh.vertices.size() * 3);
	for (GenericVertex const &vertex : mesh.vertices)
	{
		positions.insert(positions.end(), vertex.position.i, vertex.position.i + 3);
	}
	return positions;
}

/// The indices of every triangle group of level 0, one group after the other.
std::vector<unsigned> level0_of(SerializedMesh const &mesh)
{
	std::vector<unsigned> indices;
	for (SerializedTriangles const &group : mesh.triangles)
	{
		auto const first = mesh.indices.begin() + std::ptrdiff_t(group.first_index_offset);
		indices.insert(indices.end(), first, first + std::ptrdiff_t(group.triangles_count * 3));
	}
	return indices;
}

/// A level as the simplifier made it: its groups, their offsets counted from the level's own first index.
struct Level
{
	std::vector<SerializedTriangles> groups;
	std::vector<unsigned> indices;

	std::size_t triangles() const { return indices.size() / 3; }
};

/// Makes levels of a mesh (meshoptimizer), each of level 0.
class Simplifier
{
public:
	Simplifier(SerializedMesh const &mesh, LodOptions const &options):
		groups_(mesh.triangles),
		indices_(mesh.indices),
		positions_(positions_of(mesh)),
		attributes_(mesh.vertices.size() * ATTRIBUTES),
		lock_(mesh.vertices.size(), 0),
		// without a bound the simplifier may move the surface by the whole of the mesh's extent (1, relative) to reach the ratio
		flags_((options.lock_border ? meshopt_SimplifyLockBorder : 0) | (options.max_errors.empty() ? 0 : meshopt_SimplifyErrorAbsolute))
	{
		for (std::size_t v = 0; v < mesh.vertices.size(); ++v)
		{
			GenericVertex const &vertex = mesh.vertices[v];
			float *const to = &attributes_[v * ATTRIBUTES];
			std::copy_n(vertex.normal.i, 3, to);
			std::copy_n(vertex.texcoords.i, 2, to + 3);
			std::copy_n(vertex.weights.i, 4, to + 5);
		}
		// a vertex two groups use is where two materials meet: it stays, in both
		std::vector<std::size_t> user(mesh.vertices.size(), groups_.size());          // the first group that uses it; as many as there are: none
		for (std::size_t g = 0; g < groups_.size(); ++g)
		{
			for (std::size_t i = groups_[g].first_index_offset; i < groups_[g].first_index_offset + groups_[g].triangles_count * 3; ++i)
			{
				unsigned const v = indices_[i];
				if (user[v] == groups_.size())
				{
					user[v] = g;
				}
				else if (user[v] != g)
				{
					lock_[v] = 1;
				}
			}
		}
	}

	/// About @p ratio of every group's triangles, the surface moved no more than @p allowed by the simplifier's estimate.
	Level make(float ratio, float allowed, bool prune) const
	{
		static constexpr float WEIGHTS[ATTRIBUTES] = {NORMAL_WEIGHT, NORMAL_WEIGHT, NORMAL_WEIGHT, TEXCOORD_WEIGHT, TEXCOORD_WEIGHT,
			SKIN_WEIGHT, SKIN_WEIGHT, SKIN_WEIGHT, SKIN_WEIGHT};
		Level level;
		for (SerializedTriangles const &group : groups_)
		{
			std::size_t const have = group.triangles_count * 3;
			std::size_t const want = std::max<std::size_t>(3, std::size_t(std::ceil(double(group.triangles_count) * double(ratio))) * 3);
			std::vector<unsigned> out(have);
			std::size_t const got = have == 0 ? 0 : meshopt_simplifyWithAttributes(out.data(), indices_.data() + group.first_index_offset, have,
				positions_.data(), lock_.size(), sizeof(float) * 3, attributes_.data(), sizeof(float) * ATTRIBUTES, WEIGHTS, ATTRIBUTES, lock_.data(),
				want, allowed, flags_ | (prune ? meshopt_SimplifyPrune : 0), nullptr);
			SerializedTriangles made = group;
			made.first_index_offset = level.indices.size();
			made.triangles_count = got / 3;
			level.groups.push_back(made);
			level.indices.insert(level.indices.end(), out.begin(), out.begin() + std::ptrdiff_t(got));
		}
		return level;
	}

private:
	std::vector<SerializedTriangles> groups_;
	std::vector<unsigned> indices_;
	std::vector<float> positions_, attributes_;
	std::vector<unsigned char> lock_;
	unsigned flags_;
};

/// The level for ratio @p k of @p options, pruned as they say: of @p total triangles, the level before it of @p previous.  Of no triangles only
/// where the simplifier leaves none without pruning.
Level choose_level(Simplifier const &simplifier, LodOptions const &options, std::size_t k, std::size_t total, std::size_t previous)
{
	float const ratio = options.ratios[k];
	float const bound = options.max_errors.empty() ? 1.0f : options.max_errors[k];
	Level level = simplifier.make(ratio, bound, options.prune == LodOptions::Prune::All);
	bool const stuck = double(level.triangles()) > double(LodOptions::STUCK) * double(previous)
		&& double(level.triangles()) > MISSED * double(ratio) * double(total);
	if (options.prune == LodOptions::Prune::Stuck && stuck)
	{
		level = simplifier.make(ratio, bound, true);
	}
	// pieces of about one size go together, the largest too: a level of nothing is made again with less allowed to go, at last with no piece
	float allowed = bound;
	for (int halved = 0; level.triangles() == 0 && halved < PRUNE_HALVINGS; ++halved)
	{
		allowed /= 2;
		level = simplifier.make(ratio, allowed, true);
	}
	if (level.triangles() == 0)
	{
		level = simplifier.make(ratio, bound, false);
	}
	return level;
}

}

void add_lods(SerializedMesh &mesh, LodOptions const &options)
{
	validate(mesh, options);
	std::size_t const total = triangles_of(mesh);
	if (options.ratios.empty() || total < options.min_triangles || total == 0)
	{
		return;
	}

	Simplifier const simplifier(mesh, options);          // (every level is made of level 0, and measured against it)
	LevelError const error(positions_of(mesh), level0_of(mesh));
	std::size_t previous = total;
	float previous_error = 0;
	for (std::size_t k = 0; k < options.ratios.size(); ++k)
	{
		Level level = choose_level(simplifier, options, k, total, previous);
		if (level.triangles() >= previous)
		{
			break;
		}
		previous = level.triangles();
		// a level that could shrink no more than the one before may be measured a little nearer than it was, but its surface is at least as
		// far from the original
		previous_error = std::max(static_cast<float>(error.of(level.indices)), previous_error);

		SerializedLod lod;
		lod.error = previous_error;
		lod.triangles = std::move(level.groups);
		for (SerializedTriangles &group : lod.triangles)
		{
			group.first_index_offset += mesh.indices.size();
		}
		mesh.indices.insert(mesh.indices.end(), level.indices.begin(), level.indices.end());
		mesh.lods.push_back(std::move(lod));
	}
}

}
