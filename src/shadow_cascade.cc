// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#include "shadow_cascade.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

#include <rove/matrix.h>

#include "camera.h"

namespace edge
{

namespace
{

void check_depths(float near, float far)
{
	if (!(near > 0.0f) || !(far > near) || !std::isfinite(far))
		throw std::invalid_argument("a slice from " + std::to_string(near) + " to " + std::to_string(far) + ", not 0 < near < far");
}

}

std::vector<float> cascade_splits(float near, float far, unsigned count, float logarithmic)
{
	check_depths(near, far);
	if (count == 0)
		throw std::invalid_argument("cascade_splits: no cascades");
	if (!(logarithmic >= 0.0f && logarithmic <= 1.0f))
		throw std::invalid_argument("cascade_splits: logarithmic " + std::to_string(logarithmic) + ", not 0 to 1");
	std::vector<float> splits(count + 1);
	for (unsigned i = 0; i <= count; ++i)
	{
		float const t = static_cast<float>(i) / static_cast<float>(count);
		float const even = near + (far - near) * t, ratio = near * std::pow(far / near, t);
		splits[i] = even + (ratio - even) * logarithmic;
	}
	splits.front() = near;
	splits.back() = far;
	return splits;
}

ShadowCascade fit_shadow_cascade(Camera const &view, float near, float far, rove::vec<3> const &light_direction, unsigned resolution,
	float caster_distance)
{
	check_depths(near, far);
	float const light_length = length(light_direction);
	if (!(light_length > 0.0f) || !std::isfinite(light_length))
		throw std::invalid_argument("fit_shadow_cascade: a light of no direction");
	if (resolution <= 2)
		throw std::invalid_argument("fit_shadow_cascade: a map of " + std::to_string(resolution) + " texels");
	if (!(caster_distance >= 0.0f) || !std::isfinite(caster_distance))
		throw std::invalid_argument("fit_shadow_cascade: a caster distance of " + std::to_string(caster_distance));

	// the ball round the slice, in view space (+Z ahead): its size does not change as the view turns
	rove::matrix<4, 4> const &projection = view.projection_matrix();
	bool const orthographic = projection[3][3] != 0.0f;
	float const half_x = 1.0f / std::fabs(projection[0][0]), half_y = 1.0f / std::fabs(projection[1][1]);
	float const spread = half_x * half_x + half_y * half_y;       // of a corner from the axis, squared, at depth 1 (a perspective)
	float depth, radius;
	if (orthographic)
	{
		depth = (near + far) / 2;
		radius = std::sqrt(spread + (far - near) * (far - near) / 4);
	}
	else
	{
		// the centre on the axis equally far from the near corners and the far ones, or at the far end where that lies past it
		depth = std::min((near + far) * (1 + spread) / 2, far);
		radius = std::sqrt((far - depth) * (far - depth) + far * far * spread);
	}
	// (rounded up, so that rounding errors do not change the size from frame to frame; a texel to spare for the snapping)
	radius = std::ceil(radius * 16.0f) / 16.0f;
	float const half = radius * static_cast<float>(resolution) / static_cast<float>(resolution - 2);
	float const texel = 2 * half / static_cast<float>(resolution);

	rove::vec<3> const forward = light_direction * (1.0f / light_length);
	rove::vec<3> const up_hint = std::fabs(forward.y) < 0.99f ? rove::vec<3>(0, 1, 0) : rove::vec<3>(0, 0, 1);
	rove::vec<3> const right = rove::direction(cross(forward, up_hint));      // rove's lookat: right = forward x up
	rove::vec<3> const up = cross(right, forward);

	rove::vec<3> centre = rove::transform_point(view.inverted_view_matrix(), rove::vec<3>(0, 0, depth));
	float const x = dot(centre, right), y = dot(centre, up);
	centre += right * (std::floor(x / texel) * texel - x) + up * (std::floor(y / texel) * texel - y);

	ShadowCascade cascade{std::make_shared<Camera>(), texel};
	float const back = half + caster_distance;
	cascade.camera->set_orthographic_projection(2 * half, 2 * half, 0.0f, back + half);
	cascade.camera->look_at(centre - forward * back, centre, up);
	return cascade;
}

}
