// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#version 450
#extension GL_GOOGLE_include_directive : require

// test_shadow.cc: how lit edge_shadow.glsl says this point of a floor is, by global shadow texture 0 (extra_parameters[0].x == 0) or
// layer extra_parameters[0].y of the array in slot 1.  The light's matrix is the frame constants'.

#include "edge.glsl"
#include "edge_shadow.glsl"

layout(location = 0) in vec3 frag_world;                 // test_world_position.vert
layout(location = 0) out vec4 out_color;

layout(set = 0, binding = EDGE_BINDING_FRAME_CONSTANTS) uniform Frame { mat4 light; } frame;
layout(set = 0, binding = EDGE_BINDING_GLOBAL_TEXTURE(0)) uniform sampler2DShadow shadow_map;
layout(set = 0, binding = EDGE_BINDING_GLOBAL_TEXTURE(1)) uniform sampler2DArrayShadow shadow_maps;

void main()
{
	vec3 up = vec3(0.0, 1.0, 0.0);
	float lit = pc.extra_parameters[0].x == 0.0
		? edge_shadow(shadow_map, frame.light, frag_world, up, 0.0, 0.002)
		: edge_shadow_layer(shadow_maps, int(pc.extra_parameters[0].y), frame.light, frag_world, up, 0.0, 0.002);
	out_color = vec4(lit, 0.0, 0.0, 1.0);
}
