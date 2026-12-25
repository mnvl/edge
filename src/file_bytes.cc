// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#include "file_bytes.h"

#include <algorithm>
#include <cstddef>
#include <istream>
#include <stdexcept>

namespace edge
{

std::vector<char> read_to_end(std::istream &in, std::string const &name)
{
	// (the size a file gives is where to begin, not what is believed: it may grow or be cut as it is read, and a pipe has none)
	std::size_t const PIECE = 1 << 20;
	std::istream::pos_type const start = in.tellg();
	std::size_t expected = 0;
	if (start != std::istream::pos_type(-1) && in.seekg(0, std::ios::end))
	{
		std::istream::pos_type const end = in.tellg();
		if (end != std::istream::pos_type(-1) && end > start && end - start < std::streamoff(1) << 40)      // (a folder's end is a number no file has)
			expected = std::size_t(end - start);
	}
	in.clear();
	if (start != std::istream::pos_type(-1))
		in.seekg(start);

	std::vector<char> bytes;
	std::size_t filled = 0;
	while (in)
	{
		// (one byte more than expected: the read that fills it all is the one that finds the end)
		bytes.resize(filled + (filled == 0 && expected > 0 ? expected + 1 : std::max(PIECE, filled)));
		in.read(bytes.data() + filled, std::streamsize(bytes.size() - filled));
		filled += std::size_t(in.gcount());
	}
	if (in.bad() || !in.eof())
		throw std::runtime_error("failed to read " + name);
	bytes.resize(filled);
	return bytes;
}

}
