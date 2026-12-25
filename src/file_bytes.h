// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#pragma once

#include <iosfwd>
#include <string>
#include <vector>

namespace edge
{

/// What is left of @p in to its end, read in large pieces: a stream's iterators take it a byte at a time, which for a level's models is seconds.
/// std::runtime_error, which names @p name, when reading fails (a folder opened as a file, a bad disk).
std::vector<char> read_to_end(std::istream &in, std::string const &name);

}
