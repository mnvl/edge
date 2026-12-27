// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

// Contract of the tone curves (edge_tone.glsl): linear scene light in, linear display light of 0 to 1 out.  ACES as Narkowicz fitted
// it and Khronos PBR Neutral have published formulas, computed here apart; AgX is held to what a tone curve must do.  On every
// backend that draws.

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

#include <boost/test/unit_test.hpp>

#include "camera.h"
#include "draw_call.h"
#include "image.h"
#include "material.h"
#include "render_target.h"
#include "test_backends.h"
#include "test_fixture.h"
#include "test_shader_quad.h"
#include "texture.h"

using namespace edge;

namespace
{

enum Curve { ACES = 0, NEUTRAL = 1, AGX = 2 };

using Rgb = rove::vec<3>;

template <class F> std::vector<Rgb> curve_of(F &fixture, Curve curve, std::vector<Rgb> const &colours)
{
	ShaderQuad quad(fixture.renderer, "test_tone.frag");
	std::vector<Rgb> out;
	for (Rgb const &c : colours)
	{
		quad.material->set_extra_parameter(0, rove::vec<4>(c.x, c.y, c.z, 0));
		quad.material->set_extra_parameter(1, rove::vec<4>(float(curve), 0, 0, 0));
		out.push_back(quad.pixel());
	}
	return out;
}

float aces(float x)
{
	return std::clamp((x * (2.51f * x + 0.03f)) / (x * (2.43f * x + 0.59f) + 0.14f), 0.0f, 1.0f);
}

/// The Khronos PBR Neutral specification's steps.
Rgb neutral(Rgb c)
{
	float const start = 0.8f - 0.04f, desaturation = 0.15f;
	float const x = std::min({c.x, c.y, c.z});
	float const offset = x < 0.08f ? x - 6.25f * x * x : 0.04f;
	c = Rgb(c.x - offset, c.y - offset, c.z - offset);
	float const peak = std::max({c.x, c.y, c.z});
	if (peak < start)
		return c;
	float const d = 1 - start, new_peak = 1 - d * d / (peak + d - start);
	float const k = new_peak / peak;
	float const g = 1 - 1 / (desaturation * (peak - new_peak) + 1);
	return Rgb(c.x * k * (1 - g) + new_peak * g, c.y * k * (1 - g) + new_peak * g, c.z * k * (1 - g) + new_peak * g);
}

std::vector<Rgb> const colours = {{0, 0, 0}, {0.05f, 0.02f, 0.01f}, {0.18f, 0.18f, 0.18f}, {0.5f, 0.3f, 0.1f}, {1, 1, 1},
	{4, 0.5f, 0.2f}, {0.1f, 3, 8}, {60, 60, 60}};

void check_near(Rgb const &got, Rgb const &expected, float tolerance, size_t i)
{
	for (int c = 0; c < 3; ++c)
		BOOST_CHECK_MESSAGE(std::fabs(got.i[c] - expected.i[c]) <= tolerance,
			"colour " << i << " channel " << c << ": " << got.i[c] << ", expected " << expected.i[c]);
}

}

BOOST_AUTO_TEST_SUITE(tone)

BOOST_AUTO_TEST_CASE_TEMPLATE(aces_and_neutral_are_their_published_formulas, F, Backends)
{
	F fixture;
	BOOST_REQUIRE_MESSAGE(fixture.renderer, "renderer unavailable: " << fixture.error);
	std::vector<Rgb> const a = curve_of(fixture, ACES, colours), n = curve_of(fixture, NEUTRAL, colours);
	for (size_t i = 0; i < colours.size(); ++i)
	{
		check_near(a[i], Rgb(aces(colours[i].x), aces(colours[i].y), aces(colours[i].z)), 1e-3f, i);
		check_near(n[i], neutral(colours[i]), 1e-3f, i);
	}
}

BOOST_AUTO_TEST_CASE_TEMPLATE(agx_is_a_tone_curve, F, Backends)
{
	F fixture;
	BOOST_REQUIRE_MESSAGE(fixture.renderer, "renderer unavailable: " << fixture.error);
	std::vector<Rgb> greys;
	for (float v : {0.0f, 0.01f, 0.05f, 0.18f, 0.5f, 1.0f, 2.0f, 4.0f, 8.0f, 16.0f, 1000.0f})
		greys.push_back(Rgb(v, v, v));
	std::vector<Rgb> const out = curve_of(fixture, AGX, greys);
	for (size_t i = 0; i < out.size(); ++i)
	{
		BOOST_CHECK(out[i].x >= 0 && out[i].x <= 1);
		check_near(out[i], Rgb(out[i].x, out[i].x, out[i].x), 2e-3f, i);        // grey stays grey
		if (i)
			BOOST_CHECK_MESSAGE(out[i].x >= out[i - 1].x, "falls at " << greys[i].x);
	}
	BOOST_CHECK_SMALL(out.front().x, 2e-3f);
	BOOST_CHECK(out[3].x > 0.1f && out[3].x < 0.3f);       // middle grey stays in the middle
	BOOST_CHECK(out[5].x < 0.9f);                          // white is rolled off, not clipped
	BOOST_CHECK(out.back().x > 0.95f);
	// a very bright pure red goes toward white, as film does
	std::vector<Rgb> const red = curve_of(fixture, AGX, {{16, 0, 0}});
	BOOST_CHECK(red[0].x > 0.7f && red[0].y > 0.1f);
}

BOOST_AUTO_TEST_SUITE_END()
