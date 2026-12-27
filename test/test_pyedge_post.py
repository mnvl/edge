# SPDX-License-Identifier: MIT
# Copyright (c) 2004-2026 Manvel Avetisian

"""Fxaa and Bloom through the bindings (fxaa.h, bloom.h)."""
import pytest

import pyedge


def test_the_passes_run_and_refuse():
    renderer = pyedge.Renderer(backend="null")
    source = renderer.create_render_target(32, 32)
    target = renderer.create_render_target(32, 32)
    fxaa = pyedge.Fxaa(renderer)
    bloom = pyedge.Bloom(renderer, 32, 32, 3)
    renderer.begin_frame()
    bloom.render(source.color_texture, 1.0)
    renderer.begin_pass(target)
    fxaa.draw(source.color_texture)
    bloom.draw(0.5)
    with pytest.raises(ValueError):
        bloom.draw(-1.0)
    renderer.end_pass()
    renderer.finish_frame()
    with pytest.raises(ValueError):
        pyedge.Bloom(renderer, 32, 32, 9)
