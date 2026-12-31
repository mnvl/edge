# SPDX-License-Identifier: MIT
# Copyright (c) 2004-2026 Manvel Avetisian

from pathlib import Path

import importlib

import numpy as np
import pytest


def _import_required(module_name: str):
    try:
        return importlib.import_module(module_name)
    except (ModuleNotFoundError, ImportError) as exc:
        raise RuntimeError(
            f"Required module '{module_name}' is not importable. "
            "Install pyrove and build bindings first:\n"
            "  pip install -e rove\n"
            "  cmake --build build --target pyedge"
        ) from exc


pyedge = _import_required("pyedge")
pyrove = _import_required("pyrove")


def _asset_path(name: str) -> str:
    return str(Path(__file__).resolve().parent / "data" / name)


def test_render_models_load_gltf_assets():
    renderer = pyedge.Renderer(backend="null")

    plane = pyedge.Model(renderer, pyedge.STATIC_PTBNT)
    plane.load_from_gltf(_asset_path("test_gltf_loder_plane.glb"))
    plane.check()

    assert plane.joints_count >= 1
    assert plane.meshes_count >= 1
    assert plane.materials_count >= 1
    first_material = plane.material(0)
    first_material.set_extra_parameter(0, pyrove.vec4(3.0, 0.0, 0.0, 0.0))
    plane.set_materials_extra_parameter(0, pyrove.vec4(5.0, 0.0, 0.0, 0.0))
    plane.set_materials_shader_program(renderer.create_shader_program("vertex.spv", "fragment.spv"))
    assert first_material.extra_parameter(0).x == pytest.approx(5.0)
    assert first_material.shader_program is not None
    plane.clear_materials_shader_program()
    assert first_material.shader_program is None

    animated = pyedge.Model(renderer, pyedge.SKINNED_PTBNJWT)
    animated.load_from_gltf(_asset_path("test_gltf_loder_animation.glb"))
    animated.check()
    assert animated.animations_count >= 1
    animated.animations[0].pose(0.25)


def _quad(normal, tangent, binormal, corners):
    return dict(
        positions=np.array(corners, dtype=np.float32),
        texcoords=np.array([[0, 0], [1, 0], [1, 1], [0, 1]], dtype=np.float32),
        normals=np.array([normal] * 4, dtype=np.float32),
        tangents=np.array([tangent] * 4, dtype=np.float32),
        binormals=np.array([binormal] * 4, dtype=np.float32),
    )


def test_model_data_numpy_geometry_and_binary_roundtrip(tmp_path: Path):
    data = pyedge.ModelData()
    mesh = data.add_geometry(
        "quad", indices=np.array([[0, 1, 2], [0, 2, 3]], dtype=np.uint16),
        **_quad([0, 0, 1], [1, 0, 0], [0, 1, 0], [[-1, -1, 0], [1, -1, 0], [1, 1, 0], [-1, 1, 0]]))
    assert mesh == 0
    assert (data.meshes_count, data.joints_count, data.materials_count) == (1, 1, 0)

    out_file = tmp_path / "quad_model_data.edge"
    data.write_file(str(out_file))
    assert out_file.stat().st_size > 0

    back = pyedge.ModelData.read_file(str(out_file))
    assert (back.meshes_count, back.joints_count) == (1, 1)
    assert back.mesh_name(0) == "quad"
    assert back.mesh_vertices_count(0) == 4
    assert back.mesh_indices_count(0) == 6
    assert back.mesh_groups_count(0) == 1
    with pytest.raises(IndexError):
        back.mesh_name(1)


