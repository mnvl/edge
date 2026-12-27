// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#version 450
#extension GL_GOOGLE_include_directive : require

// Bloom's (bloom.h) way up: a 3 x 3 tent over the smaller level (diffuse texture 0), times extra_parameters[0].x, plus, with
// extra_parameters[0].y 1, this level as it came down (diffuse texture 1).

#include "edge.glsl"

layout(location = EDGE_VARYING_TEXCOORD) in vec2 frag_texcoord0;
layout(location = 0) out vec4 out_color;

layout(set = 0, binding = EDGE_BINDING_DIFFUSE_TEXTURE_0) uniform sampler2D source;
layout(set = 0, binding = EDGE_BINDING_DIFFUSE_TEXTURE_1) uniform sampler2D level;

void main()
{
	vec2 texel = 1.0 / vec2(textureSize(source, 0));
	vec3 sum = vec3(0.0);
	for (int y = -1; y <= 1; ++y)
		for (int x = -1; x <= 1; ++x)
		{
			float weight = float((2 - abs(x)) * (2 - abs(y))) / 16.0;
			vec2 uv = clamp(frag_texcoord0 + vec2(x, y) * texel, 0.5 * texel, 1.0 - 0.5 * texel);
			sum += weight * textureLod(source, uv, 0.0).rgb;
		}
	sum *= pc.extra_parameters[0].x;
	if (pc.extra_parameters[0].y != 0.0)
		sum += textureLod(level, frag_texcoord0, 0.0).rgb;
	out_color = vec4(sum, 1.0);
}
