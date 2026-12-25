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
/// 14: a sampler's keys are two arrays (SerializedSampler); 13: a mesh may be compact (SerializedMesh::compact).
constexpr std::uint32_t MODEL_BINARY_VERSION = 14U;

/// The vertex format a mesh's serialization type names (`static_mesh:<format>`, Mesh::serialization_type()).  Throws
/// std::runtime_error for a type that names none.
GenericVertex::format_type serialized_vertex_format(std::string const &serialization_type);
/// The components of @p vertices that @p format names, in the order of their bits, packed, vertex after vertex.
std::vector<std::uint8_t> pack_vertices(std::vector<GenericVertex> const &vertices, GenericVertex::format_type format);
/// pack_vertices() undone; the components @p format does not name are zero.  Throws std::runtime_error for bytes that are not
/// a whole number of vertices.
std::vector<GenericVertex> unpack_vertices(std::vector<std::uint8_t> const &bytes, GenericVertex::format_type format);

/// The vertices of @p format as a compact mesh's file has them (SerializedMesh::compact): their count (u32), then for each component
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
struct SerializedTexture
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
struct SerializedMaterial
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
struct SerializedTriangles
{
	std::int64_t material_index = -1;
	std::uint64_t minimal_vertex_index = 0;
	std::uint64_t vertices_count = 0;
	std::uint64_t first_index_offset = 0;
	std::uint64_t triangles_count = 0;
};

/// A level of detail of a mesh (add_lods()): groups over the mesh's own vertices and indices, in the order of the mesh's `triangles`.
struct SerializedLod
{
	float error = 0;                               // how far the level's surface may be from level 0's, in the mesh's units
	std::vector<SerializedTriangles> triangles;
};

struct SerializedCustomAttribute
{
	std::string name;
	unsigned components = 1;
	std::vector<float> values;
};

/// A mesh.  Its vertices are kept as the components its vertex format names (the one its serialization type names) and no
/// more, packed (pack_vertices()); so are its morph targets'.
struct SerializedMesh
{
	std::string serialization_type;       // Mesh::serialization_type(): "<kind>:<vertex format>"
	std::string id;
	std::string name;
	rove::matrix<4,4> bind_shape_matrix{};
	std::vector<rove::matrix<4,4>> inverted_bind_matrices;
	std::vector<std::uint64_t> joint_index_transform;      // (Mesh::joint_index_transform, as wide on every machine)
	std::vector<SerializedTriangles> triangles;
	std::vector<SerializedCustomAttribute> custom_attributes;
	std::optional<rove::aabb<3>> pose_bounds;    // a skinned mesh's (BasicAnimatedMesh::pose_bounds()), none for the others
	bool always_visible = false;
	/// The file has its vertices in 16 bits (pack_compact_vertices(): every float but the joint weights within half a step of its
	/// component's range in the mesh) and its joint indices and indices as narrow as they fit; written as compact_vertices() would
	/// leave them (13; a mesh of a model loaded and saved again is whole).
	bool compact = false;
	std::vector<GenericVertex> vertices;
	std::vector<unsigned> indices;
	std::vector<std::vector<GenericVertex>> morph_target_deltas;      // as many as the vertices, each
	std::vector<SerializedLod> lods;      // levels 1, 2, ... (level 0 is `triangles`); their indices follow the others' in `indices`
};

/// Makes @p mesh compact (SerializedMesh::compact): its vertices as reading its file gives them back (pack_compact_vertices(), unpacked),
/// its pose box (a skinned mesh's) grown by the most any vertex moved.  Once is as twice.  Throws std::invalid_argument for a float
/// that is not a number or is infinite, the mesh as it was.
void compact_vertices(SerializedMesh &mesh);

struct SerializedJointTransform
{
	std::string sid;
	rove::matrix<4,4> matrix{};
};

struct SerializedJoint
{
	std::uint64_t index = 0;
	std::string id;
	std::string name;
	std::int64_t parent_index = -1;
	std::vector<std::int64_t> child_indices;      // in the order Joint::childs has them
	std::int64_t mesh_index = -1;
	rove::matrix<4,4> matrix{};
	std::vector<SerializedJointTransform> transforms;
};

/// The numbers of a key: translation xyz, rotation xyzw, scale xyz.
constexpr std::size_t SERIALIZED_KEY_VALUES = 10;

/// What a clip writes to a joint's transform with this sid: its keys as two arrays, each read in one copy.
struct SerializedSampler
{
	std::int64_t joint_index = -1;
	std::string sid;
	std::vector<float> times;             // a key's time each
	std::vector<float> values;            // SERIALIZED_KEY_VALUES a key, one key after another: as many as the times hold keys
};

struct SerializedAnimation
{
	std::string name;
	std::vector<SerializedSampler> samplers;
};

struct SerializedModel
{
	std::uint32_t magic = MODEL_BINARY_MAGIC;
	std::uint32_t version = MODEL_BINARY_VERSION;
	/// What made the file: the pipeline_hash() of the edge that wrote it, and how it was made, the converter's options as
	/// convert_gltf_to_edge() spells them (none for a model saved by Model::save_to_file()).
	std::string pipeline;
	std::string options;
	std::vector<SerializedTexture> textures;
	std::vector<SerializedMaterial> materials;
	std::vector<SerializedMesh> meshes;
	std::vector<SerializedJoint> joints;
	std::vector<SerializedAnimation> animations;
};

/// The textures of a model, each once however many materials use it.
class TextureTable
{
public:
	/// The index of @p texture in the table, which it is added to on first sight; -1 for no texture.  Throws
	/// std::runtime_error for a texture that has no CPU copy to save.
	std::int64_t add(Texture *texture);
	std::vector<SerializedTexture> const &textures() const { return textures_; }

private:
	std::vector<SerializedTexture> textures_;
	std::unordered_map<Texture const *, std::int64_t> index_;
};

SerializedTexture export_texture(Texture &texture);
/// A texture on @p renderer_ptr as @p serialized describes it; its CPU copy is kept when @p keep_cpu_copy.  Throws
/// std::runtime_error when the texels are not as many as the size, format and levels need.  Not @p send: written and not sent, for
/// Renderer::batch_upload_textures() to send with others.
std::shared_ptr<Texture> import_texture(SerializedTexture const &serialized, std::shared_ptr<Renderer> const &renderer_ptr, bool keep_cpu_copy,
	bool send = true);
SerializedMaterial export_material(Material const &material, TextureTable &textures);
std::shared_ptr<Material> import_material(SerializedMaterial const &serialized, std::vector<std::shared_ptr<Texture>> const &textures, std::shared_ptr<Renderer> const &renderer_ptr);

}  // namespace edge
