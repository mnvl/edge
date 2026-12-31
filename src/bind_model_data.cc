// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#include "python_bindings.h"

#include <cstdint>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include <nanobind/nanobind.h>
#include <nanobind/ndarray.h>
#include <nanobind/stl/string.h>

#include "material.h"
#include "model.h"
#include "model_data.h"
#include "vertex.h"
#include "vertex_traits.h"

namespace nb = nanobind;
using namespace nb::literals;

namespace {

void same_rows(char const *name, size_t expected, size_t actual)
{
    if (actual != expected)
    {
        throw std::invalid_argument(std::string(name) + " row count does not match positions row count");
    }
}

using Positions = nb::ndarray<float, nb::shape<-1, 3>, nb::c_contig>;

/// The vertices of the arrays: a position each, and what is given of the rest (zero where it is not).
std::vector<edge::GenericVertex> vertices_of(Positions positions, nb::object const &texcoords_obj, nb::object const &normals_obj,
    nb::object const &tangents_obj, nb::object const &binormals_obj)
{
    size_t const vertex_count = positions.shape(0);
    std::vector<edge::GenericVertex> vertices(vertex_count);
    if (!vertices.empty())
    {
        std::memset(vertices.data(), 0, sizeof(vertices[0]) * vertices.size());
    }

    for (size_t i = 0; i < vertex_count; ++i)
    {
        vertices[i].position.set(positions(i, 0), positions(i, 1), positions(i, 2));
    }

    if (!texcoords_obj.is_none())
    {
        auto texcoords = nb::cast<nb::ndarray<float, nb::shape<-1, 2>, nb::c_contig>>(texcoords_obj);
        same_rows("texcoords", vertex_count, texcoords.shape(0));
        for (size_t i = 0; i < vertex_count; ++i)
        {
            vertices[i].texcoords.set(texcoords(i, 0), texcoords(i, 1));
        }
    }

    if (!normals_obj.is_none())
    {
        auto normals = nb::cast<nb::ndarray<float, nb::shape<-1, 3>, nb::c_contig>>(normals_obj);
        same_rows("normals", vertex_count, normals.shape(0));
        for (size_t i = 0; i < vertex_count; ++i)
        {
            vertices[i].normal.set(normals(i, 0), normals(i, 1), normals(i, 2));
        }
    }

    if (!tangents_obj.is_none())
    {
        auto tangents = nb::cast<nb::ndarray<float, nb::shape<-1, 3>, nb::c_contig>>(tangents_obj);
        same_rows("tangents", vertex_count, tangents.shape(0));
        for (size_t i = 0; i < vertex_count; ++i)
        {
            vertices[i].tangent.set(tangents(i, 0), tangents(i, 1), tangents(i, 2));
        }
    }

    if (!binormals_obj.is_none())
    {
        auto binormals = nb::cast<nb::ndarray<float, nb::shape<-1, 3>, nb::c_contig>>(binormals_obj);
        same_rows("binormals", vertex_count, binormals.shape(0));
        for (size_t i = 0; i < vertex_count; ++i)
        {
            vertices[i].binormal.set(binormals(i, 0), binormals(i, 1), binormals(i, 2));
        }
    }

    return vertices;
}

/// Indices of a flat array or of rows of three, 16 or 32 bits wide.
std::vector<unsigned> indices_of(nb::object const &indices)
{
    std::vector<unsigned> out;
    auto const flat = [&](auto const &array) {
        out.resize(array.shape(0));
        for (size_t i = 0; i < out.size(); ++i)
            out[i] = static_cast<unsigned>(array(i));
    };
    auto const rows = [&](auto const &array) {
        out.resize(array.shape(0) * 3);
        for (size_t i = 0; i < array.shape(0); ++i)
            for (size_t j = 0; j < 3; ++j)
                out[i * 3 + j] = static_cast<unsigned>(array(i, j));
    };
    nb::ndarray<std::uint32_t, nb::shape<-1>, nb::c_contig> flat32;
    nb::ndarray<std::uint16_t, nb::shape<-1>, nb::c_contig> flat16;
    nb::ndarray<std::uint32_t, nb::shape<-1, 3>, nb::c_contig> rows32;
    nb::ndarray<std::uint16_t, nb::shape<-1, 3>, nb::c_contig> rows16;
    if (nb::try_cast(indices, flat32, false))
        flat(flat32);
    else if (nb::try_cast(indices, flat16, false))
        flat(flat16);
    else if (nb::try_cast(indices, rows32, false))
        rows(rows32);
    else if (nb::try_cast(indices, rows16, false))
        rows(rows16);
    else
        throw nb::type_error("indices: a C-contiguous uint16 or uint32 array, flat or of rows of three");
    return out;
}

}  // namespace

