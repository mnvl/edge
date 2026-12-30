// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#include "model_data.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>

#include "pixel.h"
#include "renderer.h"
#include "texture.h"

namespace edge {

namespace
{

/// A GenericVertex component: its format bit, where it is in the vertex and how long.
struct VertexComponent
{
	GenericVertex::format_type bit;
	std::size_t offset;
	std::size_t size;
};

#define EDGE_VERTEX_COMPONENT(bit, member) VertexComponent{GenericVertex::bit, offsetof(GenericVertex, member), sizeof(GenericVertex::member)}
/// In the order of their bits, which is the order a packed vertex has them in.
std::array<VertexComponent, 9> const VERTEX_COMPONENTS = {
	EDGE_VERTEX_COMPONENT(FORMAT_POSITION, position),
	EDGE_VERTEX_COMPONENT(FORMAT_TANGENT, tangent),
	EDGE_VERTEX_COMPONENT(FORMAT_BINORMAL, binormal),
	EDGE_VERTEX_COMPONENT(FORMAT_NORMAL, normal),
	EDGE_VERTEX_COMPONENT(FORMAT_JOINT_INDICES, joints),
	EDGE_VERTEX_COMPONENT(FORMAT_JOINT_WEIGHTS, weights),
	EDGE_VERTEX_COMPONENT(FORMAT_TEXCOORDS, texcoords),
	EDGE_VERTEX_COMPONENT(FORMAT_TEXTURE_BLEND_WEIGHTS, texture_blend_weights),
	EDGE_VERTEX_COMPONENT(FORMAT_COLOR, color),
};
#undef EDGE_VERTEX_COMPONENT

std::size_t packed_vertex_size(GenericVertex::format_type format)
{
	std::size_t size = 0;
	for (VertexComponent const &component : VERTEX_COMPONENTS)
	{
		if (format & component.bit)
		{
			size += component.size;
		}
	}
	return size;
}

/// The bytes of a texture's CPU copy: level 0, or every level the texture was given.
size_t texels_size(int width, int height, PixelFormat pixel_format, int provided_mip_levels)
{
	return Texture::levels_size(width, height, pixel_format, std::max(1, provided_mip_levels));
}

}

GenericVertex::format_type serialized_vertex_format(std::string const &serialization_type)
{
	GenericVertex::format_type known = 0;
	for (VertexComponent const &component : VERTEX_COMPONENTS)
	{
		known |= component.bit;
	}
	std::size_t const colon = serialization_type.rfind(':');
	char const *const end = serialization_type.data() + serialization_type.size();
	GenericVertex::format_type format = 0;
	auto const parsed = colon == std::string::npos ? std::from_chars_result{nullptr, std::errc::invalid_argument}
		: std::from_chars(serialization_type.data() + colon + 1, end, format);
	if (parsed.ec != std::errc() || parsed.ptr != end || format == 0 || (format & ~known) != 0)
	{
		throw std::runtime_error("mesh type '" + serialization_type + "' names no vertex format");
	}
	return format;
}

std::vector<std::uint8_t> pack_vertices(std::vector<GenericVertex> const &vertices, GenericVertex::format_type format)
{
	std::vector<std::uint8_t> bytes(vertices.size() * packed_vertex_size(format));
	std::uint8_t *out = bytes.data();
	for (GenericVertex const &vertex : vertices)
	{
		for (VertexComponent const &component : VERTEX_COMPONENTS)
		{
			if (format & component.bit)
			{
				std::memcpy(out, reinterpret_cast<std::uint8_t const *>(&vertex) + component.offset, component.size);
				out += component.size;
			}
		}
	}
	return bytes;
}

std::vector<GenericVertex> unpack_vertices(std::vector<std::uint8_t> const &bytes, GenericVertex::format_type format)
{
	std::size_t const size = packed_vertex_size(format);
	if (bytes.size() % size != 0)
	{
		throw std::runtime_error(std::to_string(bytes.size()) + " bytes of vertices of " + std::to_string(size) + " bytes each");
	}
	std::vector<GenericVertex> vertices(bytes.size() / size);
	std::memset(static_cast<void *>(vertices.data()), 0, vertices.size() * sizeof(GenericVertex));
	std::uint8_t const *in = bytes.data();
	for (GenericVertex &vertex : vertices)
	{
		for (VertexComponent const &component : VERTEX_COMPONENTS)
		{
			if (format & component.bit)
			{
				std::memcpy(reinterpret_cast<std::uint8_t *>(&vertex) + component.offset, in, component.size);
				in += component.size;
			}
		}
	}
	return vertices;
}

namespace
{

constexpr std::uint16_t COMPACT_MOST = 65535;          // a compact float's u16 at the most of its range

static_assert(sizeof(GenericVertex::position) == 3 * sizeof(float) && sizeof(GenericVertex::weights) == 8 * sizeof(float) &&
	sizeof(GenericVertex::joints) == 8 * sizeof(std::uint32_t), "a vertex's components are floats and 32-bit joints");

/// A compact float: @p q's share of the way from @p lo to @p hi (0 @p lo and COMPACT_MOST @p hi exactly).
float compact_float(float lo, float hi, std::uint16_t q)
{
	float const t = float(q) / float(COMPACT_MOST);
	float const from = lo * (1 - t);          // (two statements: no fused multiply-add, the same bits on every machine that rounds as IEEE)
	float const to = hi * t;
	return from + to;
}

/// @p v (of @p lo .. @p hi) as a compact float's u16: the nearest share of the way.
std::uint16_t compact_share(float lo, float hi, float v)
{
	if (!(hi > lo))
	{
		return 0;
	}
	long const q = std::lround(double(v - lo) / double(hi - lo) * COMPACT_MOST);
	if (q < 0 || q > COMPACT_MOST)
	{
		throw std::logic_error("a compact float of " + std::to_string(v) + " out of " + std::to_string(lo) + " .. " + std::to_string(hi));
	}
	return std::uint16_t(q);
}

template <class T>
void put(std::vector<std::uint8_t> &out, T v)
{
	std::uint8_t bytes[sizeof(T)];
	std::memcpy(bytes, &v, sizeof(T));
	out.insert(out.end(), bytes, bytes + sizeof(T));
}

/// Takes values off compact bytes, refusing to read past their end.
struct CompactReader
{
	std::vector<std::uint8_t> const &bytes;
	char const *what;
	std::size_t at = 0;

