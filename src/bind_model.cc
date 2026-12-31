// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#include "python_bindings.h"

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>

#include <nanobind/nanobind.h>
#include <nanobind/ndarray.h>
#include <nanobind/stl/optional.h>
#include <nanobind/stl/shared_ptr.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/vector.h>

#include "animated_mesh.h"
#include "model.h"
#include "joint.h"
#include "load_model.h"
#include "material.h"
#include "mesh.h"
#include "model_data.h"
#include "model_cache.h"
#include "pose.h"
#if defined(EDGE_PYEDGE_ASSET_TOOLS)
#include "model_convert.h"
#endif
#include "scheduler.h"
#include "shader_program.h"
#include "static_mesh.h"
#include "mesh_type.h"

namespace nb = nanobind;
using namespace nb::literals;

namespace {

void bind_render_model(nb::module_ &m)
{
    using ModelType = edge::Model;
    nb::class_<ModelType>(m, "Model",
            "A model of meshes of one type (STATIC_PTBNT, SKINNED_PTBNJWT, ...): it loads a file or a ModelData of that type.\n"
            "load_model() makes one of the type a file's meshes are.")
        .def(nb::new_([](std::shared_ptr<edge::Renderer> const &renderer, edge::MeshType const &mesh_type) {
                if (!renderer)
                {
                    throw std::runtime_error("Model requires a valid renderer");
                }
                return std::make_shared<edge::Model>(renderer, mesh_type);
            }),
            "renderer"_a, "mesh_type"_a, "An empty model of meshes of mesh_type; ValueError for a type no mesh of edge's is.")
        .def_prop_ro("mesh_type", [](ModelType const &self) { return self.mesh_type(); },
            "The type of the model's meshes: what a file's meshes must be of for it to load them.")
        .def("load_from_gltf", [](ModelType &self, std::string const &filename) { self.load_from_gltf(filename); },
            "filename"_a, nb::call_guard<nb::gil_scoped_release>())
        .def("save_to_file", &ModelType::save_to_file, "filename"_a)
        .def("load", [](ModelType &self, edge::ModelData const &data, bool keep_cpu_copy) { self.load(data, keep_cpu_copy); }, "data"_a,
            "keep_cpu_copy"_a = true, nb::call_guard<nb::gil_scoped_release>(), "Replaces the model with the one the data holds (a ModelData)")
        .def("load_from_file", &ModelType::load_from_file, "filename"_a, "keep_cpu_copy"_a = true,
            nb::call_guard<nb::gil_scoped_release>())
        .def("clear", &ModelType::clear)
        .def("pose", &ModelType::pose, "time"_a, "Every clip at time (seconds), and the joints rebuilt")
        .def_prop_rw("always_visible", &ModelType::always_visible, &ModelType::set_always_visible,
            "Whether the model and its meshes are drawn whatever the camera sees")
        .def("set_always_visible", &ModelType::set_always_visible, "always_visible"_a)
        .def_prop_rw("priority", &ModelType::priority, &ModelType::set_priority,
            "The priority its meshes' draw calls are queued at: a scheduler draws the lower first")
        .def("draw", [](ModelType &model, edge::Scheduler &scheduler, std::shared_ptr<edge::Camera> const &camera, rove::matrix<4,4> const &world_matrix,
                unsigned lod) { model.draw(scheduler, camera, world_matrix, lod); },
            "scheduler"_a, "camera"_a, "world_matrix"_a, "lod"_a = 0u,
            "Queues the model's draw calls in scheduler (one of the model's renderer: ValueError otherwise).")
        .def("draw_instances", [](ModelType &model, edge::Scheduler &scheduler, std::shared_ptr<edge::Camera> const &camera,
                std::vector<rove::matrix<4,4>> const &world_matrices, unsigned lod) { model.draw_instances(scheduler, camera, world_matrices, lod); },
            "scheduler"_a, "camera"_a, "world_matrices"_a, "lod"_a = 0u,
            "The model once for each world matrix, in one instanced draw for each triangle group, each instance culled on its own.")
        .def("triangles", [](ModelType const &self, rove::matrix<4,4> const &world_matrix, unsigned lod) {
                std::vector<float> corners;
                std::vector<std::int32_t> meshes;
                {
                    nb::gil_scoped_release release;
                    self.for_each_triangle(world_matrix, lod, [&](rove::triangle<3> const &t, int mesh) {
                        for (rove::vec<3> const &p : {t.A, t.B, t.C})
                            corners.insert(corners.end(), {p.x, p.y, p.z});
                        meshes.push_back(mesh);
                    });
                }
                std::size_t const count = meshes.size();
                auto *kept_corners = new std::vector<float>(std::move(corners));
                auto *kept_meshes = new std::vector<std::int32_t>(std::move(meshes));
                nb::capsule corners_owner(kept_corners, [](void *p) noexcept { delete static_cast<std::vector<float> *>(p); });
                nb::capsule meshes_owner(kept_meshes, [](void *p) noexcept { delete static_cast<std::vector<std::int32_t> *>(p); });
                return nb::make_tuple(
                    nb::ndarray<nb::numpy, float, nb::shape<-1, 3, 3>>(kept_corners->data(), {count, 3, 3}, corners_owner),
                    nb::ndarray<nb::numpy, std::int32_t, nb::shape<-1>>(kept_meshes->data(), {count}, meshes_owner));
            }, "world_matrix"_a, "lod"_a = 0u,
            "The triangles draw(camera, world_matrix, lod) would draw, placed, at the current pose (a skinned mesh skinned):\n"
            "a float32 array (n, 3, 3) of their corners and an int32 array (n,) of each one's mesh, counted among the joints\n"
            "that hold one.  What is built of them (an octree, a collider) is the caller's.")
        .def("bounds", static_cast<rove::aabb<3> (ModelType::*)(rove::matrix<4,4> const &) const>(&ModelType::bounds), "world_matrix"_a)
        .def("check", &ModelType::check)
        .def("capture_pose", [](ModelType const &self) { return edge::capture_pose(self); },
            "The joints as they are, a Pose.")
        .def("clip_pose", [](ModelType const &self, std::size_t animation, float time, edge::Pose const &base) {
                return edge::clip_pose(self, *self.animations().at(animation), time, base); },
            "animation"_a, "time"_a, "base"_a,
            "`base` with what clip `animation` animates as it is at `time`; the model is not moved.")
        .def("joint_mask", [](ModelType const &self, std::string const &root) { return edge::joint_mask(self, root); }, "root"_a,
            "1 for the joint of this name and all under it, 0 for the rest: blend_poses()'s mask.")
        .def("apply_pose", [](ModelType &self, edge::Pose const &pose) { edge::apply_pose(self, pose); }, "pose"_a,
            "The joints set to the pose and rebuilt.")
        .def_prop_ro("lod_count", &ModelType::lod_count,
            "Levels of detail: 1 for a model made without any, else the most any mesh has (draw() takes 0 to lod_count - 1).")
        .def("lod_error", &ModelType::lod_error, "lod"_a,
            "How far level lod strays from level 0, in the model's units: the largest error of its meshes' levels (0 for level 0).")
        .def_prop_ro("joints_count", [](ModelType const &self) {
            return self.joints().size();
        })
        .def_prop_ro("meshes_count", [](ModelType const &self) {
            return self.meshes().size();
        })
        .def_prop_ro("animations", [](ModelType &self) {
            return self.animations();
        })
        .def_prop_ro("animations_count", [](ModelType const &self) {
            return self.animations().size();
        })
        .def_prop_ro("animation_duration", &ModelType::animation_duration)
        .def_prop_ro("materials_count", [](ModelType const &self) {
            return self.materials().size();
        })
        .def("material", [](ModelType &self, size_t index) {
            if (index >= self.materials().size())
            {
                throw std::out_of_range("material index is out of range");
            }
            return self.materials()[index];
        }, "index"_a)
        .def("set_materials_shader_program", &ModelType::set_materials_shader_program, "program"_a,
            "The shader program of every material")
        .def("clear_materials_shader_program", &ModelType::clear_materials_shader_program)
        .def("set_materials_extra_parameter", &ModelType::set_materials_extra_parameter, "index"_a, "value"_a,
            "Extra parameter index of every material")
        .def("joint", [](ModelType &self, size_t index) {
            if (index >= self.joints().size())
                throw std::out_of_range("joint index is out of range");
            return self.joints()[index];
        }, "index"_a);
}

}  // namespace