def test_model_data_refuses_what_is_no_mesh():
    data = pyedge.ModelData()
    quad = _quad([0, 0, 1], [1, 0, 0], [0, 1, 0], [[-1, -1, 0], [1, -1, 0], [1, 1, 0], [-1, 1, 0]])
    with pytest.raises(ValueError):          # a vertex that is not there
        data.add_geometry("q", indices=np.array([0, 1, 4], dtype=np.uint32), **quad)
    with pytest.raises(ValueError):          # not triangles
        data.add_geometry("q", indices=np.array([0, 1], dtype=np.uint32), **quad)
    with pytest.raises(ValueError):          # a material the model has not
        data.add_geometry("q", indices=np.array([0, 1, 2], dtype=np.uint32), material=0, **quad)
    with pytest.raises(ValueError):          # normals for other vertices
        data.add_geometry("q", indices=np.array([0, 1, 2], dtype=np.uint32), **{**quad, "normals": quad["normals"][:3]})
    with pytest.raises(TypeError):           # indices of no whole numbers
        data.add_geometry("q", indices=np.array([0.0, 1.0, 2.0], dtype=np.float32), **quad)
    assert data.meshes_count == 0
    paint = data.add_material("paint")
    assert paint == 0
    mesh = data.add_geometry("q", indices=np.array([0, 1, 2], dtype=np.uint32), material=paint, **quad)
    data.append_geometry(mesh, indices=np.array([[0, 2, 3]], dtype=np.uint32), **quad)
    assert data.mesh_vertices_count(mesh) == 8
    assert data.mesh_indices_count(mesh) == 6
    assert data.mesh_groups_count(mesh) == 2
    with pytest.raises(IndexError):
        data.append_geometry(mesh + 1, indices=np.array([0, 1, 2], dtype=np.uint32), **quad)


def test_model_data_loads_into_a_static_model_with_and_without_a_file(tmp_path: Path):
    renderer = pyedge.Renderer(backend="null")
    data = pyedge.ModelData()
    tris = np.array([[0, 1, 2], [0, 2, 3]], dtype=np.uint16)
    data.add_geometry("floor", indices=tris, **_quad([0, 1, 0], [1, 0, 0], [0, 0, 1], [[-5, 0, -5], [5, 0, -5], [5, 0, 5], [-5, 0, 5]]))
    data.add_geometry("wall", indices=tris, **_quad([0, 0, 1], [1, 0, 0], [0, 1, 0], [[-5, 0, 0], [5, 0, 0], [5, 3, 0], [-5, 3, 0]]))

    edge_file = tmp_path / "data_to_static.edge"
    data.write_file(str(edge_file))
    from_file = pyedge.Model(renderer, pyedge.STATIC_PTBNT)
    from_file.load_from_file(str(edge_file))
    direct = pyedge.Model(renderer, pyedge.STATIC_PTBNT)
    direct.load(data)
    world = pyrove.mat4()
    world.identity()
    for model in (from_file, direct):
        model.check()
        assert model.meshes_count == 2
        assert model.joints_count == 2
        box = model.bounds(world)
        assert (box.lo.x, box.lo.y, box.lo.z) == (-5.0, 0.0, -5.0)
        assert (box.hi.x, box.hi.y, box.hi.z) == (5.0, 3.0, 5.0)

    # a model of other vertices does not take it
    with pytest.raises(RuntimeError):
        pyedge.Model(renderer, pyedge.STATIC_PNT).load(data)


def test_the_triangles_of_a_static_model_are_arrays_placed_by_the_world_matrix():
    renderer = pyedge.Renderer(backend="null")

    model = pyedge.Model(renderer, pyedge.STATIC_PTBNT)
    model.load_from_gltf(_asset_path("test_gltf_loder_plane.glb"))

    world = pyrove.mat4()
    world.identity()

    triangles, meshes = model.triangles(world)
    assert triangles.dtype == np.float32 and triangles.shape == (2, 3, 3)
    assert meshes.dtype == np.int32 and meshes.tolist() == [0, 0]
    bounds = model.bounds(world)
    assert np.allclose(triangles.reshape(-1, 3).min(axis=0), (bounds.lo.x, bounds.lo.y, bounds.lo.z), atol=1e-5)
    assert np.allclose(triangles.reshape(-1, 3).max(axis=0), (bounds.hi.x, bounds.hi.y, bounds.hi.z), atol=1e-5)

    world.translate(5.0, 0.0, 0.0)
    moved, _ = model.triangles(world)
    assert np.allclose(moved - triangles, (5.0, 0.0, 0.0), atol=1e-5)
    # the arrays are the caller's: they outlive the model and can be written
    del model
    moved[0, 0, 0] = 1.0


