// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

// Reading a shadow map: a render target's readable depth set by set_global_shadow_texture, drawn with a camera whose
// view_projection_matrix() is `light` (a ShadowCascade's, shadow_cascade.h).  Both functions answer how lit the world point is, 1 to
// 0, over 3 x 3 comparisons; a point the map does not cover is lit.  `normal_offset` (metres; a texel or two) moves the point along its
// normal and `bias` (of the map's depth, 0 to 1) toward the light, against a surface shadowing itself.  Functions only.
//
//   #include "edge_shadow.glsl"

#ifndef EDGE_SHADOW_GLSL
#define EDGE_SHADOW_GLSL

// Where the map holds the point: its uv (row 0 the top, as edge draws) and depth.
vec3 edge_shadow_coords(mat4 light, vec3 position)
{
	vec4 clip = light * vec4(position, 1.0);
	vec3 ndc = clip.xyz / clip.w;
	return vec3(0.5 + 0.5 * ndc.x, 0.5 - 0.5 * ndc.y, ndc.z);
}

bool edge_shadow_covers(vec3 c)
{
	return all(greaterThanEqual(c, vec3(0.0))) && all(lessThanEqual(c, vec3(1.0)));
}

float edge_shadow(sampler2DShadow map, mat4 light, vec3 position, vec3 normal, float normal_offset, float bias)
{
	vec3 c = edge_shadow_coords(light, position + normal * normal_offset);
	if (!edge_shadow_covers(c))
		return 1.0;
	vec2 texel = 1.0 / vec2(textureSize(map, 0));
	float lit = 0.0;
	for (int y = -1; y <= 1; ++y)
		for (int x = -1; x <= 1; ++x)
			lit += texture(map, vec3(c.xy + vec2(x, y) * texel, c.z - bias));
	return lit / 9.0;
}

// The same of layer `layer` of an array of maps: a cascade, with its own matrix.
float edge_shadow_layer(sampler2DArrayShadow maps, int layer, mat4 light, vec3 position, vec3 normal, float normal_offset, float bias)
{
	vec3 c = edge_shadow_coords(light, position + normal * normal_offset);
	if (!edge_shadow_covers(c))
		return 1.0;
	vec2 texel = 1.0 / vec2(textureSize(maps, 0).xy);
	float lit = 0.0;
	for (int y = -1; y <= 1; ++y)
		for (int x = -1; x <= 1; ++x)
			lit += texture(maps, vec4(c.xy + vec2(x, y) * texel, float(layer), c.z - bias));
	return lit / 9.0;
}

#endif
