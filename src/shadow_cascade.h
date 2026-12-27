// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#pragma once

// A sun's shadow maps: the depths a view is split at, and the camera that draws each slice's map.  The maps are render targets of depth
// (RenderTargetFormat::readable_depth; layers for cascades), drawn with the cascade's camera and read by edge_shadow.glsl with its
// view_projection_matrix().

#include <memory>
#include <vector>

#include <rove/vec.h>

#include "forward.h"

namespace edge
{

/// The `count` + 1 depths that split a view from `near` to `far` into `count` slices: `logarithmic` of 0 makes them evenly deep, 1
/// each the same ratio deeper than the last (sharp shadows near the eye), and between is between.  std::invalid_argument unless
/// 0 < near < far, both finite, count is above 0 and logarithmic is 0 to 1.
std::vector<float> cascade_splits(float near, float far, unsigned count, float logarithmic);

struct ShadowCascade
{
	std::shared_ptr<Camera> camera;       // orthographic, along the light
	float texel_metres;                   // a map texel's side in the world: what a normal offset and a LOD go by
};

/// The camera of the map, `resolution` texels a side, of what `view` sees from depth `near` to `far`, under a light travelling along
/// `light_direction`; it holds as well what stands up to `caster_distance` up-light of that, to cast into it.  The map's size in the
/// world depends on the slice alone, not on where the view looks, and it moves by whole texels, so shadows do not shimmer.  `view` has a
/// projection of its set_..._projection() (symmetric).  std::invalid_argument unless 0 < near < far, the direction is finite and not
/// zero, the resolution above 2 and the caster distance 0 or more.
ShadowCascade fit_shadow_cascade(Camera const &view, float near, float far, rove::vec<3> const &light_direction, unsigned resolution,
	float caster_distance);

}