def test_load_model_gives_a_model_of_the_mesh_type_the_file_is(tmp_path):
    """A .edge file's meshes name the model's mesh type, a glTF's contents decide it: what opens any model need not know it."""
    renderer = pyedge.Renderer(backend="null")
    assert pyedge.load_model(renderer, _asset_path("test_gltf_loder_plane.glb")).mesh_type == pyedge.STATIC_PTBNT
    coloured = pyedge.load_model(renderer, _asset_path("test_vertex_colors.glb"))
    assert coloured.mesh_type == pyedge.STATIC_PTBNTC
    assert pyedge.load_model(renderer, _asset_path("test_skinned_groups.glb")).mesh_type == pyedge.SKINNED_PTBNJWT

    # coloured files, static and skinned, open as what they are
    coloured.save_to_file(str(tmp_path / "c.edge"))
    assert pyedge.load_model(renderer, str(tmp_path / "c.edge")).mesh_type == pyedge.STATIC_PTBNTC
    skinned = pyedge.Model(renderer, pyedge.SKINNED_PTBNJWTC)
    skinned.load_from_gltf(_asset_path("test_skinned_colors.glb"))
    skinned.save_to_file(str(tmp_path / "s.edge"))
    again = pyedge.load_model(renderer, str(tmp_path / "s.edge"))
    assert type(again) is pyedge.Model and again.mesh_type == pyedge.SKINNED_PTBNJWTC
    assert again.meshes_count == skinned.meshes_count

    with pytest.raises(ValueError):
        pyedge.load_model(renderer, _asset_path("test_white.png"))
    with pytest.raises(RuntimeError):
        pyedge.load_model(renderer, str(tmp_path / "not_there.edge"))


def test_a_model_drawn_as_instances_draws_each_instance_in_view():
    renderer = pyedge.Renderer(backend="null")
    scheduler = renderer.create_scheduler()
    cone = pyedge.Model(renderer, pyedge.STATIC_PTBNT)
    cone.load_from_gltf(_asset_path("cone.glb"))
    camera = pyedge.Camera()
    camera.set_orthographic_projection(10.0, 10.0, 0.1, 20.0)
    camera.look_at(pyrove.vec3(0, 0, 10), pyrove.vec3(0, 0, 0), pyrove.vec3(0, 1, 0))

    def at(x):
        m = pyrove.mat4()
        m.identity()
        m.translate(x, 0.0, 0.0)
        return m

    def flush():
        renderer.begin_frame()
        renderer.begin_pass(renderer.default_render_target)
        scheduler.flush()
        renderer.end_pass()
        renderer.finish_frame()

    cone.draw(scheduler, camera, at(0.0))
    flush()
    one = scheduler.executed_triangles_count
    assert one > 0
    # two in view and one far out of it: one draw call, the triangles of two cones drawn and of three offered
    cone.draw_instances(scheduler, camera, [at(-2.0), at(2.0), at(100.0)])
    flush()
    assert scheduler.visible_calls_count == 1
    assert scheduler.executed_triangles_count - one == 2 * one
    assert scheduler.offered_triangles_count - one == 3 * one
    cone.draw_instances(scheduler, camera, [])
    flush()
    assert scheduler.visible_calls_count == 0


def test_a_model_draws_into_the_scheduler_it_is_given():
    """The scheduler is the draw's, not the model's: one model, two schedulers, each flushing what was drawn into it."""
    renderer = pyedge.Renderer(backend="null")
    a, b = renderer.create_scheduler(), renderer.create_scheduler()
    cone = pyedge.Model(renderer, pyedge.STATIC_PTBNT)
    cone.load_from_gltf(_asset_path("cone.glb"))
    camera = pyedge.Camera()
    camera.set_orthographic_projection(10.0, 10.0, 0.1, 20.0)
    camera.look_at(pyrove.vec3(0, 0, 10), pyrove.vec3(0, 0, 0), pyrove.vec3(0, 1, 0))
    world = pyrove.mat4()
    world.identity()

    def offered(scheduler):
        renderer.begin_frame()
        renderer.begin_pass(renderer.default_render_target)
        scheduler.flush()
        renderer.end_pass()
        renderer.finish_frame()
        return scheduler.visible_calls_count + scheduler.invisible_calls_count

    cone.draw(a, camera, world)
    one = offered(a)
    assert one > 0
    cone.draw(a, camera, world)
    cone.draw(b, camera, world)
    cone.draw(b, camera, world)
    cone.draw(b, camera, world)
    assert offered(a) == one
    assert offered(b) == 3 * one


def test_a_scheduler_of_another_renderer_is_refused():
    renderer = pyedge.Renderer(backend="null")
    foreign = pyedge.Renderer(backend="null").create_scheduler()
    cone = pyedge.Model(renderer, pyedge.STATIC_PTBNT)
    cone.load_from_gltf(_asset_path("cone.glb"))
    camera = pyedge.Camera()
    world = pyrove.mat4()
    world.identity()
    with pytest.raises(ValueError, match="another renderer"):
        cone.draw(foreign, camera, world)
    with pytest.raises(ValueError, match="another renderer"):
        cone.draw_instances(foreign, camera, [world])


