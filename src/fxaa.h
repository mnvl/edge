// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#pragma once

#include "fullscreen_copy.h"

namespace edge
{

/// FullscreenCopy with the steps of hard edges smoothed (FXAA, after Timothy Lottes): for a picture as it will be shown, after tone
/// mapping and sRGB, drawn at its own size.  edge's built-in copy_vertex.spv and fxaa_fragment.spv.
class Fxaa
{
public:
	/// std::invalid_argument for no renderer.
	explicit Fxaa(std::shared_ptr<Renderer> const &renderer);

	/// As FullscreenCopy::draw().
	void draw(std::shared_ptr<Texture> const &source) { pass_.draw(source); }

private:
	FullscreenCopy pass_;
};

}
