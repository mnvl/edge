// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#pragma once

#include <nanobind/nanobind.h>

namespace nb = nanobind;

void bind_camera(nb::module_ &m);
void bind_texture(nb::module_ &m);
void bind_shader_program(nb::module_ &m);
void bind_material(nb::module_ &m);
void bind_model_data(nb::module_ &m);
void bind_draw_call(nb::module_ &m);
void bind_animation(nb::module_ &m);
void bind_model(nb::module_ &m);
void bind_renderer(nb::module_ &m);
void bind_log(nb::module_ &m);
void bind_lod(nb::module_ &m);

