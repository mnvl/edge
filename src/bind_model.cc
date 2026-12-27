// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#include "python_bindings.h"

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>

#include <nanobind/nanobind.h>
#include <nanobind/stl/optional.h>
#include <nanobind/stl/shared_ptr.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/vector.h>

#include "animated_model.h"
#include "joint.h"
#include "load_model.h"
#include "material.h"
#include "mesh.h"
#include "model_builder.h"
#include "model_cache.h"
#include "pose.h"
#if defined(EDGE_PYEDGE_ASSET_TOOLS)
#include "model_convert.h"
#endif
#include "scheduler.h"
#include "shader_program.h"
#include "static_model.h"

namespace nb = nanobind;
using namespace nb::literals;

namespace {

template <typename ModelType>
std::shared_ptr<ModelType> create_render_model(std::shared_ptr<edge::Renderer> const &renderer, std::string const &model_name)
{
    if (!renderer)
    {
        throw std::runtime_error(model_name + " requires a valid renderer");
    }
    return std::make_shared<ModelType>(renderer);
}

// cache.load<M>(filename) with other Python threads running meanwhile; the Python object is made after, with the GIL
template <typename M>
nb::object load_letting_python_run(edge::ModelCache &cache, std::string const &filename)
{
    std::shared_ptr<M> model;
    {
        nb::gil_scoped_release release;
        model = cache.load<M>(filename);
    }
    return nb::cast(model);
}

template <typename ModelType>
void bind_render_model(nb::module_ &m, char const *model_name)
{
    nb::class_<ModelType>(m, model_name)
        .def(nb::new_([model_name](std::shared_ptr<edge::Renderer> const &renderer) {
                return create_render_model<ModelType>(renderer, model_name);
            }),
            "renderer"_a)
        .def("load_from_gltf", [](ModelType &self, std::string const &filename) { self.load_from_gltf(filename); },
            "filename"_a, nb::call_guard<nb::gil_scoped_release>())
        .def("save_to_file", &ModelType::save_to_file, "filename"_a)
        .def("load_from_file", &ModelType::load_from_file, "filename"_a, "keep_cpu_copy"_a = true,
            nb::call_guard<nb::gil_scoped_release>())
        .def("clear", &ModelType::clear)
        .def("pose", &ModelType::pose, "time"_a, "Every clip at time (seconds), and the joints rebuilt")
        .def("set_animation_time", pyedge::deprecated<ModelType>("Model.set_animation_time(t) is Model.pose(t)", &ModelType::pose), "time"_a)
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
        .def("build_octree", &ModelType::build_octree, "world_matrix"_a, "lod"_a = 0u, nb::call_guard<nb::gil_scoped_release>())
        .def("bounds", static_cast<rove::aabb<3> (ModelType::*)(rove::matrix<4,4> const &) const>(&ModelType::bounds), "world_matrix"_a)
        .def("get_bounds", pyedge::deprecated<ModelType>("Model.get_bounds(w) is Model.bounds(w)",
            static_cast<rove::aabb<3> (ModelType::*)(rove::matrix<4,4> const &) const>(&ModelType::bounds)), "world_matrix"_a)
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
        .def("get_material", pyedge::deprecated<ModelType>("Model.get_material(i) is Model.material(i)", [](ModelType &self, size_t index) {
            if (index >= self.materials().size())
            {
                throw std::out_of_range("material index is out of range");
            }
            return self.materials()[index];
        }), "index"_a)
        .def("set_materials_shader_program", &ModelType::set_materials_shader_program, "program"_a,
            "The shader program of every material")
        .def("set_all_material_shader_program", pyedge::deprecated<ModelType>(
            "Model.set_all_material_shader_program(p) is Model.set_materials_shader_program(p)", &ModelType::set_materials_shader_program),
            "program"_a)
        .def("clear_materials_shader_program", &ModelType::clear_materials_shader_program)
        .def("clear_all_material_shader_program", pyedge::deprecated<ModelType>(
            "Model.clear_all_material_shader_program() is Model.clear_materials_shader_program()",
            &ModelType::clear_materials_shader_program))
        .def("set_materials_extra_parameter", &ModelType::set_materials_extra_parameter, "index"_a, "value"_a,
            "Extra parameter index of every material")
        .def("set_all_material_extra_parameter", pyedge::deprecated<ModelType>(
            "Model.set_all_material_extra_parameter(i, v) is Model.set_materials_extra_parameter(i, v)",
            &ModelType::set_materials_extra_parameter),
            "index"_a, "value"_a)
        .def("joint", [](ModelType &self, size_t index) {
            if (index >= self.joints().size())
                throw std::out_of_range("joint index is out of range");
            return self.joints()[index];
        }, "index"_a)
        .def("get_joint", pyedge::deprecated<ModelType>("Model.get_joint(i) is Model.joint(i)", [](ModelType &self, size_t index) {
            if (index >= self.joints().size())
                throw std::out_of_range("joint index is out of range");
            return self.joints()[index];
        }), "index"_a);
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
        .def_prop_ro("id", [](edge::Joint const &self) { return self.id; })
        .def_prop_ro("name", [](edge::Joint const &self) { return self.name; })
        .def_prop_ro("mesh", [](edge::Joint const &self) { return self.mesh.lock(); })
        .def_prop_ro("parent", [](edge::Joint const &self) { return self.parent.lock(); },
            "The parent joint, or None for a root.")
        .def_prop_ro("matrix", [](edge::Joint const &self) { return self.matrix; },
            "A copy of the joint's model-space matrix as the last pose()\n"
            "(or the load) left it: where draw() puts a mesh hanging off this joint.");

    nb::class_<edge::Mesh>(m, "Mesh")
        .def_prop_ro("id", [](edge::Mesh const &self) { return self.id(); })
        .def_prop_ro("name", [](edge::Mesh const &self) { return self.name(); })
        .def_prop_ro("materials", [](edge::Mesh const &self) {
            std::vector<std::shared_ptr<edge::Material>> result;
            for (auto const &tri : self.triangles())
                if (tri.material_ptr)
                    result.push_back(tri.material_ptr);
            return result;
        });


    nb::class_<edge::ModelBuilder>(m, "ModelBuilder")
        .def(nb::new_([](std::shared_ptr<edge::Renderer> const &renderer) {
                return create_render_model<edge::ModelBuilder>(renderer, "ModelBuilder");
            }),
            "renderer"_a)
        .def("load_from_gltf", [](edge::ModelBuilder &self, std::string const &filename) { self.load_from_gltf(filename); },
            nb::call_guard<nb::gil_scoped_release>(),
            "filename"_a)
        .def("save_to_file", &edge::ModelBuilder::save_to_file, "filename"_a)
        .def("load_from_file", &edge::ModelBuilder::load_from_file, "filename"_a, "keep_cpu_copy"_a = true,
            nb::call_guard<nb::gil_scoped_release>())
        .def("clear", &edge::ModelBuilder::clear)
        .def("add_mesh_builder", &edge::ModelBuilder::add_mesh_builder,
            "id"_a = std::string(), "name"_a = std::string())
        .def("attach_mesh_to_joint", [](edge::ModelBuilder &self, std::shared_ptr<edge::MeshBuilder> const &mesh,
            std::string const &joint_name) {
            self.attach_mesh_to_joint(mesh, joint_name);
        }, "mesh"_a, "joint_name"_a = std::string())
        .def("mesh_by_id", &edge::ModelBuilder::mesh_by_id, "id"_a)
        .def("mesh_by_name", &edge::ModelBuilder::mesh_by_name, "name"_a)
        .def("get_mesh_by_id", pyedge::deprecated<edge::ModelBuilder>("ModelBuilder.get_mesh_by_id(i) is ModelBuilder.mesh_by_id(i)",
            &edge::ModelBuilder::mesh_by_id), "id"_a)
        .def("get_mesh_by_name", pyedge::deprecated<edge::ModelBuilder>("ModelBuilder.get_mesh_by_name(n) is ModelBuilder.mesh_by_name(n)",
            &edge::ModelBuilder::mesh_by_name), "name"_a)
        .def("pose", &edge::ModelBuilder::pose, "time"_a, "Every clip at time (seconds), and the joints rebuilt")
        .def("set_animation_time", pyedge::deprecated<edge::ModelBuilder>("ModelBuilder.set_animation_time(t) is ModelBuilder.pose(t)", &edge::ModelBuilder::pose), "time"_a)
        .def_prop_rw("always_visible", &edge::ModelBuilder::always_visible, &edge::ModelBuilder::set_always_visible,
            "Whether the model and its meshes are drawn whatever the camera sees")
        .def("set_always_visible", &edge::ModelBuilder::set_always_visible, "always_visible"_a)
        .def("draw", [](edge::ModelBuilder &model, edge::Scheduler &scheduler, std::shared_ptr<edge::Camera> const &camera,
                rove::matrix<4,4> const &world_matrix, unsigned lod) { model.draw(scheduler, camera, world_matrix, lod); },
            "scheduler"_a, "camera"_a, "world_matrix"_a, "lod"_a = 0u)
        .def("build_octree", &edge::ModelBuilder::build_octree, "world_matrix"_a, "lod"_a = 0u, nb::call_guard<nb::gil_scoped_release>())
        .def("bounds", static_cast<rove::aabb<3> (edge::ModelBuilder::*)(rove::matrix<4,4> const &) const>(&edge::ModelBuilder::bounds), "world_matrix"_a)
        .def("get_bounds", pyedge::deprecated<edge::ModelBuilder>("ModelBuilder.get_bounds(w) is ModelBuilder.bounds(w)",
            static_cast<rove::aabb<3> (edge::ModelBuilder::*)(rove::matrix<4,4> const &) const>(&edge::ModelBuilder::bounds)), "world_matrix"_a)
        .def("check", &edge::ModelBuilder::check)
        .def_prop_ro("joints_count", [](edge::ModelBuilder const &self) {
            return self.joints().size();
        })
        .def_prop_ro("meshes_count", [](edge::ModelBuilder const &self) {
            return self.meshes().size();
        })
        .def_prop_ro("animations", [](edge::ModelBuilder &self) {
            return self.animations();
        })
        .def_prop_ro("animations_count", [](edge::ModelBuilder const &self) {
            return self.animations().size();
        })
        .def_prop_ro("animation_duration", &edge::ModelBuilder::animation_duration)
        .def_prop_ro("materials_count", [](edge::ModelBuilder const &self) {
            return self.materials().size();
        })
        .def("material", [](edge::ModelBuilder &self, size_t index) {
            if (index >= self.materials().size())
            {
                throw std::out_of_range("material index is out of range");
            }
            return self.materials()[index];
        }, "index"_a)
        .def("get_material", pyedge::deprecated<edge::ModelBuilder>("ModelBuilder.get_material(i) is ModelBuilder.material(i)", [](edge::ModelBuilder &self, size_t index) {
            if (index >= self.materials().size())
            {
                throw std::out_of_range("material index is out of range");
            }
            return self.materials()[index];
        }), "index"_a)
        .def("set_materials_shader_program", &edge::ModelBuilder::set_materials_shader_program, "program"_a,
            "The shader program of every material")
        .def("set_all_material_shader_program", pyedge::deprecated<edge::ModelBuilder>(
            "ModelBuilder.set_all_material_shader_program(p) is ModelBuilder.set_materials_shader_program(p)",
            &edge::ModelBuilder::set_materials_shader_program),
            "program"_a)
        .def("clear_materials_shader_program", &edge::ModelBuilder::clear_materials_shader_program)
        .def("clear_all_material_shader_program", pyedge::deprecated<edge::ModelBuilder>(
            "ModelBuilder.clear_all_material_shader_program() is ModelBuilder.clear_materials_shader_program()",
            &edge::ModelBuilder::clear_materials_shader_program))
        .def("set_materials_extra_parameter", &edge::ModelBuilder::set_materials_extra_parameter, "index"_a, "value"_a,
            "Extra parameter index of every material")
        .def("set_all_material_extra_parameter", pyedge::deprecated<edge::ModelBuilder>(
            "ModelBuilder.set_all_material_extra_parameter(i, v) is ModelBuilder.set_materials_extra_parameter(i, v)",
            &edge::ModelBuilder::set_materials_extra_parameter), "index"_a, "value"_a);

    bind_render_model<edge::StaticModelPNT>(m, "StaticModelPNT");
    bind_render_model<edge::StaticModelPTBNT>(m, "StaticModelPTBNT");
    bind_render_model<edge::AnimatedModelPNJWT>(m, "AnimatedModelPNJWT");
    bind_render_model<edge::AnimatedModelPTBNJWT>(m, "AnimatedModelPTBNJWT");
    bind_render_model<edge::StaticModelPTBNTC>(m, "StaticModelPTBNTC");
    bind_render_model<edge::AnimatedModelPTBNJWTC>(m, "AnimatedModelPTBNJWTC");

    m.def("load_model", [](std::shared_ptr<edge::Renderer> const &renderer, std::string const &filename, bool keep_cpu_copy) -> nb::object {
            edge::GltfOptions options;
            options.keep_cpu_copy = keep_cpu_copy;
            std::shared_ptr<edge::Model> const model = edge::load_model(renderer, filename, options);
            // (each its class: nanobind hands a model out by the type it is bound as)
            if (auto typed = std::dynamic_pointer_cast<edge::StaticModelPTBNT>(model))
                return nb::cast(typed);
            if (auto typed = std::dynamic_pointer_cast<edge::StaticModelPTBNTC>(model))
                return nb::cast(typed);
            if (auto typed = std::dynamic_pointer_cast<edge::StaticModelPNT>(model))
                return nb::cast(typed);
            if (auto typed = std::dynamic_pointer_cast<edge::AnimatedModelPTBNJWT>(model))
                return nb::cast(typed);
            if (auto typed = std::dynamic_pointer_cast<edge::AnimatedModelPTBNJWTC>(model))
                return nb::cast(typed);
            if (auto typed = std::dynamic_pointer_cast<edge::AnimatedModelPNJWT>(model))
                return nb::cast(typed);
            throw std::logic_error("load_model: a model of a class pyedge does not bind");
        }, "renderer"_a, "filename"_a, "keep_cpu_copy"_a = true,
        "A model of the class its file is: a .edge file's meshes name it, a glTF's contents decide it as edge_convert does\n"
        "(StaticModelPTBNT, StaticModelPTBNTC, AnimatedModelPTBNJWT, AnimatedModelPTBNJWTC, ...).  See edge/src/load_model.h.");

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
        .def("load", [](edge::ModelCache &self, nb::handle cls, std::string const &filename) -> nb::object {
                if (cls.is(nb::type<edge::StaticModelPNT>()))
                    return load_letting_python_run<edge::StaticModelPNT>(self, filename);
                if (cls.is(nb::type<edge::StaticModelPTBNT>()))
                    return load_letting_python_run<edge::StaticModelPTBNT>(self, filename);
                if (cls.is(nb::type<edge::AnimatedModelPNJWT>()))
                    return load_letting_python_run<edge::AnimatedModelPNJWT>(self, filename);
                if (cls.is(nb::type<edge::AnimatedModelPTBNJWT>()))
                    return load_letting_python_run<edge::AnimatedModelPTBNJWT>(self, filename);
                if (cls.is(nb::type<edge::StaticModelPTBNTC>()))
                    return load_letting_python_run<edge::StaticModelPTBNTC>(self, filename);
                if (cls.is(nb::type<edge::AnimatedModelPTBNJWTC>()))
                    return load_letting_python_run<edge::AnimatedModelPTBNJWTC>(self, filename);
                throw nb::type_error("ModelCache.load: cls must be one of StaticModelPNT, StaticModelPTBNT, StaticModelPTBNTC, "
                    "AnimatedModelPNJWT, AnimatedModelPTBNJWT, AnimatedModelPTBNJWTC");
            }, "cls"_a, "filename"_a,
            "A new model of class cls holding filename; it draws into any scheduler of the cache's renderer.")
        .def("clear", &edge::ModelCache::clear)
        .def_prop_ro("renderer", &edge::ModelCache::renderer)
        .def_prop_ro("prototypes_count", &edge::ModelCache::prototypes_count);
}
