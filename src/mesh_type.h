// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#pragma once

#include <compare>
#include <string>

#include "generic_vertex.h"
#include "vertex.h"

namespace edge
{

/// What a mesh is: skinned or not, and the components its vertices have.  A model is of one type (Model::mesh_type()), and loads
/// meshes of it alone.
struct MeshType
{
	bool skinned = false;
	GenericVertex::format_type format = 0;

	constexpr bool operator==(MeshType const &) const = default;
	constexpr auto operator<=>(MeshType const &) const = default;
};

/// The types a model's meshes are of: not skinned (BasicStaticMesh<V>) or skinned (BasicAnimatedMesh<V>), by the vertex V.  PTBNT is
/// what a game draws lit (position, tangent, bitangent, normal, texture coordinates), C with a color for each vertex, JW with the joints
/// and weights of a skin; PNT is without a tangent space.
inline constexpr MeshType STATIC_PNT{false, VERTEX_PNT::FORMAT};
inline constexpr MeshType STATIC_PTBNT{false, VERTEX_PTBNT::FORMAT};
inline constexpr MeshType STATIC_PTBNTC{false, VERTEX_PTBNTC::FORMAT};
inline constexpr MeshType SKINNED_PNJWT{true, VERTEX_PNJWT::FORMAT};
inline constexpr MeshType SKINNED_PTBNJWT{true, VERTEX_PTBNJWT::FORMAT};
inline constexpr MeshType SKINNED_PTBNJWTC{true, VERTEX_PTBNJWTC::FORMAT};

/// "static mesh of PTBNT", "skinned mesh of PTBNJWT": for an error to say.
std::string describe(MeshType const &type);
/// The vertex format of @p type.  Throws std::runtime_error for one that names no component, or one edge does not know.
GenericVertex::format_type vertex_format_of(MeshType const &type);

}
