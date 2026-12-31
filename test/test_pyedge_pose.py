# SPDX-License-Identifier: MIT
# Copyright (c) 2004-2026 Manvel Avetisian

"""Poses through the bindings (pose.h): a model's joints captured, a clip read into them, blended and put back."""
from pathlib import Path

import numpy as np
import pytest

import pyedge

ASSET = Path(__file__).resolve().parent / "data" / "test_figure.glb"


def _model(renderer):
    model = pyedge.Model(renderer, pyedge.SKINNED_PTBNJWT)
    model.load_from_gltf(str(ASSET))
    return model


def _matrices(model):
    return np.array([model.joint(i).matrix.to_numpy() for i in range(model.joints_count)])


def test_a_clip_read_blended_and_applied():
    renderer = pyedge.Renderer(backend="null")
    played, posed = _model(renderer), _model(renderer)
    rest = posed.capture_pose()
    assert len(rest) == posed.joints_count
    time = played.animations[0].duration * 0.37
    played.animations[0].pose(time)
    there = posed.clip_pose(0, time, rest)
    posed.apply_pose(pyedge.blend_poses(rest, there, 1.0))
    np.testing.assert_allclose(_matrices(posed), _matrices(played), atol=1e-3)
    posed.apply_pose(pyedge.blend_poses(rest, there, 0.0))
    np.testing.assert_allclose(_matrices(posed), _matrices(_model(renderer)), atol=1e-3)

    with pytest.raises(ValueError):
        pyedge.blend_poses(rest, there, 2.0)
    with pytest.raises(ValueError):
        posed.joint_mask("no such joint")
    with pytest.raises(IndexError):
        posed.clip_pose(99, 0.0, rest)
