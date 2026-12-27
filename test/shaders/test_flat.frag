// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#version 450
#extension GL_GOOGLE_include_directive : require

// test_post.cc: extra_parameters[0], nothing else.

#include "edge.glsl"

layout(location = 0) out vec4 out_color;

void main()
{
	out_color = pc.extra_parameters[0];
}
