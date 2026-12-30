// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "pixel.h"

#include <rove/aabb.h>
#include <rove/matrix.h>
#include <rove/vec.h>

#include "generic_vertex.h"
#include "mesh.h"
#include "material.h"

namespace edge {

constexpr std::uint32_t MODEL_BINARY_MAGIC = 0x4544424dU;  // "EDBM"
/// The version written, and the only one read: a .edge file is read by the edge that wrote it (convert the model again from its glTF).
/// 16: a joint has one local matrix and a sampler writes it (no transforms by sid), and meshes and joints are known by name alone (no
/// id, no bind shape matrix); 15: the file is laid out by edge itself (model_file.h); 14: a sampler's keys are two arrays
/// (SamplerData); 13: a mesh may be compact (MeshData::compact).
constexpr std::uint32_t MODEL_BINARY_VERSION = 16U;

/// The vertex format a mesh's serialization type names (`static_mesh:<format>`, Mesh::serialization_type()).  Throws
/// std::runtime_error for a type that names none.
GenericVertex::format_type serialized_vertex_format(std::string const &serialization_type);
/// The components of @p vertices that @p format names, in the order of their bits, packed, vertex after vertex.
std::vector<std::uint8_t> pack_vertices(std::vector<GenericVertex> const &vertices, GenericVertex::format_type format);
/// pack_vertices() undone; the components @p format does not name are zero.  Throws std::runtime_error for bytes that are not
/// a whole number of vertices.
std::vector<GenericVertex> unpack_vertices(std::vector<std::uint8_t> const &bytes, GenericVertex::format_type format);

/// The vertices of @p format as a compact mesh's file has them (MeshData::compact): their count (u32), then for each component
/// @p format names, in the order of their bits, a column at a time: the joint indices' width (u8: 1, 2 or 4 bytes, the least that holds
/// them all), then each of the eight as wide; the joint weights' each as a float, as they are; every other float of a component
/// the least and the most it is in the mesh (floats), then each vertex's (u16: 0 the least, 65535 the most, the rest evenly
/// between, rounded to the nearest; a float the same throughout 0).  Throws std::invalid_argument for a float that is not a
/// number or is infinite.
std::vector<std::uint8_t> pack_compact_vertices(std::vector<GenericVertex> const &vertices, GenericVertex::format_type format);
/// pack_compact_vertices() undone: each float its u16's share of the way from the least to the most (the ends exactly them).  Throws
/// std::runtime_error for bytes cut short or longer than the vertices, a width of none of 1, 2 and 4, a least above its most or not
/// a number.
std::vector<GenericVertex> unpack_compact_vertices(std::vector<std::uint8_t> const &bytes, GenericVertex::format_type format);
/// A compact mesh's indices as its file has them: their width (u8: 2 when every index is below 65536, 4 otherwise), then each.
std::vector<std::uint8_t> pack_compact_indices(std::vector<unsigned> const &indices);
/// pack_compact_indices() undone.  Throws std::runtime_error for bytes not a whole number of indices of their width, a width of
/// none of 2 and 4, or an index of @p vertices or more.
std::vector<unsigned> unpack_compact_indices(std::vector<std::uint8_t> const &bytes, std::size_t vertices);

/// A texture as the GPU has it, with the CPU's copy of what it holds: `pixels` is the texels of level 0, or of all
/// `provided_mip_levels` levels one after the other when the file brought its own (a DDS).  The mip chain of a texture with
/// `mipmaps` is made again from level 0 when it is uploaded.
struct TextureData
{
	std::string filename;                 // where the loader took it from, for messages
	int width = 0;
	int height = 0;
	PixelFormat pixel_format{};
	bool srgb = false;
	bool mipmaps = false;
	int provided_mip_levels = 0;
	std::vector<std::uint8_t> pixels;
};

/// A material: every setting a material has except its shader programs, which are the renderer's.  Textures are indices into
/// the model's table of textures, -1 for none.
struct MaterialData
{
	std::string name;
	int cull_mode = static_cast<int>(Material::CullMode::NONE);
	bool zwrite_enabled = true;
	bool alpha_blend_enabled = false;
	bool preserve_destination_alpha = false;
	int src_blend_mode = static_cast<int>(Material::BlendMode::ONE);
	int dest_blend_mode = static_cast<int>(Material::BlendMode::ZERO);
	std::array<rove::vec<4>, Material::EXTRA_PARAMETERS_COUNT> extra_parameters{};
	rove::vec<4> base_color_factor = rove::vec<4>(1.0f, 1.0f, 1.0f, 1.0f);      // as a new Material has them
	float metallic_factor = 1.0f;
	float roughness_factor = 1.0f;
	rove::vec<3> emissive_factor{};
	float alpha_cutoff = 0.0f;
	float normal_scale = 1.0f;
	std::vector<std::int64_t> diffuse_textures;
	std::int64_t texture_blending_weights = -1;
	std::int64_t normal_map = -1;
	std::int64_t metallic_roughness = -1;
	std::int64_t emissive = -1;
	bool occlusion = false;               // the metallic-roughness texture's red is occlusion (Material::occlusion; from version 11)
	float occlusion_strength = 1.0f;
};

// (the file's numbers are of fixed widths, never size_t's: a browser's WebAssembly reads with a size_t of 4 bytes what a desktop wrote with 8)
struct TrianglesData
{
	std::int64_t material_index = -1;
	std::uint64_t minimal_vertex_index = 0;
	std::uint64_t vertices_count = 0;
	std::uint64_t first_index_offset = 0;
	std::uint64_t triangles_count = 0;
};

/// A level of detail of a mesh (add_lods()): groups over the mesh's own vertices and indices, in the order of the mesh's `triangles`.
struct LodData
{
	float error = 0;                               // how far the level's surface may be from level 0's, in the mesh's units
	std::vector<TrianglesData> triangles;
};

struct CustomAttributeData
{
	std::string name;
	unsigned components = 1;
	std::vector<float> values;
};

/// A mesh.  Its vertices are kept as the components its vertex format names (the one its serialization type names) and no
/// more, packed (pack_vertices()); so are its morph targets'.
struct MeshData
{
	std::string serialization_type;       // Mesh::serialization_type(): "<kind>:<vertex format>"
	std::string name;
	std::vector<rove::matrix<4,4>> inverted_bind_matrices;
	std::vector<std::uint64_t> joint_index_transform;      // (Mesh::joint_index_transform, as wide on every machine)
	std::vector<TrianglesData> triangles;
	std::vector<CustomAttributeData> custom_attributes;
	std::optional<rove::aabb<3>> pose_bounds;    // a skinned mesh's (BasicAnimatedMesh::pose_bounds()), none for the others
	bool always_visible = false;
	/// The file has its vertices in 16 bits (pack_compact_vertices(): every float but the joint weights within half a step of its
	/// component's range in the mesh) and its joint indices and indices as narrow as they fit; written as compact_vertices() would
	/// leave them (13; a mesh of a model loaded and saved again is whole).
	bool compact = false;
	std::vector<GenericVertex> vertices;
	std::vector<unsigned> indices;
	std::vector<std::vector<GenericVertex>> morph_target_deltas;      // as many as the vertices, each
	std::vector<LodData> lods;      // levels 1, 2, ... (level 0 is `triangles`); their indices follow the others' in `indices`
};

/// Makes @p mesh compact (MeshData::compact): its vertices as reading its file gives them back (pack_compact_vertices(), unpacked),
/// its pose box (a skinned mesh's) grown by the most any vertex moved.  Once is as twice.  Throws std::invalid_argument for a float
/// that is not a number or is infinite, the mesh as it was.
void compact_vertices(MeshData &mesh);

struct JointData
{
	std::uint64_t index = 0;
	std::string name;
	std::int64_t parent_index = -1;
	std::vector<std::int64_t> child_indices;      // in the order Joint::childs has them
	std::int64_t mesh_index = -1;
	rove::matrix<4,4> matrix{};      // in the model (Joint::matrix)
	rove::matrix<4,4> local{};       // in its parent (Joint::local)
};

/// The numbers of a key: translation xyz, rotation xyzw, scale xyz.
constexpr std::size_t SAMPLER_KEY_VALUES = 10;

/// What a clip writes to a joint's local matrix: its keys as two arrays, each read in one copy.
struct SamplerData
{
	std::int64_t joint_index = -1;
	std::vector<float> times;             // a key's time each
	std::vector<float> values;            // SAMPLER_KEY_VALUES a key, one key after another: as many as the times hold keys
};

struct AnimationData
{
	std::string name;
	std::vector<SamplerData> samplers;
};

struct ModelData
{
	std::uint32_t magic = MODEL_BINARY_MAGIC;
	std::uint32_t version = MODEL_BINARY_VERSION;
	/// What made the file: the pipeline_hash() of the edge that wrote it, and how it was made, the converter's options as
	/// convert_gltf_to_edge() spells them (none for a model saved by Model::save_to_file()).
	std::string pipeline;
	std::string options;
	std::vector<TextureData> textures;
	std::vector<MaterialData> materials;
	std::vector<MeshData> meshes;
	std::vector<JointData> joints;
	std::vector<AnimationData> animations;
};

/// The serialization type of a static mesh of @p format's components (BasicStaticMesh<V>::class_serialization_type() of the V that has
/// them): what a mesh made by hand is, and so which model loads it (VERTEX_PTBNT::FORMAT: a StaticModelPTBNT).
std::string static_mesh_type(GenericVertex::format_type format);

/// A model made by hand: adds to @p model a static mesh named @p name, of @p format's components of @p vertices and the triangles
/// @p indices list, in one group of the material @p material (an index into model.materials; -1: none), and a joint of that name that
/// holds the mesh where it was made.  Load it with Model::load(), write it with Model::write_file().  Returns the mesh's index.
/// Throws std::invalid_argument, the model as it was, for no vertices or no triangles, indices that are not threes or name no vertex,
/// a position that is not finite, a material the model has not, and a format without a position or with joints.
std::size_t add_geometry(ModelData &model, std::string const &name, GenericVertex::format_type format,
	std::vector<GenericVertex> const &vertices, std::vector<unsigned> const &indices, std::int64_t material = -1);

/// More of a mesh: @p vertices after those the mesh @p mesh of @p model has, and the triangles @p indices list over them (from 0) in
/// a group of their own, of @p material.  The mesh's morph targets move none of them.  Throws std::out_of_range for a mesh the model has not, std::invalid_argument for what
/// add_geometry() refuses, the model as it was.
void append_geometry(ModelData &model, std::size_t mesh, std::vector<GenericVertex> const &vertices, std::vector<unsigned> const &indices,
	std::int64_t material = -1);

/// The textures of a model, each once however many materials use it.
class TextureTable
{
public:
	/// The index of @p texture in the table, which it is added to on first sight; -1 for no texture.  Throws
	/// std::runtime_error for a texture that has no CPU copy to save.
	std::int64_t add(Texture *texture);
	std::vector<TextureData> const &textures() const { return textures_; }

private:
	std::vector<TextureData> textures_;
	std::unordered_map<Texture const *, std::int64_t> index_;
};

TextureData export_texture(Texture &texture);
/// A texture on @p renderer_ptr as @p serialized describes it; its CPU copy is kept when @p keep_cpu_copy.  Throws
/// std::runtime_error when the texels are not as many as the size, format and levels need.  Not @p send: written and not sent, for
/// Renderer::batch_upload_textures() to send with others.
std::shared_ptr<Texture> import_texture(TextureData const &serialized, std::shared_ptr<Renderer> const &renderer_ptr, bool keep_cpu_copy,
	bool send = true);
MaterialData export_material(Material const &material, TextureTable &textures);
std::shared_ptr<Material> import_material(MaterialData const &serialized, std::vector<std::shared_ptr<Texture>> const &textures, std::shared_ptr<Renderer> const &renderer_ptr);

}  // namespace edge
