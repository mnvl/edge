// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#include <algorithm>
#include <cmath>
#include <fstream>
#include <span>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

#include "file_bytes.h"
#include "stb_truetype.h"
#include "font.h"

namespace edge
{

namespace
{

/// The code points of UTF-8 text.  What is not UTF-8 is std::invalid_argument: a byte that starts nothing, a character cut off, one
/// written longer than it needs, a surrogate half, a code point past U+10FFFF.  (Each byte was a Latin-1 character.)
std::vector<int> code_points(std::string const &text)
{
	std::vector<int> out;
	out.reserve(text.size());
	auto const refuse = [&](size_t at, char const *why)
	{
		throw std::invalid_argument("text that is not UTF-8 (" + std::string(why) + " at byte " + std::to_string(at) + ")");
	};
	for (size_t i = 0; i < text.size();)
	{
		unsigned char const lead = static_cast<unsigned char>(text[i]);
		int length, cp;
		if (lead < 0x80) { length = 1; cp = lead; }
		else if ((lead & 0xe0) == 0xc0) { length = 2; cp = lead & 0x1f; }
		else if ((lead & 0xf0) == 0xe0) { length = 3; cp = lead & 0x0f; }
		else if ((lead & 0xf8) == 0xf0) { length = 4; cp = lead & 0x07; }
		else refuse(i, "a byte that starts no character");
		if (i + length > text.size())
			refuse(i, "a character cut off");
		for (int k = 1; k < length; ++k)
		{
			unsigned char const next = static_cast<unsigned char>(text[i + k]);
			if ((next & 0xc0) != 0x80)
				refuse(i + k, "a character's byte that does not continue it");
			cp = (cp << 6) | (next & 0x3f);
		}
		static int const least[] = {0, 0, 0x80, 0x800, 0x10000};
		if (cp < least[length])
			refuse(i, "a character written longer than it needs");
		if (cp >= 0xd800 && cp <= 0xdfff)
			refuse(i, "a surrogate half");
		if (cp > 0x10ffff)
			refuse(i, "a code point past U+10FFFF");
		out.push_back(cp);
		i += length;
	}
	return out;
}

}

struct Font::Impl
{
	std::string data;
	stbtt_fontinfo info;
	float scale;
	int ascent, descent;
};

namespace
{

std::string bytes_of(std::filesystem::path const &path)
{
	std::ifstream file(path, std::ios::binary);
	if (!file)
		throw std::runtime_error(path.string() + ": no such font");
	std::vector<char> const bytes = read_to_end(file, "font " + path.string());
	return std::string(bytes.begin(), bytes.end());
}

}

Font::Font(std::filesystem::path const &path, float pixels): Font(from_bytes(bytes_of(path), pixels, path.string()))
{
}

Font Font::from_bytes(std::string bytes, float pixels, std::string const &name)
{
	auto impl = std::make_unique<Impl>();
	impl->data = std::move(bytes);
	unsigned char const *const data = reinterpret_cast<unsigned char const *>(impl->data.data());
	int const offset = impl->data.size() < 12 ? -1 : stbtt_GetFontOffsetForIndex(data, 0);          // (12: a font file's header)
	if (offset < 0 || !stbtt_InitFont(&impl->info, data, offset))
		throw std::runtime_error(name + ": not a font stb_truetype reads");
	impl->scale = stbtt_ScaleForMappingEmToPixels(&impl->info, pixels);
	int ascent = 0, descent = 0, gap = 0;
	stbtt_GetFontVMetrics(&impl->info, &ascent, &descent, &gap);
	impl->ascent = int(std::ceil(ascent * impl->scale));             // as FreeType rounds its metrics: out
	impl->descent = int(std::ceil(-descent * impl->scale));
	return Font(std::move(impl));
}

Font::Font(std::unique_ptr<Impl> impl): impl_(std::move(impl))
{
}

Font::~Font() = default;
Font::Font(Font &&) noexcept = default;
Font &Font::operator=(Font &&) noexcept = default;

int Font::ascent() const
{
	return impl_->ascent;
}

int Font::descent() const
{
	return impl_->descent;
}

float Font::advance(std::string const &line) const
{
	std::vector<int> const text = code_points(line);
	float x = 0;
	for (size_t i = 0; i < text.size(); ++i)
	{
		int const c = text[i];
		int advance = 0, lsb = 0;
		stbtt_GetCodepointHMetrics(&impl_->info, c, &advance, &lsb);
		x += advance * impl_->scale;
		if (i + 1 < text.size())
			x += impl_->scale * stbtt_GetCodepointKernAdvance(&impl_->info, c, text[i + 1]);
	}
	return x;
}

TextMask Font::rasterise(std::string const &line) const
{
	stbtt_fontinfo const &info = impl_->info;
	float const scale = impl_->scale;
	std::vector<int> const text = code_points(line);
	TextMask mask{Image<uint8_t>(int(std::ceil(advance(line))) + 2, impl_->ascent + impl_->descent + 1)};
	int const width = mask.coverage.width(), height = mask.coverage.height();
	std::vector<unsigned char> glyph;
	float pen = 0;
	for (size_t i = 0; i < text.size(); ++i)
	{
		int const c = text[i];
		float const shift = pen - std::floor(pen);
		int x0, y0, x1, y1;
		stbtt_GetCodepointBitmapBoxSubpixel(&info, c, scale, scale, shift, 0, &x0, &y0, &x1, &y1);
		int const w = x1 - x0, h = y1 - y0;
		if (w > 0 && h > 0)
		{
			glyph.assign(size_t(w) * h, 0);
			stbtt_MakeCodepointBitmapSubpixel(&info, glyph.data(), w, h, w, scale, scale, shift, 0, c);
			int const left = int(std::floor(pen)) + x0, top = impl_->ascent + y0;
			for (int gy = 0; gy < h; ++gy)
				for (int gx = 0; gx < w; ++gx)
				{
					int const mx = left + gx, my = top + gy;
					if (mx < 0 || my < 0 || mx >= width || my >= height)
						continue;
					uint8_t &m = mask.coverage(mx, my);
					m = std::max(m, glyph[size_t(gy) * w + gx]);            // glyphs that touch: the more covered
				}
		}
		int advance = 0, lsb = 0;
		stbtt_GetCodepointHMetrics(&info, c, &advance, &lsb);
		pen += advance * scale;
		if (i + 1 < text.size())
			pen += scale * stbtt_GetCodepointKernAdvance(&info, c, text[i + 1]);
	}
	mask.left = width;
	mask.top = height;
	for (int my = 0; my < height; ++my)
		for (int mx = 0; mx < width; ++mx)
			if (mask.coverage(mx, my))
			{
				mask.left = std::min(mask.left, mx);
				mask.top = std::min(mask.top, my);
				mask.right = std::max(mask.right, mx + 1);
				mask.bottom = std::max(mask.bottom, my + 1);
			}
	if (mask.right == 0)                                           // no ink: spaces
		mask.left = mask.top = 0;
	return mask;
}

}
