# SPDX-License-Identifier: MIT
# Copyright (c) 2004-2026 Manvel Avetisian

"""Multisampled render targets through the bindings (RenderTargetFormat::samples)."""
import pytest

import pyedge


def test_samples_are_given_read_and_refused():
    renderer = pyedge.Renderer(backend="null")
    assert renderer.max_samples == 4
    formats = [pyedge.PixelFormat.A8R8G8B8]
    assert renderer.create_render_target(16, 16, formats, samples=4).samples == 4
    assert renderer.create_render_target(16, 16, formats).samples == 1
    for samples in (3, 8):
        with pytest.raises(ValueError):
            renderer.create_render_target(16, 16, formats, samples=samples)
    with pytest.raises(ValueError):
        renderer.create_render_target(16, 16, formats, readable_depth=True, samples=4)
