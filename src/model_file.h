// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#pragma once

// How a .edge file is laid out: the structures of model_data.h, field after field in the order written here, with nothing between
// them.  edge's own, and its tests': no public header includes this (Model::read_file() and write_file() read and write the file).
//
//   a number            its bytes, little-endian, as wide as its type (the file's numbers are of fixed widths, never size_t's)
//   true or false       a byte, 0 or 1
//   an enum             the number under it
//   a text              its length (u64), then its bytes
//   a list              its length (u64), then its elements; a list of numbers is their bytes one after another
//   an array            its elements (its length is the type's)
//   an optional         whether it is there (true or false), then it if it is
//   a vector, a matrix  its floats (a matrix column by column); a box its least corner, then its most
//
// The order of the fields is the file's; a change is a new MODEL_BINARY_VERSION, and a file is read by the edge that wrote it.

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include <rove/aabb.h>
#include <rove/matrix.h>
#include <rove/vec.h>

#include "model_data.h"

namespace edge {

static_assert(std::endian::native == std::endian::little, "a .edge file's numbers are little-endian, written as the machine has them");

/// What reading a file's bytes throws when they are not a model's: cut short, a length with no room for it, a byte that is no bool.
class ModelFileDamaged: public std::runtime_error
{
public:
	using std::runtime_error::runtime_error;
};

template <class T> concept file_number = (std::is_arithmetic_v<T> && !std::is_same_v<T, bool>) || std::is_enum_v<T>;

/// The bytes of a file, written value after value: writer(a, b, c).
class ModelFileWriter
{
public:
	static constexpr bool reads = false;

	template <class... T> void operator()(T const &...values) { (put(values), ...); }
	std::string const &bytes() const { return bytes_; }

private:
	std::string bytes_;

	void raw(void const *data, std::size_t size) { bytes_.append(static_cast<char const *>(data), size); }

	template <file_number T> void put(T const &value) { raw(&value, sizeof(T)); }
	void put(bool const &value) { bytes_.push_back(value ? 1 : 0); }
	void put(std::string const &value)
	{
		put(std::uint64_t(value.size()));
		raw(value.data(), value.size());
	}
	template <class T> void put(std::vector<T> const &list)
	{
		put(std::uint64_t(list.size()));
		if constexpr (file_number<T>)
			raw(list.data(), list.size() * sizeof(T));
		else
			for (T const &element : list)
				put(element);
	}
	template <class T, std::size_t N> void put(std::array<T, N> const &array)
	{
		for (T const &element : array)
			put(element);
	}
	template <class T> void put(std::optional<T> const &value)
	{
		put(value.has_value());
		if (value)
			put(*value);
	}
	template <int N, class T, class S> void put(rove::vec<N, T, S> const &v) { raw(v.i, sizeof(T) * N); }
	void put(rove::matrix<4,4> const &m) { raw(m.ij, sizeof(m.ij)); }
	void put(rove::aabb<3> const &box) { (*this)(box.lo, box.hi); }
	/// A structure: its fields, as file_fields() or file_save() lists them.
	template <class T> requires std::is_class_v<T> void put(T const &value);
};

/// The values of a file's bytes, read in the order they were written: reader(a, b, c).  It knows how many bytes are left: a length
/// that has no room in them is damage, refused before anything that long is allocated (every element of every list takes a byte at
/// least).  Throws ModelFileDamaged.
class ModelFileReader
{
public:
	static constexpr bool reads = true;

	ModelFileReader(char const *data, std::size_t size): data_(data), left_(size) {}

	template <class... T> void operator()(T &...values) { (get(values), ...); }
	std::size_t left() const { return left_; }

private:
	char const *data_;
	std::size_t left_;

	void raw(void *destination, std::size_t size)
	{
		if (size > left_)
			throw ModelFileDamaged("damaged: " + std::to_string(size) + " bytes wanted where " + std::to_string(left_) + " are left");
		if (size != 0)      // (an empty vector's data() may be null, which memcpy may not be given)
			std::memcpy(destination, data_, size);
		data_ += size;
		left_ -= size;
	}
	/// A length of elements of @p element_size bytes at least, which the bytes left have room for.
	std::size_t length(std::size_t element_size)
	{
		std::uint64_t size = 0;
		get(size);
		if (size > left_ / element_size)
			throw ModelFileDamaged("damaged: a length of " + std::to_string(size) + " where " + std::to_string(left_) + " bytes are left");
		return static_cast<std::size_t>(size);
	}

