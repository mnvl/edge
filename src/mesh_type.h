// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#pragma once

#include <compare>
#include <string>

#include "generic_vertex.h"

namespace edge
{

/// What a mesh is: skinned or not, and the components its vertices have.  A model is of one type (StaticModelPTBNT: not skinned,
/// VERTEX_PTBNT::FORMAT), and loads meshes of it alone.
struct MeshType
{
	bool skinned = false;
	GenericVertex::format_type format = 0;

	auto operator<=>(MeshType const &) const = default;
};

/// "static mesh of PTBNT", "skinned mesh of PTBNJWT": for an error to say.
std::string describe(MeshType const &type);
/// The vertex format of @p type.  Throws std::runtime_error for one that names no component, or one edge does not know.
GenericVertex::format_type vertex_format_of(MeshType const &type);

}
