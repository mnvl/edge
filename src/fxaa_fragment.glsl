// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#version 450
#extension GL_GOOGLE_include_directive : require

// Fxaa's (fxaa.h): where the luma about a pixel differs enough, the pixel is averaged along the edge through it (FXAA, after Timothy
// Lottes' 2009 paper).  A material's textures repeat, so every sample is held half a texel inside.

#include "edge.glsl"

layout(location = EDGE_VARYING_TEXCOORD) in vec2 frag_texcoord0;
layout(location = 0) out vec4 out_color;

layout(set = 0, binding = EDGE_BINDING_DIFFUSE_TEXTURE_0) uniform sampler2D source;

vec3 at(vec2 uv, vec2 half_texel)
{
	return textureLod(source, clamp(uv, half_texel, 1.0 - half_texel), 0.0).rgb;
}

float luma(vec3 c)
{
	return dot(c, vec3(0.299, 0.587, 0.114));
}

void main()
{
	vec2 texel = 1.0 / vec2(textureSize(source, 0));
	vec2 half_texel = 0.5 * texel;
	vec2 uv = frag_texcoord0;
	vec3 centre = at(uv, half_texel);
	float m = luma(centre);
	float nw = luma(at(uv + vec2(-1.0, -1.0) * texel, half_texel));
	float ne = luma(at(uv + vec2(1.0, -1.0) * texel, half_texel));
	float sw = luma(at(uv + vec2(-1.0, 1.0) * texel, half_texel));
	float se = luma(at(uv + vec2(1.0, 1.0) * texel, half_texel));
	float lowest = min(m, min(min(nw, ne), min(sw, se)));
	float highest = max(m, max(max(nw, ne), max(sw, se)));
	if (highest - lowest < max(1.0 / 16.0, highest / 8.0))
	{
		out_color = vec4(centre, 1.0);
		return;
	}
	vec2 along = vec2(-((nw + ne) - (sw + se)), (nw + sw) - (ne + se));
	float reduce = max((nw + ne + sw + se) * (1.0 / 32.0), 1.0 / 128.0);
	float scale = 1.0 / (min(abs(along.x), abs(along.y)) + reduce);
	along = clamp(along * scale, vec2(-8.0), vec2(8.0)) * texel;
	vec3 near = 0.5 * (at(uv - along / 6.0, half_texel) + at(uv + along / 6.0, half_texel));
	vec3 far = 0.5 * near + 0.25 * (at(uv - along * 0.5, half_texel) + at(uv + along * 0.5, half_texel));
	float l = luma(far);
	out_color = vec4(l < lowest || l > highest ? near : far, 1.0);
}
