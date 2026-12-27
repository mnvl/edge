// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#include "bloom.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

#include "material.h"
#include "render_target.h"
#include "renderer.h"
#include "texture.h"

namespace edge
{

namespace
{

void add(Material &material)
{
	material.set_alpha_blend_enabled(true);
	material.set_src_blend_mode(Material::BlendMode::ONE);
	material.set_dest_blend_mode(Material::BlendMode::ONE);
}

void check_amount(float value, char const *what)
{
	if (!(value >= 0.0f) || !std::isfinite(value))
		throw std::invalid_argument(std::string("Bloom: ") + what + " of " + std::to_string(value) + ", not 0 or more");
}

}

Bloom::Bloom(std::shared_ptr<Renderer> const &renderer, int width, int height, unsigned levels):
	renderer_(renderer), down_(renderer, "bloom_down_fragment.spv"), up_(renderer, "bloom_up_fragment.spv"),
	over_(renderer, "bloom_up_fragment.spv"), width_(width), height_(height)
{
	if (levels == 0 || levels >= 31 || width <= 0 || height <= 0 || (std::min(width, height) >> levels) == 0)
		throw std::invalid_argument("Bloom: " + std::to_string(levels) + " levels of a picture of " + std::to_string(width) + " x " +
			std::to_string(height));
	for (unsigned i = 1; i <= levels; ++i)
		levels_.push_back(renderer_->create_render_target(width >> i, height >> i, PixelFormat::R16G16B16A16F));
	for (unsigned i = 1; i < levels; ++i)
		sums_.push_back(renderer_->create_render_target(width >> i, height >> i, PixelFormat::R16G16B16A16F));
	add(*over_.material());
}

void Bloom::render(std::shared_ptr<Texture> const &source, float threshold)
{
	if (!source)
		throw std::invalid_argument("Bloom::render: no source");
	check_amount(threshold, "a threshold");
	if (source->width() != width_ || source->height() != height_)
		throw std::invalid_argument("Bloom::render: a source of " + std::to_string(source->width()) + " x " + std::to_string(source->height())
			+ " for a Bloom of " + std::to_string(width_) + " x " + std::to_string(height_));
	for (std::size_t i = 0; i < levels_.size(); ++i)
	{
		down_.material()->set_extra_parameter(0, rove::vec<4>(threshold, i == 0 ? 1.0f : 0.0f, 0, 0));
		renderer_->begin_pass(levels_[i]);
		down_.draw(i == 0 ? source : levels_[i - 1]->color_texture());
		renderer_->end_pass();
	}
	up_.material()->set_extra_parameter(0, rove::vec<4>(1, 1, 0, 0));
	std::shared_ptr<Texture> below = levels_.back()->color_texture();
	for (std::size_t i = sums_.size(); i-- > 0;)
	{
		up_.material()->set_diffuse_texture(levels_[i]->color_texture(), 1);
		renderer_->begin_pass(sums_[i]);
		up_.draw(below);
		renderer_->end_pass();
		below = sums_[i]->color_texture();
	}
	rendered_ = true;
}

void Bloom::draw(float intensity)
{
	check_amount(intensity, "an intensity");
	if (!rendered_)
		throw std::logic_error("Bloom::draw: nothing rendered");
	// (the chain's levels add up: each counts once of `levels`)
	over_.material()->set_extra_parameter(0, rove::vec<4>(intensity / static_cast<float>(levels_.size()), 0, 0, 0));
	over_.draw((sums_.empty() ? levels_ : sums_).front()->color_texture());
}

}
