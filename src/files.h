// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#pragma once

// Where edge reads the files a program names to it: models (Model::read_file()), images (load_image()), textures
// (Texture::load_from_file()), fonts (Font) and shaders (Vulkan's SPIR-V, OpenGL ES's translations and their maps, and
// Renderer::load_shader_program()'s look for them).  The disk, unless the program gives a FileSource: a phone's game whose files are
// packed in its APK, read from there with no copy on the disk.  With a source given, it is all there is: a file it does not have is not
// looked for on the disk.  (A glTF and its buffers, and the directories edge looks for its own shaders in, are always the disk's.)

#include <filesystem>
#include <memory>
#include <optional>
#include <string>

namespace edge
{

class FileSource
{
public:
	virtual ~FileSource() = default;
	/// The bytes of the file at @p path; std::nullopt when there is none.  What goes wrong reading one that is there is thrown.
	virtual std::optional<std::string> read(std::filesystem::path const &path) const = 0;
	/// Whether there is a file at @p path.
	virtual bool has(std::filesystem::path const &path) const = 0;
};

/// The source edge reads its files from from now on; nullptr: the disk again.  Set it before edge reads anything (it is not changed
/// under a read going on on another thread).
void set_file_source(std::shared_ptr<FileSource const> source);
/// The bytes of the file at @p path, from the source set (the disk if none); std::nullopt when there is none.
std::optional<std::string> read_file(std::filesystem::path const &path);
/// Whether the source set (the disk if none) has a file at @p path: a regular file, on the disk.
bool has_file(std::filesystem::path const &path);

}
