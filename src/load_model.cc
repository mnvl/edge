// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#include "load_model.h"

#include <filesystem>
#include <memory>
#include <set>
#include <stdexcept>

#include "model.h"
#include "model_data.h"

namespace edge
{

std::shared_ptr<Model> load_model(std::shared_ptr<Renderer> const &renderer, std::string const &filename, GltfOptions const &options)
{
	std::string const extension = std::filesystem::path(filename).extension().string();
	if (extension == ".edge")
	{
		ModelData const serialized = Model::read_file(filename);
		std::set<MeshType> types;
		for (MeshData const &mesh : serialized.meshes)
			types.insert(mesh.type);
		if (types.size() != 1)
		{
			std::string names;
			for (MeshType const &type : types)
				names += (names.empty() ? "" : ", ") + describe(type);
			throw std::runtime_error("model file " + filename + " has meshes of " + std::to_string(types.size()) + " types (" + names +
				"): a model is of one");
		}
		if (!Model::has_meshes_of(*types.begin()))
			throw std::runtime_error("model file " + filename + " has meshes that are a " + describe(*types.begin()) + ", which no model of edge's loads");
		std::shared_ptr<Model> const model = std::make_shared<Model>(renderer, *types.begin());
		try
		{
			model->load(serialized, options.keep_cpu_copy);
		}
		catch (std::runtime_error const &e)
		{
			throw std::runtime_error("model file " + filename + ": " + e.what());
		}
		return model;
	}
	if (extension == ".glb" || extension == ".gltf")
	{
		GltfContents const contents = gltf_contents(filename);
		MeshType const type = contents.skin ? SKINNED_PTBNJWT : contents.vertex_colors ? STATIC_PTBNTC : STATIC_PTBNT;
		std::shared_ptr<Model> const model = std::make_shared<Model>(renderer, type);
		model->load_from_gltf(filename, options);
		return model;
	}
	throw std::invalid_argument("load_model: " + filename + " is neither a .edge file nor a glTF (.glb, .gltf)");
}

}
