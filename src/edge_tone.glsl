// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

// Tone curves: linear scene light (exposure applied) in, linear display light of 0 to 1 out; edge_srgb_encode (edge_brdf.glsl) after,
// where the target is not an sRGB one.  Functions only: it declares nothing bound.
//
//   #include "edge_tone.glsl"

#ifndef EDGE_TONE_GLSL
#define EDGE_TONE_GLSL

// ACES's filmic curve as Krzysztof Narkowicz fitted it: contrasty, saturated colours turn toward yellow and cyan.
vec3 edge_tone_aces(vec3 x)
{
	return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

// Khronos PBR Neutral: a material's colour comes out as it is up to about 0.76, highlights roll off and pale.
vec3 edge_tone_neutral(vec3 c)
{
	const float start = 0.8 - 0.04;
	const float desaturation = 0.15;
	float x = min(c.r, min(c.g, c.b));
	float offset = x < 0.08 ? x - 6.25 * x * x : 0.04;
	c -= offset;
	float peak = max(c.r, max(c.g, c.b));
	if (peak < start)
		return c;
	float d = 1.0 - start;
	float new_peak = 1.0 - d * d / (peak + d - start);
	c *= new_peak / peak;
	float g = 1.0 - 1.0 / (desaturation * (peak - new_peak) + 1.0);
	return mix(c, vec3(new_peak), g);
}

// AgX (Troy Sobotka's, in Benjamin Wrensch's minimal fit, no look): soft, bright colours go to white as on film.
vec3 edge_tone_agx(vec3 c)
{
	const mat3 inset = mat3(
		0.842479062253094, 0.0423282422610123, 0.0423756549057051,
		0.0784335999999992, 0.878468636469772, 0.0784336,
		0.0792237451477643, 0.0791661274605434, 0.879142973793104);
	const mat3 outset = mat3(
		1.19687900512017, -0.0528968517574562, -0.0529716355144438,
		-0.0980208811401368, 1.15190312639708, -0.0980434501171241,
		-0.0990297440797205, -0.0989611768448433, 1.15107367264116);
	const float lowest = -12.47393, highest = 4.026069;       // stops about middle grey
	vec3 x = clamp(log2(max(inset * c, vec3(1e-10))), lowest, highest);
	x = (x - lowest) / (highest - lowest);
	vec3 x2 = x * x;
	vec3 x4 = x2 * x2;
	x = 15.5 * x4 * x2 - 40.14 * x4 * x + 31.96 * x4 - 6.868 * x2 * x + 0.4298 * x2 + 0.1191 * x - 0.00232;
	return pow(clamp(outset * x, 0.0, 1.0), vec3(2.2));
}

#endif
