// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#version 450
#extension GL_GOOGLE_include_directive : require

// test_msaa.cc: the vertex's position is clip space, its depth too.

#include "edge.glsl"

layout(location = EDGE_LOCATION_POSITION) in vec3 in_position;

void main()
{
	gl_Position = vec4(in_position, 1.0);
}
