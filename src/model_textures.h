// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#pragma once

#include "image_compress.h"
#include "serialized_model.h"

namespace edge
{

/// Makes the textures of @p model what a game wants of them: every texture of 8 bits a texel becomes BC7 (or ASTC, @p codec) with its whole
/// mip chain (SerializedTexture::provided_mip_levels), as a DDS would bring.  Colour (diffuse, emissive) is judged and averaged as an eye
/// would, as sRGB when the texture is; normal maps are averaged as vectors; everything else (metallic-roughness, blend weights) is numbers.
/// ASTC's block is the use's: colour 6x6 (8x8 for a texture of 128 or less on a side), metallic-roughness 8x8, normal maps and blend
/// weights 4x4.  A texture the materials use in two of these ways becomes two, each once however many materials use it.  A texture that is
/// block-compressed already (a DDS) is left as it is.
///
/// @p bc7_rdo above 0 makes every level of BC7 with that lambda (compress_bc7(): it packs smaller, a little further from the picture).
///
/// std::runtime_error for a texture no material uses, one of a pixel format other than A8R8G8B8, X8R8G8B8 or a block-compressed one, one
/// whose texels are not as many as its size needs, or, for ASTC, one block-compressed otherwise; std::invalid_argument for a lambda below 0
/// or not finite, or one above 0 with ASTC; the model is then as it was.
void bake_textures(SerializedModel &model, TextureCodec codec = TextureCodec::BC7, float bc7_rdo = 0);

/// Makes every texture of 8 bits a texel whose longer side is over @p max_side texels the level of its mip chain that is not: halved,
/// averaged its use's way (as bake_textures() makes that level: colour as sRGB light when it is sRGB, normal maps as directions, the rest
/// as numbers), until it is within; its size, texels and nothing else change.  A texture within the limit is left byte for byte.
///
/// std::runtime_error for a texture over the limit that is block-compressed already (a DDS: it cannot be averaged), brings its own mips,
/// has texels not as many as its size needs, no material uses, or that materials use in two ways averaged differently; std::invalid_argument
/// for a limit below 1; the model is then as it was.
void limit_texture_size(SerializedModel &model, int max_side);

/// Takes out the textures no material uses, the others keeping their order and the materials their places in them.
void remove_unused_textures(SerializedModel &model);

/// The model without light of its own: no material has an emissive texture or colour any more, and the emissive textures nothing else uses
/// are gone.
void drop_emissive(SerializedModel &model);

}