	template <file_number T> void get(T &value) { raw(&value, sizeof(T)); }
	// (a bool whose byte is neither 0 nor 1 is undefined behaviour to read as one, and a file may hold any byte)
	void get(bool &value)
	{
		std::uint8_t byte = 0;
		raw(&byte, 1);
		if (byte > 1)
			throw ModelFileDamaged("damaged: a true or false of " + std::to_string(byte));
		value = byte != 0;
	}
	void get(std::string &value)
	{
		value.resize(length(1));
		raw(value.data(), value.size());
	}
	template <class T> void get(std::vector<T> &list)
	{
		if constexpr (file_number<T>)
		{
			list.resize(length(sizeof(T)));
			raw(list.data(), list.size() * sizeof(T));
		}
		else
		{
			list.clear();
			list.resize(length(1));
			for (T &element : list)
				get(element);
		}
	}
	template <class T, std::size_t N> void get(std::array<T, N> &array)
	{
		for (T &element : array)
			get(element);
	}
	template <class T> void get(std::optional<T> &value)
	{
		bool there = false;
		get(there);
		if (there)
			get(value.emplace());
		else
			value.reset();
	}
	template <int N, class T, class S> void get(rove::vec<N, T, S> &v) { raw(v.i, sizeof(T) * N); }
	void get(rove::matrix<4,4> &m) { raw(m.ij, sizeof(m.ij)); }
	void get(rove::aabb<3> &box) { (*this)(box.lo, box.hi); }
	template <class T> requires std::is_class_v<T> void get(T &value);
};

// The structures, field by field: file_fields(file, structure) lists a structure's fields to a writer or a reader, in the file's order.

template <class File> void file_fields(File &file, TextureData &t)
{
	file(t.filename, t.width, t.height, t.pixel_format, t.srgb, t.mipmaps, t.provided_mip_levels, t.pixels);
}

template <class File> void file_fields(File &file, MaterialData &m)
{
	file(m.name, m.cull_mode, m.zwrite_enabled, m.alpha_blend_enabled, m.preserve_destination_alpha, m.src_blend_mode,
		m.dest_blend_mode, m.extra_parameters, m.base_color_factor, m.metallic_factor, m.roughness_factor, m.emissive_factor,
		m.alpha_cutoff, m.normal_scale, m.diffuse_textures, m.texture_blending_weights, m.normal_map, m.metallic_roughness, m.emissive,
		m.occlusion, m.occlusion_strength);
}

template <class File> void file_fields(File &file, TrianglesData &t)
{
	file(t.material_index, t.minimal_vertex_index, t.vertices_count, t.first_index_offset, t.triangles_count);
}

template <class File> void file_fields(File &file, LodData &lod)
{
	file(lod.error, lod.triangles);
}

template <class File> void file_fields(File &file, CustomAttributeData &a)
{
	file(a.name, a.components, a.values);
}

// (a mesh's vertices and morph targets are in the file as the components its vertex format names, packed: pack_vertices(); a compact
// mesh's vertices and indices as pack_compact_vertices() and pack_compact_indices() make them)
template <class File> void file_fields(File &file, MeshData &m)
{
	file(m.serialization_type, m.id, m.name, m.bind_shape_matrix, m.inverted_bind_matrices, m.joint_index_transform, m.triangles,
		m.custom_attributes, m.pose_bounds, m.always_visible, m.compact);
	GenericVertex::format_type const format = serialized_vertex_format(m.serialization_type);
	std::vector<std::uint8_t> vertices, compact_indices;
	std::vector<std::vector<std::uint8_t>> deltas;
	if constexpr (!File::reads)
	{
		vertices = m.compact ? pack_compact_vertices(m.vertices, format) : pack_vertices(m.vertices, format);
		if (m.compact)
			compact_indices = pack_compact_indices(m.indices);
		for (std::vector<GenericVertex> const &target : m.morph_target_deltas)
			deltas.push_back(pack_vertices(target, format));
	}
	file(vertices);
	if (m.compact)
		file(compact_indices);
	else
		file(m.indices);
	file(deltas, m.lods);
	if constexpr (File::reads)
	{
		m.vertices = m.compact ? unpack_compact_vertices(vertices, format) : unpack_vertices(vertices, format);
		if (m.compact)
			m.indices = unpack_compact_indices(compact_indices, m.vertices.size());
		m.morph_target_deltas.clear();
		for (std::vector<std::uint8_t> const &target : deltas)
			m.morph_target_deltas.push_back(unpack_vertices(target, format));
	}
}

template <class File> void file_fields(File &file, JointTransformData &t)
{
	file(t.sid, t.matrix);
}

template <class File> void file_fields(File &file, JointData &j)
{
	file(j.index, j.id, j.name, j.parent_index, j.child_indices, j.mesh_index, j.matrix, j.transforms);
}

template <class File> void file_fields(File &file, SamplerData &s)
{
	file(s.joint_index, s.sid, s.times, s.values);
}

template <class File> void file_fields(File &file, AnimationData &a)
{
	file(a.name, a.samplers);
}

/// The model: the magic and the version first, and nothing more of a file that is not of this version.
template <class File> void file_fields(File &file, ModelData &m)
{
	file(m.magic, m.version);
	if constexpr (File::reads)
	{
		if (m.magic != MODEL_BINARY_MAGIC)
		{
			throw std::runtime_error("invalid model file: bad magic");
		}
		if (m.version != MODEL_BINARY_VERSION)
		{
			throw std::runtime_error("unsupported model file version " + std::to_string(m.version) + ": this reader takes version " +
				std::to_string(MODEL_BINARY_VERSION) + " only (convert the model again from its glTF)");
		}
	}
	file(m.pipeline, m.options, m.textures, m.materials, m.meshes, m.joints, m.animations);
}

// (one list of fields for both ways: the writer reads the structure through it and changes nothing)
template <class T> requires std::is_class_v<T> void ModelFileWriter::put(T const &value)
{
	file_fields(*this, const_cast<T &>(value));
}

template <class T> requires std::is_class_v<T> void ModelFileReader::get(T &value)
{
	file_fields(*this, value);
}

/// The bytes a file has of @p value; and the value of them, all of them (ModelFileDamaged for bytes cut short or left over).
template <class T> std::string file_bytes_of(T const &value)
{
	ModelFileWriter file;
	file(value);
	return file.bytes();
}

template <class T> T file_value_of(std::string_view bytes)
{
	T value{};
	ModelFileReader file(bytes.data(), bytes.size());
	file(value);
	if (file.left() != 0)
		throw ModelFileDamaged("damaged: " + std::to_string(file.left()) + " bytes after the end");
	return value;
}

}  // namespace edge
