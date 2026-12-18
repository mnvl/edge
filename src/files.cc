// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#include "files.h"

#include <fstream>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <system_error>

namespace edge
{

namespace
{

std::mutex mutex;
std::shared_ptr<FileSource const> given;

std::shared_ptr<FileSource const> source()
{
	std::lock_guard const lock(mutex);
	return given;
}

}

void set_file_source(std::shared_ptr<FileSource const> source)
{
	std::lock_guard const lock(mutex);
	given = std::move(source);
}

std::optional<std::string> read_file(std::filesystem::path const &path)
{
	if (auto const from = source())
		return from->read(path);
	std::error_code error;
	if (!std::filesystem::is_regular_file(path, error))
		return std::nullopt;
	std::ifstream in(path, std::ios::binary);
	if (!in)
		throw std::runtime_error(path.string() + ": there, but cannot be opened");
	std::ostringstream bytes;
	bytes << in.rdbuf();
	if (in.bad())
		throw std::runtime_error(path.string() + ": cannot be read");
	return bytes.str();
}

bool has_file(std::filesystem::path const &path)
{
	if (auto const from = source())
		return from->has(path);
	std::error_code error;
	return std::filesystem::is_regular_file(path, error);
}

}