void bind_model_data(nb::module_ &m)
{
    nb::class_<edge::ModelData>(m, "ModelData",
            "A model in memory, of no renderer: made by hand (add_geometry) or read from a .edge file, loaded by a model's load()")
        .def(nb::init<>())
        .def_static("read_file", &edge::Model::read_file, "filename"_a, nb::call_guard<nb::gil_scoped_release>())
        .def("write_file", [](edge::ModelData const &self, std::string const &filename) { edge::Model::write_file(self, filename); }, "filename"_a,
            nb::call_guard<nb::gil_scoped_release>())
        .def("add_material", [](edge::ModelData &self, std::string const &name) {
                edge::MaterialData material;
                material.name = name;
                self.materials.push_back(material);
                return self.materials.size() - 1;
            }, "name"_a, "A material as a new one is, by this name; its index.  Its textures and shaders are set on the model that loads it")
        .def("add_geometry", [](edge::ModelData &self, std::string const &name, Positions positions, nb::object const &indices,
                nb::object const &texcoords, nb::object const &normals, nb::object const &tangents, nb::object const &binormals, std::int64_t material) {
                return edge::add_geometry(self, name, edge::VERTEX_PTBNT::FORMAT, vertices_of(positions, texcoords, normals, tangents, binormals),
                    indices_of(indices), material);
            }, "name"_a, "positions"_a, "indices"_a, "texcoords"_a = nb::none(), "normals"_a = nb::none(), "tangents"_a = nb::none(),
            "binormals"_a = nb::none(), "material"_a = -1,
            "A mesh of these triangles and a joint that holds it, both of this name; the mesh's index.  A model of STATIC_PTBNT loads it")
        .def("append_geometry", [](edge::ModelData &self, size_t mesh, Positions positions, nb::object const &indices,
                nb::object const &texcoords, nb::object const &normals, nb::object const &tangents, nb::object const &binormals, std::int64_t material) {
                edge::append_geometry(self, mesh, vertices_of(positions, texcoords, normals, tangents, binormals), indices_of(indices), material);
            }, "mesh"_a, "positions"_a, "indices"_a, "texcoords"_a = nb::none(), "normals"_a = nb::none(), "tangents"_a = nb::none(),
            "binormals"_a = nb::none(), "material"_a = -1,
            "More triangles for the mesh, in a group of their own; the indices count from these vertices")
        .def_prop_ro("meshes_count", [](edge::ModelData const &self) { return self.meshes.size(); })
        .def_prop_ro("joints_count", [](edge::ModelData const &self) { return self.joints.size(); })
        .def_prop_ro("materials_count", [](edge::ModelData const &self) { return self.materials.size(); })
        .def("mesh_name", [](edge::ModelData const &self, size_t mesh) { return self.meshes.at(mesh).name; }, "mesh"_a)
        .def("mesh_vertices_count", [](edge::ModelData const &self, size_t mesh) { return self.meshes.at(mesh).vertices.size(); }, "mesh"_a)
        .def("mesh_indices_count", [](edge::ModelData const &self, size_t mesh) { return self.meshes.at(mesh).indices.size(); }, "mesh"_a)
        .def("mesh_groups_count", [](edge::ModelData const &self, size_t mesh) { return self.meshes.at(mesh).triangles.size(); }, "mesh"_a,
            "The mesh's groups of triangles, one for each material it is drawn with");
}
