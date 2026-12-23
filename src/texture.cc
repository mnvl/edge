// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "log.h"
#include "stb_image_write.h"

#include "renderer.h"
#include "serialized_model.h"
#include "texture.h"
#include "texture_io.h"

namespace edge
{

namespace
{

// stb_image returns RGBA [R,G,B,A]; edge textures are BGRA [B,G,R,A].
void swizzle_rgba_to_bgra(unsigned char *data, int width, int height)
{
	size_t const count = static_cast<size_t>(width) * static_cast<size_t>(height);
	for (size_t i = 0; i < count; ++i)
	{
		unsigned char *p = data + i * 4;
		std::swap(p[0], p[2]);
	}
}

void swizzle_bgra_to_rgba(unsigned char *data, int width, int height)
{
	swizzle_rgba_to_bgra(data, width, height);
}

bool ends_with_ci(std::string const &s, char const *suffix)
{
	size_t const suffix_len = std::strlen(suffix);
	if (s.size() < suffix_len)
	{
		return false;
	}
	for (size_t i = 0; i < suffix_len; ++i)
	{
		char a = s[s.size() - suffix_len + i];
		char b = suffix[i];
		if (a >= 'A' && a <= 'Z') a += 32;
		if (b >= 'A' && b <= 'Z') b += 32;
		if (a != b) return false;
	}
	return true;
}

}

Texture::Texture(int width, int height, PixelFormat pixel_format, TextureUsage const &usage):
	width_(width),
	height_(height),
	pixel_format_(pixel_format),
	usage_(usage),
	mip_levels_(1)
{
	if (width <= 0 || height <= 0)
		throw std::invalid_argument("a texture of " + std::to_string(width) + " x " + std::to_string(height));
	if (usage.array_layers < 0)
		throw std::invalid_argument(std::to_string(usage.array_layers) + " array layers");
	if (usage.provided_mip_levels > 0)
	{
		if (usage.mipmaps)
			throw std::invalid_argument("a texture is mipmapped or brings its mips, not both");
		int full = 1;
		for (int size = std::max(width, height); size > 1; size /= 2)
			++full;
		if (usage.provided_mip_levels > full)
			throw std::invalid_argument(std::to_string(usage.provided_mip_levels) + " mip levels for "
				+ std::to_string(width) + " x " + std::to_string(height));
		mip_levels_ = usage.provided_mip_levels;
	}
	if (usage.mipmaps)
	{
		if (is_block_compressed(pixel_format))
		{
			throw std::invalid_argument("block-compressed textures are not mipmapped from level 0");
		}
		for (int size = std::max(width, height); size > 1; size /= 2)
		{
			++mip_levels_;
		}
	}
}

Texture::~Texture() = default;

void Texture::download()
{
	if (usage_.array_layers > 0)
		throw std::logic_error("an array texture cannot be downloaded");
	if (pending_download_)
		throw std::logic_error("a texture whose download in a frame is pending is downloaded by Renderer::finish_downloads()");
}

void Texture::copy_level_rects(void const *from, void *to, int width, int height, PixelFormat pixel_format,
	std::vector<TextureRect> const &rects)
{
	if (is_block_compressed(pixel_format))
		throw std::logic_error("rectangles of a block-compressed texture");
	if (rects.empty())
	{
		std::memcpy(to, from, level_size(width, height, pixel_format, 0));
		return;
	}
	size_t const texel = level_size(1, 1, pixel_format, 0);
	for (TextureRect const &r : rects)
		for (int row = r.y; row < r.y + r.height; ++row)
		{
			size_t const offset = (size_t(row) * size_t(width) + size_t(r.x)) * texel;
			std::memcpy(static_cast<char *>(to) + offset, static_cast<char const *>(from) + offset, size_t(r.width) * texel);
		}
}

Mapping<Texture> Texture::write(std::vector<TextureRect> const &rects)
{
	if (rects.empty())
		throw std::invalid_argument("write(rects): no rectangles (write() writes the whole)");
	if (!usage_.keep_cpu_copy)
		throw std::logic_error("write(rects): a texture without its CPU copy (TextureUsage::keep_cpu_copy)");
	if (usage_.mipmaps || usage_.provided_mip_levels > 1 || mip_levels_ > 1 || usage_.array_layers > 0 || cube_)
		throw std::logic_error("write(rects): a texture with levels or layers is sent whole");
	if (is_block_compressed(pixel_format_))
		throw std::logic_error("write(rects): a block-compressed texture");
	for (TextureRect const &r : rects)
		if (r.x < 0 || r.y < 0 || r.width <= 0 || r.height <= 0 || r.x > width_ - r.width || r.y > height_ - r.height)
			throw std::out_of_range("write(rects): rectangle " + std::to_string(r.x) + ", " + std::to_string(r.y) + ", " +
				std::to_string(r.width) + " x " + std::to_string(r.height) + " is not inside a texture of " + std::to_string(width_) +
				" x " + std::to_string(height_));
	void *texels = do_lock(false);
	if (!unsent_whole_)
		unsent_rects_.insert(unsent_rects_.end(), rects.begin(), rects.end());
	return Mapping<Texture>(*this, {static_cast<std::byte *>(texels), cpu_size()});
}

std::vector<TextureRect> Texture::take_unsent()
{
	std::vector<TextureRect> rects;
	if (sent_ && !unsent_whole_)
		rects.swap(unsent_rects_);
	unsent_rects_.clear();
	unsent_whole_ = false;
	sent_ = true;
	return rects;
}

size_t Texture::cpu_size() const
{
	return levels_size(width_, height_, pixel_format_, std::max(1, usage_.provided_mip_levels)) * size_t(std::max(1, usage_.array_layers));
}

void const *Texture::cpu_copy(PixelFormat const *pixel_formats, size_t count) const
{
	if (usage_.array_layers > 0)
		throw std::logic_error("an array texture is not one image: its pixels cannot be viewed as one");
	if (std::find(pixel_formats, pixel_formats + count, pixel_format_) == pixel_formats + count)
	{
		throw std::logic_error("a texture of pixel format " + to_string(pixel_format_)
			+ " does not keep its texels as the pixels asked for");
	}

	// the CPU copy outlives the mapping: the view of it is good until the texture changes (pixels())
	return read().data();
}

std::shared_ptr<Texture> Texture::load_from_file(std::shared_ptr<Renderer> const &renderer, std::string const &filename,
	bool compress, TextureUsage const &usage) {
	std::ifstream in(filename, std::ios::binary);
	if (!in)
	{
		throw std::runtime_error("failed to load image: " + filename + " (no such file)");
	}
	std::vector<char> const bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	std::shared_ptr<Texture> texture;
	try
	{
		texture = load_from_memory(renderer, bytes.data(), bytes.size(), compress, usage);
	}
	catch (std::runtime_error const &e)
	{
		throw std::runtime_error("failed to load image: " + filename + " (" + e.what() + ")");
	}
	texture->filename_ = filename;
	return texture;
}

std::shared_ptr<Texture> Texture::load_from_memory(std::shared_ptr<Renderer> const &renderer, void const *data, size_t size,
	bool compress, TextureUsage const &usage) {
	TextureDecoding how;
	how.compress = compress;
	how.srgb = usage.srgb;
	how.mipmaps = usage.mipmaps;
	how.keep_cpu_copy = usage.keep_cpu_copy;
	return import_texture(decode_texture(data, size, how), renderer, usage.keep_cpu_copy);
}

size_t Texture::level_size(int width, int height, PixelFormat pixel_format, int level)
{
	// (a shift by the width of an int or more is not a number: past the last level there is one texel, as there is at it)
	int const w = level < 31 ? width >> level : 0, h = level < 31 ? height >> level : 0;
	return pixel_data_size(std::max(1, w), std::max(1, h), pixel_format);
}

size_t Texture::levels_size(int width, int height, PixelFormat pixel_format, int levels)
{
	size_t total = 0;
	for (int i = 0; i < levels; ++i)
		total += level_size(width, height, pixel_format, i);
	return total;
}

bool Texture::is_dds(void const *data, size_t size)
{
	return size >= 4 && std::memcmp(data, "DDS ", 4) == 0;
}

namespace
{

/// The texture a DDS of `d` makes: its levels as they are, sRGB as the file or `usage` says (never BC5), `layers` layers (0: not an array).
std::shared_ptr<Texture> dds_texture(std::shared_ptr<Renderer> const &renderer, DdsHeader const &d, int layers, TextureUsage const &usage)
{
	TextureUsage u = usage;
	u.mipmaps = false;
	u.provided_mip_levels = d.levels;
	u.srgb = d.format != PixelFormat::BC5 && (d.srgb || usage.srgb);
	u.array_layers = layers;
	return renderer->create_texture(d.width, d.height, d.format, u);
}

}

std::shared_ptr<Texture> Texture::load_dds(std::shared_ptr<Renderer> const &renderer, void const *data, size_t size, TextureUsage const &usage)
{
	DdsHeader const d = read_dds(data, size);
	std::shared_ptr<Texture> texture = dds_texture(renderer, d, d.layers > 1 ? d.layers : 0, usage);
	auto texels = texture->write(Contents::DISCARD);
	std::memcpy(texels.data(), static_cast<char const *>(data) + d.offset, d.data_size());
	texels.unmap();
	return texture;
}

std::shared_ptr<Texture> Texture::load_dds_array(std::shared_ptr<Renderer> const &renderer, std::vector<std::span<std::byte const>> const &files, TextureUsage const &usage)
{
	if (files.empty())
		throw std::runtime_error("DDS array: no files");
	std::vector<DdsHeader> dds;
	for (size_t k = 0; k < files.size(); ++k)
	{
		auto fail = [k](std::string const &why) { return std::runtime_error("DDS array: file " + std::to_string(k) + ": " + why); };
		DdsHeader d;
		try
		{
			d = read_dds(files[k].data(), files[k].size());
		}
		catch (std::runtime_error const &e)
		{
			throw fail(e.what());
		}
		if (d.layers != 1)
			throw fail("an array of " + std::to_string(d.layers) + " layers, not one 2D texture");
		DdsHeader const &first = dds.empty() ? d : dds.front();
		if (d.width != first.width || d.height != first.height)
			throw fail(std::to_string(d.width) + " x " + std::to_string(d.height) + ", file 0 is " + std::to_string(first.width) + " x " + std::to_string(first.height));
		if (d.format != first.format)
			throw fail("pixel format " + to_string(d.format) + ", file 0 has " + to_string(first.format));
		if (d.srgb != first.srgb)
			throw fail(std::string(d.srgb ? "sRGB" : "linear") + ", file 0 is " + (first.srgb ? "sRGB" : "linear"));
		if (d.levels != first.levels)
			throw fail(std::to_string(d.levels) + " levels, file 0 has " + std::to_string(first.levels));
		dds.push_back(d);
	}
	std::shared_ptr<Texture> texture = dds_texture(renderer, dds.front(), int(files.size()), usage);
	auto texels = texture->write(Contents::DISCARD);
	for (size_t k = 0; k < files.size(); ++k)
		std::memcpy(texels.data() + k * dds[k].data_size(), files[k].data() + dds[k].offset, dds[k].data_size());
	texels.unmap();
	return texture;
}

void Texture::save_to_file(Texture const &texture, std::string const &filename) {
	// (of 8 bits a channel, in the order they are stored: there is no one way to write the others as an image)
	PixelFormat const format = texture.pixel_format();
	if (format != PixelFormat::A8R8G8B8 && format != PixelFormat::X8R8G8B8)
		throw std::invalid_argument("save_to_file: a texture of pixel format " + to_string(format) + " is not 8-bit BGRA");

	bool const png = ends_with_ci(filename, ".png"), bmp = ends_with_ci(filename, ".bmp"), tga = ends_with_ci(filename, ".tga");
	bool const jpg = ends_with_ci(filename, ".jpg") || ends_with_ci(filename, ".jpeg");
	if (!png && !bmp && !tga && !jpg)
		throw std::invalid_argument("save_to_file: '" + filename + "' is not .png, .bmp, .tga, .jpg or .jpeg");

	int const w = texture.width();
	int const h = texture.height();
	size_t const pixel_count = static_cast<size_t>(w) * static_cast<size_t>(h);

	std::vector<unsigned char> rgba(pixel_count * 4);
	{
		auto const texels = texture.read();
		std::memcpy(rgba.data(), texels.data(), pixel_count * 4);
	}

	swizzle_bgra_to_rgba(rgba.data(), w, h);

	int result = 0;
	if (png)
		result = stbi_write_png(filename.c_str(), w, h, 4, rgba.data(), w * 4);
	else if (bmp)
		result = stbi_write_bmp(filename.c_str(), w, h, 4, rgba.data());
	else if (tga)
		result = stbi_write_tga(filename.c_str(), w, h, 4, rgba.data());
	else
		result = stbi_write_jpg(filename.c_str(), w, h, 4, rgba.data(), 95);

	if (!result)
	{
		throw std::runtime_error("failed to write image: " + filename);
	}
}

}
