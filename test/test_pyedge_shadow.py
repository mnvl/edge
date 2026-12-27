# SPDX-License-Identifier: MIT
# Copyright (c) 2004-2026 Manvel Avetisian

"""Shadow cascades through the bindings (shadow_cascade.h)."""
import pytest

import pyedge
import pyrove


def test_splits_and_a_fitted_cascade_reach_python():
    assert pyedge.cascade_splits(1.0, 81.0, 4, 1.0) == pytest.approx([1, 3, 9, 27, 81], rel=1e-5)
    view = pyedge.Camera()
    view.set_perspective_projection(1.0, 1.5, 0.1, 100.0)
    view.look_at(pyrove.vec3(0, 2, 0), pyrove.vec3(0, 2, 10), pyrove.vec3(0, 1, 0))
    cascade = pyedge.fit_shadow_cascade(view, 1.0, 20.0, pyrove.vec3(0, -1, 0), 512, 10.0)
    assert cascade.texel_metres > 0
    assert cascade.camera.view_projection_matrix is not None
    with pytest.raises(ValueError):
        pyedge.fit_shadow_cascade(view, 1.0, 20.0, pyrove.vec3(0, 0, 0), 512, 10.0)
    with pytest.raises(ValueError):
        pyedge.cascade_splits(1.0, 10.0, 0, 0.5)
