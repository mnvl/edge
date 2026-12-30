# SPDX-License-Identifier: MIT
# Copyright (c) 2004-2026 Manvel Avetisian

"""pyedge's names are the C++ ones: what reads a value is a property, a setter is the property and set_x(v) both, and the names and
arguments it had before 2026-11 (get_x, a set_x that is a verb now, writeonly) are gone."""

import pytest

import pyedge
import pyrove


def _renderer():
    return pyedge.create_renderer(backend="null")


def test_a_setter_is_set_x_and_the_property_both():
    material = _renderer().create_material()
    material.set_cull_mode(pyedge.CullMode.NONE)
    assert material.cull_mode == pyedge.CullMode.NONE
    material.cull_mode = pyedge.CullMode.CW
    assert material.cull_mode == pyedge.CullMode.CW


GONE = {
    pyedge.Camera: ("get_view_matrix", "get_inverted_view_matrix", "get_billboard_matrix", "get_projection_matrix",
                    "get_inverted_projection_matrix", "get_eye_point", "get_up_dir", "get_view_dir", "get_cross_dir", "set_eye_lookat_up"),
    pyedge.Material: ("get_diffuse_textures_count", "get_diffuse_texture", "get_shader_program", "get_parameters", "get_extra_parameter"),
    pyedge.Animation: ("set_time",),
    pyedge.Renderer: ("get_default_render_target", "get_last_pass_times_us", "get_pass_times_us"),
    pyedge.StaticModelPTBNT: ("set_animation_time", "get_bounds", "get_material", "set_all_material_shader_program",
                              "clear_all_material_shader_program", "set_all_material_extra_parameter", "get_joint"),
    pyedge.AnimatedModelPTBNJWT: ("set_animation_time", "get_bounds", "get_material", "get_joint"),
}


@pytest.mark.parametrize("cls,name", [(cls, name) for cls, names in GONE.items() for name in names])
def test_a_name_of_before_is_gone(cls, name):
    assert not hasattr(cls, name)


def test_what_the_names_of_before_did_is_still_there():
    camera = pyedge.Camera()
    camera.look_at(pyrove.vec3(0, 0, -5), pyrove.vec3(0, 0, 0), pyrove.vec3(0, 1, 0))
    assert (camera.eye_point.x, camera.eye_point.y, camera.eye_point.z) == (0, 0, -5)
    assert camera.view_matrix.to_numpy().shape == (4, 4)
    for cls in (pyedge.StaticModelPTBNT, pyedge.AnimatedModelPTBNJWT):
        for name in ("pose", "bounds", "material", "joint"):
            assert hasattr(cls, name), (cls, name)


def test_arguments_that_did_nothing_are_refused():
    renderer = _renderer()
    with pytest.raises(TypeError):
        renderer.create_index_buffer(12, writeonly=True)
    with pytest.raises(TypeError):
        renderer.create_vertex_buffer(pyedge.VERTEX_FORMAT_PT, 64, writeonly=True)
    with pytest.raises(TypeError):
        renderer.create_texture(4, 4, dynamic=True)
    assert renderer.create_index_buffer(12, dynamic=True).size == 12
    assert renderer.create_texture(4, 4).width == 4
