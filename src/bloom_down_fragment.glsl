// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#version 450
#extension GL_GOOGLE_include_directive : require

// Bloom's (bloom.h) way down: each texel the mean of the 4 x 4 texels of the source about it (four linear samples).  With
// extra_parameters[0].y 1, the first step, only what is over the threshold extra_parameters[0].x is taken.

#include "edge.glsl"

layout(location = EDGE_VARYING_TEXCOORD) in vec2 frag_texcoord0;
layout(location = 0) out vec4 out_color;

layout(set = 0, binding = EDGE_BINDING_DIFFUSE_TEXTURE_0) uniform sampler2D source;

void main()
{
	vec2 texel = 1.0 / vec2(textureSize(source, 0));
	vec3 sum = vec3(0.0);
	for (int i = 0; i < 4; ++i)
	{
		vec2 offset = vec2((i & 1) == 0 ? -1.0 : 1.0, (i & 2) == 0 ? -1.0 : 1.0) * texel;
		vec3 c = textureLod(source, clamp(frag_texcoord0 + offset, 0.5 * texel, 1.0 - 0.5 * texel), 0.0).rgb;
		if (pc.extra_parameters[0].y != 0.0)
		{
			float bright = max(c.r, max(c.g, c.b));
			c *= max(bright - pc.extra_parameters[0].x, 0.0) / max(bright, 1e-4);
		}
		sum += c;
	}
	out_color = vec4(0.25 * sum, 1.0);
}
