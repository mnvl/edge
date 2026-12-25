// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#pragma once

// How edge uses the Vulkan Memory Allocator, the same wherever its header is read (vulkan_memory.cc, vulkan_memory_impl.cc; no other
// file of edge's includes it): Vulkan 1.0, as the instance edge makes, its functions the loader's, those of extensions looked up.

#define VMA_VULKAN_VERSION 1000000
#define VMA_STATIC_VULKAN_FUNCTIONS 1
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 1

#include <vulkan/vulkan.h>