	template <class T>
	T take()
	{
		if (bytes.size() - at < sizeof(T))
		{
			throw std::runtime_error(std::string(what) + " cut short");
		}
		T v;
		std::memcpy(&v, bytes.data() + at, sizeof(T));
		at += sizeof(T);
		return v;
	}
	void finish() const
	{
		if (at != bytes.size())
		{
			throw std::runtime_error(std::string(what) + ": " + std::to_string(bytes.size() - at) + " bytes more than they hold");
		}
	}
};

float float_of(GenericVertex const &vertex, VertexComponent const &component, std::size_t k)
{
	float f;
	std::memcpy(&f, reinterpret_cast<std::uint8_t const *>(&vertex) + component.offset + k * sizeof(float), sizeof f);
	return f;
}

void set_float(GenericVertex &vertex, VertexComponent const &component, std::size_t k, float f)
{
	std::memcpy(reinterpret_cast<std::uint8_t *>(&vertex) + component.offset + k * sizeof(float), &f, sizeof f);
}

}

std::vector<std::uint8_t> pack_compact_vertices(std::vector<GenericVertex> const &vertices, GenericVertex::format_type format)
{
	if (vertices.size() > std::numeric_limits<std::uint32_t>::max())
	{
		throw std::invalid_argument(std::to_string(vertices.size()) + " vertices, more than a compact mesh counts");
	}
	std::vector<std::uint8_t> out;
	put(out, std::uint32_t(vertices.size()));
	for (VertexComponent const &component : VERTEX_COMPONENTS)
	{
		if (!(format & component.bit))
		{
			continue;
		}
		if (component.bit == GenericVertex::FORMAT_JOINT_INDICES)
		{
			unsigned most = 0;
			for (GenericVertex const &v : vertices)
			{
				for (int k = 0; k < 8; ++k)
				{
					most = std::max(most, unsigned(v.joints[k]));
				}
			}
			std::uint8_t const width = most < 256 ? 1 : most < 65536 ? 2 : 4;
			put(out, width);
			for (int k = 0; k < 8; ++k)
			{
				for (GenericVertex const &v : vertices)
				{
					std::uint32_t const j = v.joints[k];
					std::uint8_t bytes[4];
					std::memcpy(bytes, &j, 4);
					out.insert(out.end(), bytes, bytes + width);          // (little-endian: its low bytes)
				}
			}
			continue;
		}
		std::size_t const floats = component.size / sizeof(float);
		for (std::size_t k = 0; k < floats; ++k)
		{
			float lo = 0, hi = 0;
			for (std::size_t i = 0; i < vertices.size(); ++i)
			{
				float const f = float_of(vertices[i], component, k);
				if (!std::isfinite(f))
				{
					throw std::invalid_argument("vertex " + std::to_string(i) + " has a float of " + std::to_string(f) + ": a compact mesh's are numbers");
				}
				lo = i == 0 ? f : std::min(lo, f), hi = i == 0 ? f : std::max(hi, f);
			}
			if (component.bit == GenericVertex::FORMAT_JOINT_WEIGHTS)
			{
				for (GenericVertex const &v : vertices)
				{
					put(out, float_of(v, component, k));          // (as they are: they sum to one)
				}
				continue;
			}
			put(out, lo);
			put(out, hi);
			for (GenericVertex const &v : vertices)
			{
				put(out, compact_share(lo, hi, float_of(v, component, k)));
			}
		}
	}
	return out;
}

std::vector<GenericVertex> unpack_compact_vertices(std::vector<std::uint8_t> const &bytes, GenericVertex::format_type format)
{
	CompactReader in{bytes, "compact vertices"};
	std::size_t const count = in.take<std::uint32_t>();
	std::size_t least = 0;          // (bytes a vertex takes at the least)
	for (VertexComponent const &component : VERTEX_COMPONENTS)
	{
		if (format & component.bit)
		{
			least += component.bit == GenericVertex::FORMAT_JOINT_INDICES ? 8 : component.bit == GenericVertex::FORMAT_JOINT_WEIGHTS ? component.size
				: component.size / 2;
		}
	}
	if (least == 0 || count > (bytes.size() - in.at) / least)
	{
		throw std::runtime_error("compact vertices: a count of " + std::to_string(count) + " the bytes have no room for");
	}
	std::vector<GenericVertex> vertices(count);
	std::memset(static_cast<void *>(vertices.data()), 0, vertices.size() * sizeof(GenericVertex));
	for (VertexComponent const &component : VERTEX_COMPONENTS)
	{
		if (!(format & component.bit))
		{
			continue;
		}
		if (component.bit == GenericVertex::FORMAT_JOINT_INDICES)
		{
			std::uint8_t const width = in.take<std::uint8_t>();
			if (width != 1 && width != 2 && width != 4)
			{
				throw std::runtime_error("compact vertices: joint indices " + std::to_string(int(width)) + " bytes wide");
			}
			for (int k = 0; k < 8; ++k)
			{
				for (GenericVertex &v : vertices)
				{
					v.joints[k] = width == 1 ? in.take<std::uint8_t>() : width == 2 ? in.take<std::uint16_t>() : in.take<std::uint32_t>();
				}
			}
			continue;
		}
		std::size_t const floats = component.size / sizeof(float);
		for (std::size_t k = 0; k < floats; ++k)
		{
			if (component.bit == GenericVertex::FORMAT_JOINT_WEIGHTS)
			{
				for (GenericVertex &v : vertices)
				{
					set_float(v, component, k, in.take<float>());
				}
				continue;
			}
			float const lo = in.take<float>(), hi = in.take<float>();
			if (!std::isfinite(lo) || !std::isfinite(hi) || !(lo <= hi))
			{
				throw std::runtime_error("compact vertices: a range of " + std::to_string(lo) + " .. " + std::to_string(hi));
			}
			for (GenericVertex &v : vertices)
			{
				set_float(v, component, k, compact_float(lo, hi, in.take<std::uint16_t>()));
			}
		}
	}
	in.finish();
	return vertices;
}

std::vector<std::uint8_t> pack_compact_indices(std::vector<unsigned> const &indices)
{
	std::uint8_t const width = std::all_of(indices.begin(), indices.end(), [](unsigned i) { return i < 65536; }) ? 2 : 4;
	std::vector<std::uint8_t> out;
	put(out, width);
	for (unsigned const i : indices)
	{
		if (width == 2)
		{
			put(out, std::uint16_t(i));
		}
		else
		{
			put(out, std::uint32_t(i));
		}
	}
	return out;
}

std::vector<unsigned> unpack_compact_indices(std::vector<std::uint8_t> const &bytes, std::size_t vertices)
{
	CompactReader in{bytes, "compact indices"};
	std::uint8_t const width = in.take<std::uint8_t>();
	if (width != 2 && width != 4)
	{
		throw std::runtime_error("compact indices " + std::to_string(int(width)) + " bytes wide");
	}
	if ((bytes.size() - in.at) % width != 0)
	{
		throw std::runtime_error("compact indices: " + std::to_string(bytes.size() - in.at) + " bytes, not a whole number of indices");
	}
	std::vector<unsigned> indices((bytes.size() - in.at) / width);
	for (unsigned &i : indices)
	{
		i = width == 2 ? in.take<std::uint16_t>() : in.take<std::uint32_t>();
		if (i >= vertices)
		{
			throw std::runtime_error("compact indices: an index " + std::to_string(i) + " of " + std::to_string(vertices) + " vertices");
		}
	}
	return indices;
}

void compact_vertices(MeshData &mesh)
{
	GenericVertex::format_type const format = serialized_vertex_format(mesh.serialization_type);
	std::vector<GenericVertex> vertices = unpack_compact_vertices(pack_compact_vertices(mesh.vertices, format), format);
	float moved = 0;
	for (std::size_t i = 0; i < vertices.size(); ++i)
	{
		moved = std::max(moved, float((vertices[i].position - mesh.vertices[i].position).length()));
	}
	if (mesh.pose_bounds && moved > 0)
	{
		rove::vec<3> const pad(moved, moved, moved);          // (a joint that moves it and turns it moves it as far)
		mesh.pose_bounds = rove::aabb<3>(mesh.pose_bounds->lo - pad, mesh.pose_bounds->hi + pad);
	}
	mesh.vertices = std::move(vertices);
	mesh.compact = true;
}

TextureData export_texture(Texture &texture)
{
	TextureData result;
	result.filename = texture.filename();
	result.width = texture.width();
	result.height = texture.height();
	result.pixel_format = texture.pixel_format();
	TextureUsage const &usage = texture.usage();
	result.srgb = usage.srgb;
	result.mipmaps = usage.mipmaps;
	result.provided_mip_levels = usage.provided_mip_levels;

	Mapping<Texture const> texels;
	try
	{
		texture.download();
		texels = std::as_const(texture).read();
	}
	catch (std::logic_error const &e)
	{
		throw std::runtime_error("texture '" + result.filename + "' has no CPU copy to save (load its model with the CPU copy kept): " + e.what());
	}
	result.pixels.resize(texels_size(result.width, result.height, result.pixel_format, result.provided_mip_levels));
	std::memcpy(result.pixels.data(), texels.data(), result.pixels.size());
	return result;
}

std::shared_ptr<Texture> import_texture(TextureData const &serialized, std::shared_ptr<Renderer> const &renderer_ptr, bool keep_cpu_copy, bool send)
{
	if (serialized.width <= 0 || serialized.height <= 0)
	{
		throw std::runtime_error("texture '" + serialized.filename + "' is " + std::to_string(serialized.width) + "x" + std::to_string(serialized.height));
	}
	// (before anything adds up that many levels: a count from a file is any number)
	int full_levels = 1;
	for (int size = std::max(serialized.width, serialized.height); size > 1; size /= 2)
		++full_levels;
	if (serialized.provided_mip_levels < 0 || serialized.provided_mip_levels > full_levels)
	{
		throw std::runtime_error("texture '" + serialized.filename + "' has " + std::to_string(serialized.provided_mip_levels) + " mip levels for " +
			std::to_string(serialized.width) + "x" + std::to_string(serialized.height));
	}
	size_t const need = texels_size(serialized.width, serialized.height, serialized.pixel_format, serialized.provided_mip_levels);
	if (serialized.pixels.size() != need)
	{
		throw std::runtime_error("texture '" + serialized.filename + "' has " + std::to_string(serialized.pixels.size()) + " bytes of texels, " +
			std::to_string(need) + " needed");
	}
	TextureUsage usage;
	usage.srgb = serialized.srgb;
	usage.mipmaps = serialized.mipmaps;
	usage.keep_cpu_copy = keep_cpu_copy;
	usage.provided_mip_levels = serialized.provided_mip_levels;
	std::shared_ptr<Texture> texture = renderer_ptr->create_texture(serialized.width, serialized.height, serialized.pixel_format, usage);
	auto texels = texture->write(Contents::DISCARD);
	std::memcpy(texels.data(), serialized.pixels.data(), need);
	if (send)
		texels.unmap();
	else
		texels.release();
	texture->set_filename(serialized.filename);
	return texture;
}

std::int64_t TextureTable::add(Texture *texture)
{
	if (!texture)
	{
		return -1;
	}
	auto const [at, added] = index_.emplace(texture, std::int64_t(textures_.size()));
	if (added)
	{
		textures_.push_back(export_texture(*texture));
	}
	return at->second;
}

MaterialData export_material(Material const &material, TextureTable &textures)
{
	MaterialData result;
	result.name = material.name();
	result.cull_mode = static_cast<int>(material.cull_mode());
	result.zwrite_enabled = material.zwrite_enabled();
	result.alpha_blend_enabled = material.alpha_blend_enabled();
	result.preserve_destination_alpha = material.preserve_destination_alpha();
	result.src_blend_mode = static_cast<int>(material.src_blend_mode());
	result.dest_blend_mode = static_cast<int>(material.dest_blend_mode());
	for (std::size_t i = 0; i < Material::EXTRA_PARAMETERS_COUNT; ++i)
	{
		result.extra_parameters[i] = material.extra_parameter(i);
	}
	result.base_color_factor = material.base_color_factor();
	result.metallic_factor = material.metallic_factor();
	result.roughness_factor = material.roughness_factor();
	result.emissive_factor = material.emissive_factor();
	result.alpha_cutoff = material.alpha_cutoff();
	result.normal_scale = material.normal_scale();
	result.occlusion = material.occlusion();
	result.occlusion_strength = material.occlusion_strength();
	for (std::size_t i = 0; i < material.diffuse_textures_count(); ++i)
	{
		result.diffuse_textures.push_back(textures.add(material.diffuse_texture(i).get()));
	}
	result.texture_blending_weights = textures.add(material.texture_blending_weights_texture().get());
	result.normal_map = textures.add(material.normal_map_texture().get());
	result.metallic_roughness = textures.add(material.metallic_roughness_texture().get());
	result.emissive = textures.add(material.emissive_texture().get());
	return result;
}

std::shared_ptr<Material> import_material(MaterialData const &serialized, std::vector<std::shared_ptr<Texture>> const &textures, std::shared_ptr<Renderer> const &renderer_ptr)
{
	auto const texture = [&](std::int64_t index) -> std::shared_ptr<Texture> {
		if (index < 0)
		{
			return std::shared_ptr<Texture>();
		}
		if (size_t(index) >= textures.size())
		{
			throw std::runtime_error("material '" + serialized.name + "' uses texture " + std::to_string(index) + " of " + std::to_string(textures.size()));
		}
		return textures[size_t(index)];
	};

	// (before they reach a pipeline: an enum from a file is any number)
	if (serialized.cull_mode < 0 || serialized.cull_mode > static_cast<int>(Material::CullMode::NONE))
		throw std::runtime_error("material '" + serialized.name + "' has cull mode " + std::to_string(serialized.cull_mode));
	int const last_blend_mode = static_cast<int>(Material::BlendMode::INV_DEST_ALPHA);
	if (serialized.src_blend_mode < 0 || serialized.src_blend_mode > last_blend_mode ||
		serialized.dest_blend_mode < 0 || serialized.dest_blend_mode > last_blend_mode)
	{
		throw std::runtime_error("material '" + serialized.name + "' has blend modes " + std::to_string(serialized.src_blend_mode) + " and " +
			std::to_string(serialized.dest_blend_mode));
	}

	std::shared_ptr<Material> material_ptr = renderer_ptr->create_material();
	material_ptr->set_name(serialized.name);
	material_ptr->set_cull_mode(static_cast<Material::CullMode>(serialized.cull_mode));
	material_ptr->set_zwrite_enabled(serialized.zwrite_enabled);
	material_ptr->set_alpha_blend_enabled(serialized.alpha_blend_enabled);
	material_ptr->set_preserve_destination_alpha(serialized.preserve_destination_alpha);
	material_ptr->set_src_blend_mode(static_cast<Material::BlendMode>(serialized.src_blend_mode));
	material_ptr->set_dest_blend_mode(static_cast<Material::BlendMode>(serialized.dest_blend_mode));
	for (std::size_t i = 0; i < Material::EXTRA_PARAMETERS_COUNT; ++i)
	{
		material_ptr->set_extra_parameter(i, serialized.extra_parameters[i]);
	}
	material_ptr->set_base_color_factor(serialized.base_color_factor);
	material_ptr->set_metallic_factor(serialized.metallic_factor);
	material_ptr->set_roughness_factor(serialized.roughness_factor);
	material_ptr->set_emissive_factor(serialized.emissive_factor);
	material_ptr->set_alpha_cutoff(serialized.alpha_cutoff);
	material_ptr->set_normal_scale(serialized.normal_scale);
	if (serialized.occlusion && serialized.metallic_roughness < 0)
	{
		throw std::runtime_error("material '" + serialized.name + "' has occlusion and no metallic-roughness texture to hold it");
	}
	material_ptr->set_occlusion(serialized.occlusion);
	try
	{
		material_ptr->set_occlusion_strength(serialized.occlusion_strength);      // (the material says what a strength may be)
	}
	catch (std::invalid_argument const &e)
	{
		throw std::runtime_error(e.what());
	}
	for (std::size_t i = 0; i < serialized.diffuse_textures.size(); ++i)
	{
		material_ptr->set_diffuse_texture(texture(serialized.diffuse_textures[i]), i);
	}
	material_ptr->set_texture_blending_weights_texture(texture(serialized.texture_blending_weights));
	material_ptr->set_normal_map_texture(texture(serialized.normal_map));
	material_ptr->set_metallic_roughness_texture(texture(serialized.metallic_roughness));
	material_ptr->set_emissive_texture(texture(serialized.emissive));
	return material_ptr;
}

std::string static_mesh_type(GenericVertex::format_type format)
{
	return "static_mesh:" + std::to_string(static_cast<unsigned>(format));
}

namespace
{

/// What add_geometry() and append_geometry() refuse of the triangles of a mesh: std::invalid_argument.
void check_geometry(ModelData const &model, std::vector<GenericVertex> const &vertices, std::vector<unsigned> const &indices, std::int64_t material)
{
	if (vertices.empty() || indices.empty())
		throw std::invalid_argument("geometry of " + std::to_string(vertices.size()) + " vertices and " + std::to_string(indices.size()) + " indices");
	if (indices.size() % 3 != 0)
		throw std::invalid_argument(std::to_string(indices.size()) + " indices are not triangles");
	for (unsigned const index : indices)
		if (index >= vertices.size())
			throw std::invalid_argument("index " + std::to_string(index) + " of " + std::to_string(vertices.size()) + " vertices");
	for (GenericVertex const &vertex : vertices)
		if (!rove::is_finite(vertex.position))
			throw std::invalid_argument("a vertex position that is not finite");
	if (material < -1 || (material >= 0 && static_cast<std::uint64_t>(material) >= model.materials.size()))
		throw std::invalid_argument("material " + std::to_string(material) + " of a model of " + std::to_string(model.materials.size()));
}

/// The group of the triangles @p indices list, which follow @p vertex_offset vertices and @p index_offset indices: of the vertices from
/// the least it names to the most.
TrianglesData triangles_group(std::size_t vertex_offset, std::size_t index_offset, std::vector<unsigned> const &indices, std::int64_t material)
{
	auto const [least, most] = std::minmax_element(indices.begin(), indices.end());
	TrianglesData group;
	group.material_index = material;
	group.minimal_vertex_index = vertex_offset + *least;
	group.vertices_count = *most - *least + 1;
	group.first_index_offset = index_offset;
	group.triangles_count = indices.size() / 3;
	return group;
}

}

std::size_t add_geometry(ModelData &model, std::string const &name, GenericVertex::format_type format,
	std::vector<GenericVertex> const &vertices, std::vector<unsigned> const &indices, std::int64_t material)
{
	if (!(format & GenericVertex::FORMAT_POSITION))
		throw std::invalid_argument("a mesh of " + format_components_string(format) + ": no position");
	if (format & (GenericVertex::FORMAT_JOINT_INDICES | GenericVertex::FORMAT_JOINT_WEIGHTS))
		throw std::invalid_argument("a mesh of " + format_components_string(format) + ": a mesh made by hand has no skin");
	check_geometry(model, vertices, indices, material);

	MeshData mesh;
	mesh.serialization_type = static_mesh_type(format);
	mesh.id = name;
	mesh.name = name;
	mesh.bind_shape_matrix.identity();
	mesh.vertices = vertices;
	mesh.indices = indices;
	mesh.triangles.push_back(triangles_group(0, 0, indices, material));

	JointData joint;
	joint.index = model.joints.size();
	joint.id = name;
	joint.name = name;
	joint.mesh_index = static_cast<std::int64_t>(model.meshes.size());
	joint.matrix.identity();

	model.meshes.push_back(std::move(mesh));
	model.joints.push_back(std::move(joint));
	return model.meshes.size() - 1;
}

void append_geometry(ModelData &model, std::size_t mesh_index, std::vector<GenericVertex> const &vertices, std::vector<unsigned> const &indices,
	std::int64_t material)
{
	MeshData &mesh = model.meshes.at(mesh_index);
	check_geometry(model, vertices, indices, material);
	std::size_t const vertex_offset = mesh.vertices.size(), index_offset = mesh.indices.size();
	if (vertex_offset + vertices.size() > std::numeric_limits<unsigned>::max())
		throw std::invalid_argument("a mesh of more vertices than an index names");
	mesh.triangles.push_back(triangles_group(vertex_offset, index_offset, indices, material));
	mesh.vertices.insert(mesh.vertices.end(), vertices.begin(), vertices.end());
	for (std::vector<GenericVertex> &target : mesh.morph_target_deltas)          // (no target moves the new vertices)
		target.resize(mesh.vertices.size(), GenericVertex{});
	for (unsigned const index : indices)
		mesh.indices.push_back(index + static_cast<unsigned>(vertex_offset));
}

}  // namespace edge
