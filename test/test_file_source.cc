// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

// The file source (files.h): the disk until a program gives one; then every file edge reads by name (models, images, textures, fonts,
// shaders, for each renderer that draws) comes from it, a file it has not is not there even when the disk has it, and the disk is back
// when it is taken away.  The files here are at paths no disk has (/edge-virtual/...): read from the disk, they would not be found.

#include <boost/test/unit_test.hpp>

#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>

#include "files.h"
#include "font.h"
#include "image.h"
#include "model.h"
#include "static_model.h"
#include "serialized_model.h"
#include "null_renderer.h"
#include "texture.h"
#include "camera.h"
#include "draw_call.h"
#include "material.h"
#include "render_target.h"
#include "vertex_buffer.h"
#include "index_buffer.h"
#include "test_backends.h"
#include "test_fixture.h"

using namespace edge;

namespace
{

std::filesystem::path const VIRTUAL = "/edge-virtual";

std::string disk_bytes(std::filesystem::path const &path)
{
	std::ifstream in(path, std::ios::binary);
	if (!in)
		throw std::runtime_error(path.string() + ": not there for the test");
	std::ostringstream out;
	out << in.rdbuf();
	return out.str();
}

/// The files under VIRTUAL, each a real one's bytes (or its own), and which were read.
class Source: public FileSource
{
public:
	/// VIRTUAL / @p name holds the bytes of the disk's @p real.
	void put(std::string const &name, std::filesystem::path const &real) { files_[VIRTUAL / name] = disk_bytes(real); }
	/// Every file of the disk's @p dir under VIRTUAL / @p name.
	void mirror(std::string const &name, std::filesystem::path const &dir)
	{
		for (auto const &entry : std::filesystem::directory_iterator(dir))
			if (entry.is_regular_file())
				files_[VIRTUAL / name / entry.path().filename()] = disk_bytes(entry.path());
	}
	std::optional<std::string> read(std::filesystem::path const &path) const override
	{
		std::lock_guard const lock(mutex_);
		read_.insert(path);
		auto const found = files_.find(path);
		return found == files_.end() ? std::nullopt : std::optional(found->second);
	}
	bool has(std::filesystem::path const &path) const override { return files_.contains(path); }
	bool was_read(std::filesystem::path const &path) const
	{
		std::lock_guard const lock(mutex_);
		return read_.contains(path);
	}

private:
	std::map<std::filesystem::path, std::string> files_;
	mutable std::mutex mutex_;
	mutable std::set<std::filesystem::path> read_;
};

/// The source given for the test's time, the disk again after it.
struct Given
{
	explicit Given(std::shared_ptr<Source> const &source) { set_file_source(source); }
	~Given() { set_file_source(nullptr); }
};

std::string const DATA = TestFixture::graphic_sources_path() + "test/data/";

}

BOOST_AUTO_TEST_SUITE(file_source)

BOOST_AUTO_TEST_CASE(without_a_source_the_disk_is_read)
{
	auto const dir = unique_temp_directory("edge_file_source_");
	std::ofstream(dir / "a.bin", std::ios::binary) << std::string("x\0y", 3);
	BOOST_TEST(read_file(dir / "a.bin").value() == std::string("x\0y", 3));
	BOOST_TEST(has_file(dir / "a.bin"));
	BOOST_TEST(!read_file(dir / "none.bin").has_value());
	BOOST_TEST(!has_file(dir / "none.bin"));
	BOOST_TEST(!has_file(dir));                                         // a directory is not a file
	std::filesystem::remove_all(dir);
}

BOOST_AUTO_TEST_CASE(models_images_textures_and_fonts_are_read_from_the_source)
{
	auto const dir = unique_temp_directory("edge_file_source_");
	auto const renderer = std::make_shared<NullRenderer>(64, 64);
	{
		auto const figure = std::make_shared<StaticModelPTBNT>(renderer);    // a model file as edge writes them now
		figure->load_from_gltf(DATA + "test_figure.glb");
		figure->save_to_file((dir / "figure.edge").string());
	}
	auto const source = std::make_shared<Source>();
	source->put("m.edge", dir / "figure.edge");
	source->put("d.png", DATA + "test_directions.png");
	source->put("f.ttf", resolve_test_font_path());
	SerializedModel const disk = Model::read_file((dir / "figure.edge").string());
	std::filesystem::remove_all(dir);
	BOOST_REQUIRE(!disk.meshes.empty());
	Image<rove::rgba<uint8_t>> const disk_image = load_image<rove::rgba<uint8_t>>(DATA + "test_directions.png");
	Given const given(source);

	SerializedModel const model = Model::read_file((VIRTUAL / "m.edge").string());
	BOOST_TEST(model.meshes.size() == disk.meshes.size());
	BOOST_TEST(model.textures.size() == disk.textures.size());
	BOOST_TEST(model.materials.size() == disk.materials.size());

	auto const image = load_image<rove::rgba<uint8_t>>(VIRTUAL / "d.png");
	BOOST_TEST(image.width() == disk_image.width());
	BOOST_TEST(image.height() == disk_image.height());
	BOOST_TEST(std::memcmp(image.pixels(), disk_image.pixels(), image.count() * 4) == 0);

	auto const texture = Texture::load_from_file(renderer, (VIRTUAL / "d.png").string(), false);
	BOOST_TEST(texture->width() == disk_image.width());

	Font const font(VIRTUAL / "f.ttf", 20);
	BOOST_TEST(font.ascent() > 0);
	for (char const *name : {"m.edge", "d.png", "f.ttf"})
		BOOST_TEST(source->was_read(VIRTUAL / name), name);
}

