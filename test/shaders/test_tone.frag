// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#version 450
#extension GL_GOOGLE_include_directive : require

// test_tone.cc: edge_tone.glsl's curve extra_parameters[1].x of the colour extra_parameters[0].

#include "edge.glsl"
#include "edge_tone.glsl"

layout(location = 0) out vec4 out_color;

void main()
{
	vec3 c = pc.extra_parameters[0].rgb;
	int curve = int(pc.extra_parameters[1].x);
	out_color = vec4(curve == 0 ? edge_tone_aces(c) : curve == 1 ? edge_tone_neutral(c) : edge_tone_agx(c), 1.0);
}
