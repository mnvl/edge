// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#include "load_model.h"

#include <filesystem>
#include <memory>
#include <set>
#include <stdexcept>

#include "animated_model.h"
#include "model_data.h"
#include "static_model.h"

namespace edge
{

namespace
{

/// A model of the type whose meshes are @p mesh_type; none for a type nothing loads.
std::shared_ptr<Model> model_of_type(MeshType const &mesh_type, std::shared_ptr<Renderer> const &renderer)
{
	if (mesh_type == BasicStaticMesh<VERTEX_PTBNT>::class_type())
		return std::make_shared<StaticModelPTBNT>(renderer);
	if (mesh_type == BasicStaticMesh<VERTEX_PTBNTC>::class_type())
		return std::make_shared<StaticModelPTBNTC>(renderer);
	if (mesh_type == BasicStaticMesh<VERTEX_PNT>::class_type())
		return std::make_shared<StaticModelPNT>(renderer);
	if (mesh_type == BasicAnimatedMesh<VERTEX_PTBNJWT>::class_type())
		return std::make_shared<AnimatedModelPTBNJWT>(renderer);
	if (mesh_type == BasicAnimatedMesh<VERTEX_PTBNJWTC>::class_type())
		return std::make_shared<AnimatedModelPTBNJWTC>(renderer);
	if (mesh_type == BasicAnimatedMesh<VERTEX_PNJWT>::class_type())
		return std::make_shared<AnimatedModelPNJWT>(renderer);
	return std::shared_ptr<Model>();
}

}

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
		std::shared_ptr<Model> const model = model_of_type(*types.begin(), renderer);
		if (!model)
			throw std::runtime_error("model file " + filename + " has meshes that are a " + describe(*types.begin()) + ", which no model of edge's loads");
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
		std::shared_ptr<Model> model;
		if (contents.skin)
			model = std::make_shared<AnimatedModelPTBNJWT>(renderer);
		else if (contents.vertex_colors)
			model = std::make_shared<StaticModelPTBNTC>(renderer);
		else
			model = std::make_shared<StaticModelPTBNT>(renderer);
		model->load_from_gltf(filename, options);
		return model;
	}
	throw std::invalid_argument("load_model: " + filename + " is neither a .edge file nor a glTF (.glb, .gltf)");
}

}