def test_a_model_takes_no_scheduler():
    renderer = pyedge.Renderer(backend="null")
    with pytest.raises(TypeError):
        pyedge.Model(renderer, renderer.create_scheduler(), pyedge.STATIC_PTBNT)
    with pytest.raises(TypeError):
        pyedge.ModelCache(renderer).load(_asset_path("cone.glb"), renderer.create_scheduler(), pyedge.STATIC_PTBNT)


# --- one Model, of the mesh type it is made with ---

_MESH_TYPES = {
    "STATIC_PNT": (False, "VERTEX_FORMAT_PNT"), "STATIC_PTBNT": (False, "VERTEX_FORMAT_PTBNT"),
    "STATIC_PTBNTC": (False, "VERTEX_FORMAT_PTBNTC"), "SKINNED_PNJWT": (True, "VERTEX_FORMAT_PNJWT"),
    "SKINNED_PTBNJWT": (True, "VERTEX_FORMAT_PTBNJWT"), "SKINNED_PTBNJWTC": (True, "VERTEX_FORMAT_PTBNJWTC"),
}


@pytest.mark.parametrize("name", sorted(_MESH_TYPES))
def test_a_mesh_type_is_whether_it_is_skinned_and_its_vertex_format(name):
    skinned, vertex_format = _MESH_TYPES[name]
    mesh_type = getattr(pyedge, name)
    assert (mesh_type.skinned, mesh_type.vertex_format) == (skinned, getattr(pyedge, vertex_format))
    same = pyedge.MeshType(skinned, getattr(pyedge, vertex_format))
    assert same == mesh_type and hash(same) == hash(mesh_type) and not (same != mesh_type)
    assert repr(mesh_type) == "pyedge." + name
    others = [getattr(pyedge, other) for other in _MESH_TYPES if other != name]
    assert all(mesh_type != other for other in others) and mesh_type not in others
    assert mesh_type != None and mesh_type != name and mesh_type != (skinned, getattr(pyedge, vertex_format))  # noqa: E711
    model = pyedge.Model(pyedge.Renderer(backend="null"), mesh_type)
    assert type(model) is pyedge.Model and model.mesh_type == mesh_type and model.meshes_count == 0


def test_a_model_of_a_mesh_type_no_mesh_is_of_is_refused():
    renderer = pyedge.Renderer(backend="null")
    for skinned, vertex_format in [(True, pyedge.VERTEX_FORMAT_PTBNT), (False, pyedge.VERTEX_FORMAT_PTBNJWT), (False, 0),
                                   (False, pyedge.VERTEX_FORMAT_PT)]:
        odd = pyedge.MeshType(skinned, vertex_format)
        assert "MeshType(" in repr(odd)
        with pytest.raises(ValueError):
            pyedge.Model(renderer, odd)
    for not_a_type in (None, "STATIC_PTBNT", 3, pyedge.VERTEX_FORMAT_PTBNT):
        with pytest.raises(TypeError):
            pyedge.Model(renderer, not_a_type)
    with pytest.raises(TypeError):
        pyedge.Model(renderer)


def test_a_model_loads_a_file_of_its_mesh_type_alone(tmp_path):
    renderer = pyedge.Renderer(backend="null")
    plain = pyedge.Model(renderer, pyedge.STATIC_PTBNT)
    plain.load_from_gltf(_asset_path("test_gltf_loder_plane.glb"))
    plain.save_to_file(str(tmp_path / "plain.edge"))
    for other in (pyedge.STATIC_PNT, pyedge.STATIC_PTBNTC, pyedge.SKINNED_PTBNJWT):
        with pytest.raises(RuntimeError, match="type"):
            pyedge.Model(renderer, other).load_from_file(str(tmp_path / "plain.edge"))
    same = pyedge.Model(renderer, pyedge.STATIC_PTBNT)
    same.load_from_file(str(tmp_path / "plain.edge"))
    assert same.meshes_count == plain.meshes_count > 0


@pytest.mark.parametrize("gone", ["StaticModelPNT", "StaticModelPTBNT", "StaticModelPTBNTC", "AnimatedModelPNJWT", "AnimatedModelPTBNJWT",
                                  "AnimatedModelPTBNJWTC"])
def test_the_six_model_classes_are_gone(gone):
    assert not hasattr(pyedge, gone)
