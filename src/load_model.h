// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#pragma once

#include <string>

#include "forward.h"
#include "gltf_loader.h"

namespace edge
{

/// A model of the type its file's meshes are (Model::mesh_type()), for what opens any model without knowing it (pyedge, the viewer): a
/// .edge file's meshes name their type, a glTF's contents decide it as the converter does (a skin: SKINNED_PTBNJWT; vertex colors:
/// STATIC_PTBNTC; neither: STATIC_PTBNT), loaded with @p options (a .edge file takes their keep_cpu_copy).  std::invalid_argument for a file that is neither
/// .edge nor .glb or .gltf; std::runtime_error for one that cannot be read, of no meshes, of meshes of two types or of one nothing loads.
std::shared_ptr<Model> load_model(std::shared_ptr<Renderer> const &renderer, std::string const &filename, GltfOptions const &options = GltfOptions());

}