BOOST_AUTO_TEST_CASE(a_file_the_source_has_not_is_not_there_though_the_disk_has_it)
{
	Given const given(std::make_shared<Source>());
	BOOST_TEST(!has_file(DATA + "test_directions.png"));
	BOOST_TEST(!read_file(DATA + "test_directions.png").has_value());
	try
	{
		Model::read_file(DATA + "test_format10_pbr.edge");
		BOOST_ERROR("a model read that the source has not");
	}
	catch (std::runtime_error const &e)
	{
		BOOST_TEST(std::string(e.what()).find("failed to open") != std::string::npos, e.what());     // not found: not read and refused
	}
	BOOST_CHECK_THROW(load_image<rove::rgba<uint8_t>>(DATA + "test_directions.png"), std::runtime_error);
	BOOST_CHECK_THROW(Font(resolve_test_font_path(), 20), std::runtime_error);
	auto const renderer = std::make_shared<NullRenderer>(64, 64);
	BOOST_CHECK_THROW(Texture::load_from_file(renderer, DATA + "test_directions.png", false), std::runtime_error);
	BOOST_CHECK_THROW(renderer->load_shader_program(EDGE_TEST_SHADER_DIR, "test_contract"), std::runtime_error);
}

BOOST_AUTO_TEST_CASE(the_disk_is_back_when_the_source_is_taken_away)
{
	{
		Given const given(std::make_shared<Source>());
		BOOST_TEST(!has_file(DATA + "test_directions.png"));
	}
	BOOST_TEST(has_file(DATA + "test_directions.png"));
	BOOST_TEST(load_image<rove::rgba<uint8_t>>(DATA + "test_directions.png").width() > 0);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(each_renderer_draws_with_shaders_read_from_the_source, Fixture, Backends)
{
	Fixture fixture;
	auto const &renderer = fixture.renderer;
	BOOST_REQUIRE_MESSAGE(renderer, "renderer unavailable: " << fixture.error);
	auto const source = std::make_shared<Source>();
	source->mirror("shaders", EDGE_TEST_SHADER_DIR);
	Given const given(source);

	// a quad over the whole target, of test_frame_constants.frag: the first vec4 of the frame's constants plus the second's x
	auto const vb = renderer->create_vertex_buffer(VertexTraits::of<VERTEX_PT>(), sizeof(VERTEX_PT) * 4);
	{
		auto mapping = vb->write(Contents::DISCARD);
		VERTEX_PT *v = mapping.template as<VERTEX_PT>().data();
		v[0].position = {-1, -1, 0};
		v[1].position = {1, -1, 0};
		v[2].position = {1, 1, 0};
		v[3].position = {-1, 1, 0};
		mapping.unmap();
	}
	auto const ib = renderer->create_index_buffer(IndexFormat::U16, sizeof(INDEX_U16) * 6);
	{
		auto mapping = ib->write(Contents::DISCARD);
		INDEX_U16 *i = mapping.template as<INDEX_U16>().data();
		i[0] = 0, i[1] = 1, i[2] = 2, i[3] = 0, i[4] = 2, i[5] = 3;
		mapping.unmap();
	}
	auto const camera = std::make_shared<Camera>();
	camera->set_orthographic_projection(2.0f, 2.0f, 0.0f, 2.0f);
	camera->look_at(rove::vec<3>(0, 0, 1), rove::vec<3>(0, 0, 0), rove::vec<3>(0, 1, 0));
	auto const target = renderer->create_render_target(8, 8, PixelFormat::R32G32B32A32F);
	auto const material = renderer->create_material();
	material->set_cull_mode(Material::CullMode::NONE);
	std::string const vertex = (VIRTUAL / "shaders" / "test_frame.vert.spv").string();
	std::string const fragment = (VIRTUAL / "shaders" / "test_frame_constants.frag.spv").string();
	material->set_shader_program(renderer->create_shader_program(vertex, fragment));
	float constants[8] = {0.25f, 0.5f, 0.75f, 1.0f, 0.125f, 0, 0, 0};
	renderer->set_frame_constants(constants, sizeof(constants));
	auto const draw = renderer->create_draw_call();
	draw->set_vertex_buffer(vb);
	draw->set_index_buffer(ib);
	draw->set_material(material);
	draw->set_camera(camera);
	draw->set_triangles_count(2);
	draw->set_always_visible(true);
	draw->commit();
	RenderPassClearState clear;
	renderer->begin_frame();
	renderer->begin_pass(target, clear);
	draw->execute();
	renderer->end_pass();
	renderer->finish_frame();

	auto const colour = target->color_texture();
	colour->download();
	auto mapping = colour->read();
	float const *centre = mapping.template as<float const>().data() + (4 * 8 + 4) * 4;
	BOOST_TEST(std::abs(centre[0] - 0.375f) < 0.01f);                  // drawn with the shaders the source has
	BOOST_TEST(std::abs(centre[1] - 0.5f) < 0.01f);
	BOOST_TEST(std::abs(centre[2] - 0.75f) < 0.01f);
	mapping.unmap();
	bool const read_from_source = source->was_read(vertex) || source->was_read(VIRTUAL / "shaders" / "test_frame.vert.es.glsl");
	BOOST_TEST(read_from_source);
}

BOOST_AUTO_TEST_SUITE_END()
