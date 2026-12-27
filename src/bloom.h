// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#pragma once

// Bloom: what is brighter than a threshold in a picture, spread over a chain of ever smaller copies of it and added back over it.
// The picture is linear light (a half float target of the scene, before tone mapping).
//
//   bloom.render(scene->color_texture(), 1.0f);     // in a frame, outside a pass
//   renderer->begin_pass(window); copy.draw(scene->color_texture()); bloom.draw(0.1f); renderer->end_pass();

#include <memory>
#include <vector>

#include "forward.h"
#include "fullscreen_copy.h"

namespace edge
{

class Bloom
{
public:
	/// For a picture of `width` x `height`, spread over `levels` halvings: more reach farther.  std::invalid_argument for no renderer, no
	/// levels, or a size of which the smallest level would have no texel.
	Bloom(std::shared_ptr<Renderer> const &renderer, int width, int height, unsigned levels);

	/// Draws the chain of `source`'s light over `threshold` (its brightest channel), in passes of its own: in a frame, outside a pass
	/// (std::logic_error).  std::invalid_argument for no source, one not of the size Bloom was made for, or a threshold not 0 or more.
	void render(std::shared_ptr<Texture> const &source, float threshold);

	/// Adds what render() made, times `intensity`, over the whole target of the pass.  std::logic_error before any render() and outside a
	/// pass, std::invalid_argument for an intensity not 0 or more.
	void draw(float intensity);

private:
	std::shared_ptr<Renderer> renderer_;
	std::vector<std::shared_ptr<RenderTarget>> levels_;       // the way down, halving
	std::vector<std::shared_ptr<RenderTarget>> sums_;         // the way up: each level and all below it (but the smallest, itself)
	FullscreenCopy down_, up_, over_;
	int width_, height_;
	bool rendered_ = false;
};

}
