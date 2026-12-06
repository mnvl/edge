// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

// bc7enc_rdo's ert.cpp (its entropy reduction: CMakeLists.txt, edge_bc7enc) built with what its ert.h takes for granted: it names uint8_t
// and uint32_t without <stdint.h>, which libc++ (macOS) brings in through <vector> and libstdc++ (GCC's, Linux) does not.

#include <cstdint>

using std::uint32_t;
using std::uint8_t;

#include <ert.cpp>
