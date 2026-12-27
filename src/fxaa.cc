// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#include "fxaa.h"

namespace edge
{

Fxaa::Fxaa(std::shared_ptr<Renderer> const &renderer):
	pass_(renderer, "fxaa_fragment.spv")
{
}

}
