// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#pragma once

#include "unistd.h"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <vector>
#include <stdexcept>
#include <string>

#include "renderer.h"
#include "scheduler.h"

namespace edge
{

/// What the tests share: where edge's own files are (test/, the shaders), the source tree the build was made from.
struct TestFixture {
	static std::string graphic_sources_path()
	{
		return std::string(EDGE_ROOT) + "/";
	}
};

/// A font the tests draw text with: $EDGE_TEST_FONT, else one of test/data or of the system's; std::runtime_error when there is none.
inline std::string resolve_test_font_path()
{
	char const *env_font = std::getenv("EDGE_TEST_FONT");
	if (env_font && env_font[0] != '\0')
	{
		return std::string(env_font);
	}

	std::vector<std::string> candidates;

	std::string const src = edge::TestFixture::graphic_sources_path();
	candidates.push_back(src + "test/data/arial.ttf");
	candidates.push_back(src + "test/data/DejaVuSans.ttf");
	candidates.push_back(src + "test/data/Roboto-Regular.ttf");

#if defined(__APPLE__)
	candidates.push_back("/System/Library/Fonts/Supplemental/Arial.ttf");
	candidates.push_back("/Library/Fonts/Arial.ttf");
	candidates.push_back("/System/Library/Fonts/Supplemental/Helvetica.ttc");
	candidates.push_back("/System/Library/Fonts/SFNS.ttf");
#elif defined(_WIN32)
	candidates.push_back("C:/Windows/Fonts/arial.ttf");
	candidates.push_back("C:/Windows/Fonts/segoeui.ttf");
#else
	candidates.push_back("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf");
	candidates.push_back("/usr/share/fonts/dejavu/DejaVuSans.ttf");
	candidates.push_back("/usr/local/share/fonts/DejaVuSans.ttf");
#endif

	for (auto const &candidate : candidates)
	{
		std::ifstream test_file(candidate.c_str(), std::ios::binary);
		if (test_file.good())
		{
			return candidate;
		}
	}

	throw std::runtime_error(
		"No usable font file found for the tests; set EDGE_TEST_FONT to an absolute .ttf/.ttc path");
}

/// The SPIR-V of a test's own shader, test/shaders/<name> (a .vert or a .frag) built by edge_add_shaders: a path the renderers take
/// as it is (and GLES finds the translation beside).
inline std::string test_shader(std::string const &name)
{
	return std::string(EDGE_TEST_SHADER_DIR) + "/" + name + ".spv";
}

/// A new directory of the test's own under the temporary one, <prefix>XXXXXX made unique (mkdtemp): never one another run of the same
/// test, in another build or process, writes into or removes at the same time.  std::runtime_error when it cannot be made.
inline std::filesystem::path unique_temp_directory(std::string const &prefix)
{
	std::string pattern = (std::filesystem::temp_directory_path() / (prefix + "XXXXXX")).string();
	if (!mkdtemp(pattern.data()))
		throw std::runtime_error("no directory " + pattern + " for the test's files");
	return pattern;
}

/// Flushes @p scheduler as a frame does: in a pass of its renderer, into the default target.
inline void flush_in_a_pass(std::shared_ptr<Scheduler> const &scheduler, bool clear = true)
{
	std::shared_ptr<Renderer> const renderer = scheduler->renderer();
	renderer->begin_frame();
	renderer->begin_pass(renderer->default_render_target());
	scheduler->flush(clear);
	renderer->end_pass();
	renderer->finish_frame();
}

}