void bind_model(nb::module_ &m)
{
    nb::class_<edge::Pose>(m, "Pose", "Each joint's transform from its parent (src/pose.h)")
        .def("__len__", [](edge::Pose const &self) { return self.joints.size(); });
    m.def("blend_poses", [](edge::Pose const &a, edge::Pose const &b, float weight, std::optional<std::vector<float>> const &mask) {
            return mask ? edge::blend_poses(a, b, weight, *mask) : edge::blend_poses(a, b, weight); },
        "a"_a, "b"_a, "weight"_a, "mask"_a = nb::none(),
        "From a (weight 0) to b (1), a joint's weight times its mask value where there is a mask. ValueError for what does not fit.");

    nb::class_<edge::Joint>(m, "Joint")
        .def_prop_ro("index", [](edge::Joint const &self) { return self.index; })
        .def_prop_ro("name", [](edge::Joint const &self) { return self.name; })
        .def_prop_ro("mesh", [](edge::Joint const &self) { return self.mesh.lock(); })
        .def_prop_ro("parent", [](edge::Joint const &self) { return self.parent.lock(); },
            "The parent joint, or None for a root.")
        .def_prop_ro("matrix", [](edge::Joint const &self) { return self.matrix; },
            "A copy of the joint's model-space matrix as the last pose()\n"
            "(or the load) left it: where draw() puts a mesh hanging off this joint.");

    nb::class_<edge::Mesh>(m, "Mesh")
        .def_prop_ro("name", [](edge::Mesh const &self) { return self.name(); })
        .def_prop_ro("materials", [](edge::Mesh const &self) {
            std::vector<std::shared_ptr<edge::Material>> result;
            for (auto const &tri : self.triangles())
                if (tri.material_ptr)
                    result.push_back(tri.material_ptr);
            return result;
        });



    nb::class_<edge::MeshType>(m, "MeshType", "What a mesh is: skinned or not, and its vertex format (a VERTEX_FORMAT_*)")
        .def(nb::init<bool, edge::GenericVertex::format_type>(), "skinned"_a, "vertex_format"_a)
        .def_prop_ro("skinned", [](edge::MeshType const &self) { return self.skinned; })
        .def_prop_ro("vertex_format", [](edge::MeshType const &self) { return self.format; })
        .def("__eq__", [](edge::MeshType const &self, nb::object other) {
                return nb::isinstance<edge::MeshType>(other) && self == nb::cast<edge::MeshType const &>(other); }, nb::arg("other").none())
        .def("__hash__", [](edge::MeshType const &self) { return std::size_t(self.format) * 2 + (self.skinned ? 1 : 0); })
        .def("__repr__", [](edge::MeshType const &self) {
                for (auto const &[type, name] : {std::pair{edge::STATIC_PNT, "STATIC_PNT"}, std::pair{edge::STATIC_PTBNT, "STATIC_PTBNT"},
                        std::pair{edge::STATIC_PTBNTC, "STATIC_PTBNTC"}, std::pair{edge::SKINNED_PNJWT, "SKINNED_PNJWT"},
                        std::pair{edge::SKINNED_PTBNJWT, "SKINNED_PTBNJWT"}, std::pair{edge::SKINNED_PTBNJWTC, "SKINNED_PTBNJWTC"}})
                    if (type == self)
                        return std::string("pyedge.") + name;
                return "pyedge.MeshType(skinned=" + std::string(self.skinned ? "True" : "False") + ", vertex_format=" +
                    std::to_string(self.format) + ")";
            });
    m.attr("STATIC_PNT") = edge::STATIC_PNT;
    m.attr("STATIC_PTBNT") = edge::STATIC_PTBNT;
    m.attr("STATIC_PTBNTC") = edge::STATIC_PTBNTC;
    m.attr("SKINNED_PNJWT") = edge::SKINNED_PNJWT;
    m.attr("SKINNED_PTBNJWT") = edge::SKINNED_PTBNJWT;
    m.attr("SKINNED_PTBNJWTC") = edge::SKINNED_PTBNJWTC;

    bind_render_model(m);

    m.def("load_model", [](std::shared_ptr<edge::Renderer> const &renderer, std::string const &filename, bool keep_cpu_copy) {
            edge::GltfOptions options;
            options.keep_cpu_copy = keep_cpu_copy;
            return edge::load_model(renderer, filename, options);
        }, "renderer"_a, "filename"_a, "keep_cpu_copy"_a = true,
        "A model of the type its file's meshes are (Model.mesh_type): a .edge file's meshes name it, a glTF's contents decide it as\n"
        "edge_convert does (a skin: SKINNED_PTBNJWT; vertex colors: STATIC_PTBNTC; neither: STATIC_PTBNT).  See edge/src/load_model.h.");

#if defined(EDGE_PYEDGE_ASSET_TOOLS)
    m.def("convert_gltf_to_edge",
        [](std::string const &gltf_file, std::string const &edge_file, std::vector<float> const &lods,
            std::size_t min_triangles, bool lock_border) {
            edge::LodOptions options;
            options.ratios = lods;
            options.min_triangles = min_triangles;
            options.lock_border = lock_border;
            return edge::convert_gltf_to_edge(gltf_file, edge_file, edge::GltfOptions(), options);
        },
        "gltf_file"_a, "edge_file"_a, "lods"_a = std::vector<float>(), "min_triangles"_a = 300, "lock_border"_a = false,
        "edge_convert as a function: writes edge_file from gltf_file with the default GltfOptions.  lods gives every mesh of at least\n"
        "min_triangles a coarser version for each ratio (falling, each in (0, 1)) of its triangles.  Returns the triangles of the whole\n"
        "model at each level, level 0 first.");
#endif

    nb::class_<edge::ModelCache>(m, "ModelCache",
        "Reads each model file once per renderer; every load() is a new model\n"
        "sharing the file's GPU buffers and textures, with its own joints,\n"
        "animations and materials.  See edge/src/model_cache.h.")
        .def("__init__", [](edge::ModelCache *self, std::shared_ptr<edge::Renderer> const &renderer, bool keep_cpu_copy, bool keep_models) {
                edge::GltfOptions options;
                options.keep_cpu_copy = keep_cpu_copy;
                new (self) edge::ModelCache(renderer, options,
                    keep_models ? edge::ModelCache::Keep::ALWAYS : edge::ModelCache::Keep::WHILE_USED);
            }, "renderer"_a, "keep_cpu_copy"_a = true, "keep_models"_a = false,
            "keep_cpu_copy: whether the models' textures keep their texels on the CPU (GltfOptions::keep_cpu_copy); a cache whose\n"
            "models are only measured, never drawn or read back, saves their memory with False.\n"
            "keep_models: hold each model read for the cache's life, so a file is read once whether or not an instance of it lives\n"
            "(edge::ModelCache::Keep::ALWAYS); by default a model goes with its last instance and is read again.")
        .def_prop_ro("keep_models", [](edge::ModelCache const &self) { return self.keep() == edge::ModelCache::Keep::ALWAYS; })
        .def("sweep", &edge::ModelCache::sweep,
            "Forget the models nothing but the cache holds (kept while used, their memory went with their last instance; kept\n"
            "always, it goes now); returns how many.")
        .def("load", [](edge::ModelCache &self, std::string const &filename, edge::MeshType const &mesh_type) {
                // (other Python threads run while the file is read)
                nb::gil_scoped_release release;
                return self.load(filename, mesh_type);
            }, "filename"_a, "mesh_type"_a,
            "A new instance of the file as a model of meshes of mesh_type (STATIC_PTBNT, SKINNED_PTBNJWT, ...): the file is read\n"
            "once for the instances that live together, which share its buffers and textures.")
        .def("clear", &edge::ModelCache::clear)
        .def_prop_ro("renderer", &edge::ModelCache::renderer)
        .def_prop_ro("prototypes_count", &edge::ModelCache::prototypes_count);
}
