# Changelog

All notable changes to edge are written here. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/);
versions follow [Semantic Versioning](https://semver.org/).

## [Unreleased]

### Fixed

- Materials' textures are filtered anisotropically (8, as by Vulkan and Metal) by the OpenGL ES renderer too, WebGL's with it, where
  `GL_EXT_texture_filter_anisotropic` is there: a ground seen low was a blur. Not on llvmpipe, which samples NaN with it.
- A phone held sideways got a swapchain with its sides exchanged (1080x2400 for a window of 2400x1080): the picture was squeezed into it
  and stretched again by the compositor, with less than half of its detail across. Android reports `currentExtent` as the window lies, and
  `present()` turned it all the same. Now it is turned only where it lies across the window, whose size `present()` is given.
- The binormal edge makes for a glTF mesh that brings no `TANGENT` (`generate_tangent_space()`) goes up the picture, against v, as glTF
  has it and as a mesh that does bring `TANGENT` always had it. It went down the picture, so the green of a normal map was read upside
  down on every such mesh: what stands out was lit from above as if it were a dent. **A shader or a picture that made up for it (a
  binormal turned round, green turned over) must stop doing so.** `.edge` is version 17: a file converted before holds the old binormals
  and is refused; convert it again from its glTF.

## [3.2.0] - 2026-12-31

### Added

- `Model::for_each_triangle(world, lod, visit)`: each triangle the model would draw, placed, at the current pose (a skinned mesh
  skinned), with its mesh's number; pyedge's `Model.triangles(world, lod)` gives them as a float32 array `(n, 3, 3)` and an int32 array
  of the meshes. What a program builds of them (an octree, a navigation mesh, a physics shape) is its own.
- A model made by hand, as data: `add_geometry(model, name, format, vertices, indices, material)` adds a static mesh of the vertex
  components of your choice and a joint that holds it to a `ModelData`, `append_geometry()` more triangles to a mesh, in a group of
  their own (`model_data.h`). pyedge: `ModelData` (`add_material`, `add_geometry`, `append_geometry` of numpy arrays, `write_file`,
  `read_file`) and `load(data)` of every model class, so that a model made in Python is drawn without a file between.
- Multisampled render targets: `RenderTargetFormat::samples` (1, 2, 4 or 8; `Renderer::max_samples()`), resolved into the colour
  textures when a pass ends; `RenderTarget::samples()` (pyedge: `samples=`, `max_samples`).
- `Fxaa` (smooths the steps of hard edges of a finished picture) and `Bloom` (spreads light over a threshold and adds it back), passes
  like `FullscreenCopy` (pyedge too). `FullscreenCopy` takes a fragment shader of your own and gives its material.
- Poses as data (`pose.h`): `capture_pose()`, `clip_pose()` reads a clip without moving the model, `blend_poses()` cross-fades two, all
  joints or those of a `joint_mask()`, and `apply_pose()` puts one on the model (pyedge: methods of a model, and `blend_poses`).
- Sun shadows: `cascade_splits()` and `fit_shadow_cascade()` (`shadow_cascade.h`, pyedge too), a map's camera that does not shimmer, and
  `edge_shadow.glsl` to read it (3 x 3 comparisons, a single map or a layer of an array). `Camera.view_projection_matrix` in pyedge.
- `edge_tone.glsl`: tone curves for a shader of your own, `edge_tone_aces`, `edge_tone_neutral` (Khronos PBR Neutral) and `edge_tone_agx`.
- `metres_per_pixel(camera, height, box)` and `largest_scale(world)`: what `lod_level()` needs of a placed thing (pyedge too).

### Changed

- One `Model`, of meshes of the `MeshType` it is made with: `Model(renderer, STATIC_PTBNT)` (`mesh_type.h`: `STATIC_PNT`,
  `STATIC_PTBNT`, `STATIC_PTBNTC`, `SKINNED_PNJWT`, `SKINNED_PTBNJWT`, `SKINNED_PTBNJWTC`; any other type is `std::invalid_argument`,
  `Model::has_meshes_of()` asks). The six classes that only said the type are gone: `StaticModelPNT`, `StaticModelPTBNT`,
  `StaticModelPTBNTC`, `AnimatedModelPNJWT`, `AnimatedModelPTBNJWT`, `AnimatedModelPTBNJWTC` (`BasicStaticModel<V>`,
  `BasicAnimatedModel<V>`, `static_model.h`, `animated_model.h`). `ModelCache::load(file, mesh_type)` takes the type (it was
  `load<M>(file)`) and gives a `Model`; `load_model()` gives one of the type the file's meshes are. The meshes are as they were
  (`StaticMeshPTBNT`, `AnimatedMeshPTBNJWT`, ...). pyedge: `Model(renderer, pyedge.STATIC_PTBNT)`, `Model.mesh_type`, `MeshType`,
  the six constants, `ModelCache.load(filename, mesh_type)`.
- `Mesh::set_vertices(vertices, format)` and `set_indices(indices)` take spans (they took a pointer and a count); no vertices is
  `std::invalid_argument`.
- A glTF is read by `read_gltf(file, options, type)` and refused with `GltfLoadError`: `GltfLoader`, a class of one static function, is
  gone (`GltfLoader::read`, `GltfLoader::load_error`).
- `Renderer::create_vertex_buffer_of<V>(count)` and `create_index_buffer_of<I>(count)` give the buffers themselves: `VertexArray<V>` and
  `IndexArray<I>`, which held a buffer and added nothing to it, are gone with `create_vertex_array` and `create_index_array`.
- A mesh's type is `MeshType` (`mesh_type.h`): whether it is skinned and its vertex format, two fields. It was a string,
  `"static_mesh:<number>"`, made and parsed back. `MeshData::type`, `Mesh::type()`, `Model::mesh_type()`,
  `BasicStaticMesh<V>::class_type()` and `GltfLoader::read(file, options, type)` take the place of `serialization_type`,
  `serialization_type()`, `mesh_serialization_type()`, `class_serialization_type()`, `static_mesh_type()` and
  `serialized_vertex_format()`; `describe(type)` says it in an error ("static mesh of position|normal|texcoords").
- A joint has one matrix in its parent, `Joint::local`, which a clip's sampler and `apply_pose()` write; `Joint::matrix` is still where it
  is in the model. It had a list of transforms named by a `sid`, of which glTF made exactly one, and a sampler found its target by the
  string. `Sampler::set_target(joint)` takes the joint alone. `.edge` is version 16.
- `.edge` version 15, and only it is read (convert models again): the file is laid out by edge itself (`src/model_file.h`, which says
  the layout in a dozen lines), not by cereal's binary archive, and cereal is no longer a dependency (fetched, Conan's or vcpkg's).
  The bytes are what they were but for an optional (a skinned mesh's pose box), which is now "whether it is there, then it". Reading is as
  fast as it was (a 5.5 MB model: 0.5 ms to its structures either way, on an M-series Mac). `Model::write_file` throws when the file
  cannot be written whole.
- `Fxaa` and `Bloom` are in a library of their own, `edge::fx` (`libedge_fx`), and no longer in `edge::edge`: link it where they are
  used. Their headers and shaders are where they were, and pyedge has them as before. CONTRIBUTING.md says what the core takes.
- `SerializedModel` and its parts are `ModelData`, `MeshData`, `TextureData`, `MaterialData`, `TrianglesData`, `LodData`,
  `CustomAttributeData`, `JointData`, `JointTransformData`, `SamplerData` and `AnimationData`, in `model_data.h` (it was
  `serialized_model.h`); `SERIALIZED_KEY_VALUES` is `SAMPLER_KEY_VALUES`. They are the model in memory, not only what a file holds.
- A `Camera` keeps its view-projection matrix and its frustum (`view_projection_matrix()`, `frustum()`) until one of its matrices changes, and a `DrawCall` whether its camera sees it from its
  `commit()`: neither is worked out for each draw. A material's textures are checked when it is first bound in a draw list, not at each draw.
- `LodOptions::prune` is an enum, `LodOptions::Prune::None`, `Stuck` or `All`, not a bool.
- A box given with `BasicAnimatedMesh::set_pose_bounds()` holds the mesh in the poses made by hand too, until its vertices change: nothing is worked out of the vertices to
  cull it. (The box `compute_pose_bounds()` finds is the clips', and does not.) Skinning on the CPU sums the bones' matrices once a vertex, as the shader does, not once for the
  position and each direction.
- `.edge` version 14, and only it is read: a file is read by the edge that wrote it (convert a model again from its glTF). A clip's
  sampler keeps its keys as two arrays, `SerializedSampler::times` and `values` (`SERIALIZED_KEY_VALUES`, ten numbers a key), each read
  in one copy; `SerializedKeyframe` is gone. A key no longer has a length and an allocation of its own: a game's player model with its
  clips some 7 % smaller. `MODEL_BINARY_OLDEST_VERSION` is gone.
- `FramePresenter::present` no longer waits for the GPU to finish the frame it shows (`submit_frame()`, not `finish_frame()`): with several
  frames in flight the host goes on to the next. Read `picture()` as any texture a submitted frame draws into.
- `VulkanRenderer::present` waits for the oldest copy into the window, and only when as many as the frames in flight are still to be made: it
  waited for the last one each time, and so for the frame before.
- The staging space of uploads is shared by the frames in flight, and what no frame uses is kept for uploads to come, as making a block costs
  the driver milliseconds: for 600 frames, up to 1/128 of the device's host-visible heap (`EDGE_VK_STAGING_KEEP_FRAMES`,
  `EDGE_VK_STAGING_KEEP_MB`; docs/architecture.md). It was given back when one frame did without it.
- Vulkan: a draw's instances take their own bytes of the frame's instance buffer, not a block of 16 KB each: a frame of many draws of a few
  instances ran out of blocks (`EDGE_VK_INSTANCE_BLOCKS`) and threw. The buffer is as large as it was.
- A `.edge` file, an image and a font are read in large pieces, not a byte at a time: on a Steam Deck a quarter to nearly a half of the time a level's models took to load. A folder given for a model or an image is
  refused as one that cannot be read, by its name, not as a damaged one.
- Vulkan: buffers and images share blocks of the device's memory, 32 MB at most (`VulkanMemory`, by the Vulkan Memory Allocator, a new private dependency: fetched, Conan's or
  vcpkg's), where each had an allocation of its own: a driver whose device memory is nearly full takes milliseconds for each. When the device's own memory is full the host's is
  taken, with a warning; when there is none left the error names what was asked for, its size and what is held. `VulkanRenderer::memory_usage()` says how much is held and used.
- A model's textures are sent to the GPU together (`batch_upload_textures`), with one wait for the model and not one for each texture.

### Fixed

- A folder given for a `.edge` model is refused as one that cannot be read on macOS too, where it opened and read as a file of no bytes
  and was called damaged.
- Vulkan cleared a target's colours whatever `RenderPassClearState::clear_color` said; `false` now draws over them, as on GLES and Metal.
- Vulkan cleared a target's depth whatever `RenderPassClearState::clear_depth` said; `false` now keeps it, as on GLES and Metal. The stencil is cleared to `clear_stencil` either way.
- `ImGuiRenderer`: text no longer has a dark rim: the texels Dear ImGui leaves cleared in its atlas (black with no alpha) are sent white with no alpha, so filtering does not pull black into the letters' edges.
- Vulkan: a texture written outside a frame (its mapping's end, `batch_upload_textures`) waits for the shaders of the frames submitted before it: a frame still being drawn could show
  the texture written after it.
- Vulkan: what a pass draws, colour or depth, and a texture's upload are waited for by the vertex shaders that sample it as by the fragment shaders: the barriers named only the
  fragment stage, though the descriptor sets show every texture to both.
- A level of detail's `error` counts faces that are gone (`add_lods`): it was measured from level 0's vertices alone, and a face that went while its corners lay on what is
  left counted as nothing, so that the level was drawn where the hole was seen. It is measured from the middles of the triangles and of their edges too. Convert
  models again; levels that lose a face are drawn from farther off.
- A level of detail is never of no triangles: where pruning would take every piece of a mesh, fewer may go.
- New vertices forget what was worked out of the old ones or given for them (a skinned mesh's pose boxes and cached poses) through whatever type
  they are set, and in the pose the mesh is in: the box of a pose made by hand stayed that of the old vertices until the next pose.
- Vulkan's lists (surface formats, devices, extensions) that grow while they are read are read again, not an error (`VK_INCOMPLETE`).

### Added

- `ImGuiRendererOptions::atlas_mipmaps`: `ImGuiRenderer` makes the font atlas with mip levels, for glyphs baked larger than they are drawn (off by default).
- `Scheduler::set_drop_unseen(true)`: a mesh drawn into such a scheduler makes no draw call for what its camera does not see; it is counted as an invisible call all the same. The camera of its calls
  cannot be changed after (`change_draw_calls_camera` throws `std::logic_error`).
- `BasicAnimatedMesh::set_hand_pose_bounds(box)`: the box of the poses made by hand alone; `pose_bounds()`, the clips' box, which culls the mesh
  before it is posed and is saved to its file, stays as it is.
- `BasicStaticMesh::set_own_vertices(vertices)`: a mesh's vertices in its own layout, for those worked out on the CPU every frame.
- Pruning only the levels of detail that are stuck without it: `LodOptions::Prune::Stuck` (`edge_convert --lod-prune-stuck`).
- A model's draw priority: `Model::set_priority()` (`Model.priority` in Python), what its meshes' draw calls are queued at.
- `BasicAnimatedMesh::skinned_vertex(vertex, skin_matrices)`: one vertex skinned by a palette the caller kept (`skin_matrices()` of some pose), as `skinned_vertices()` does all of them.
- `VulkanRenderer::display_wait_ms()`: the time spent waiting for the window to give an image to draw into, all in all. `gpu_wait_ms()` counts the
  wait for the last copy into the window too, which nothing told of.
- Rectangles of a texture uploaded: `Texture::write(rects)` maps the CPU copy as `write()` does and sends only those rectangles of
  level 0, when the mapping ends or by `batch_upload_textures()` and `stream_textures()` after `Mapping::release()`; the GPU keeps
  what it has elsewhere. Rectangles written and not sent add up; a whole `write()` among them, or a texture's first send, sends the
  whole. Streamed in a frame (Vulkan), only their texels are staged, packed: a new line of text in a 2048 x 1024 sheet of them is a
  few kilobytes of the frame's staging, not 8 MiB and a new block of it. A texture with levels, layers or block compression, or
  without its CPU copy, is refused (`std::logic_error`), and so is a rectangle not inside it (`std::out_of_range`).
  `VulkanRenderer::staging_size()`: the staging the frames' arenas hold. On Metal, a texture a command buffer still samples is made
  anew, as before, and sent whole.
- An image of a file's bytes, kept wherever a program keeps them (an archive, a download): `load_image_from_bytes<P>(bytes, name)`,
  the pixels `load_image<P>` reads of the file, its errors naming `name`; as `Texture::load_from_memory` and `Font::from_bytes` are.
- Compact meshes: `.edge` version 13. `compact_vertices(mesh)` (`SerializedMesh::compact`;
  `ConvertOptions::compact_vertices`, `edge_convert --compact-vertices`) puts every float of a vertex but its joint weights in 16 bits
  over its range in the mesh (within half a step of it, the ends of each range as they were), its joint indices and indices as narrow
  as they fit, and grows a skinned mesh's pose box by the most a vertex moved; the file has them so (`pack_compact_vertices()`,
  `pack_compact_indices()`), and reading it gives them back to the bit. A mesh is written whole unless it is compact; a model loaded and
  saved again is written whole. A game's skinned and static models: their meshes some two thirds of the bytes zstd'd.
- BC7 with less entropy: `TextureOptions::bc7_rdo` (`edge_convert --bc7-rdo LAMBDA`): the textures made BC7 by the converter are made
  again by bc7enc_rdo's entropy reduction (`compress_bc7(image, content, rdo_lambda)`), blocks that repeat the bytes before them, which
  zstd or deflate packs to a third or less, a few levels of 255 off the picture. Not with ASTC or uncompressed textures.
- A size limit for a model's textures: `TextureOptions::max_side` (`edge_convert --max-texture-size N`, `limit_texture_size()`), after
  the atlas: every texture at most that many texels a side, halved as its mips are, compressed or not.
- One model plays another's clips: `Model::share_animations_of(other)`, copies of its animations that share their keys, aimed at this
  model's joints by name (a keeper converted without clips plays a player's).

### Removed

- `make_text_texture()` and `make_text_draw_call()` (`font.h`), deprecated: a texture and a draw call for each line of text.
  `Font::rasterise()` into an atlas, or Dear ImGui (`edge_imgui`), draws text.
- `triangle_iterator.h` from the installed headers: `Model::for_each_triangle()` walks a model's triangles.
- `Model::build_octree()`, `Mesh::insert_triangles()` and `Model::octree_type` (pyedge's `Model.build_octree()`): edge gives the
  triangles (`for_each_triangle()`, `Model.triangles()`) and builds no collision structure. A `rove::octree` of them is
  `octree(model.bounds(world), 16, 1e-5)`, an `insert(triangle, mesh)` for each, and `build()`.
- pyedge's names of before 2026-11, which warned for a release: `get_x()` of what is a property (`Camera.get_view_matrix()`,
  `Material.get_parameters()`, `Renderer.get_default_render_target()`, ...), `Model.get_bounds()`, `get_material()`, `get_joint()`,
  `set_animation_time()`, `set_all_material_shader_program()`, `clear_all_material_shader_program()`,
  `set_all_material_extra_parameter()`, `Animation.set_time()`, `Camera.set_eye_lookat_up()`, and the arguments that did nothing
  (`writeonly`, `create_texture`'s `dynamic`).
- What a model kept from COLLADA and glTF filled with constants: `Joint::transforms`, `Joint::transform_by_sid()`, `Sampler::sid()` and
  `JointTransformData`; the `id` of a mesh and of a joint (`Mesh::id()`, `Joint::id`, `Model::mesh_by_id()`, `Model::joint_by_id()`,
  pyedge's `Mesh.id` and `Joint.id`): they are known by name (`mesh_by_name()`, `joint_by_name()`; one the file does not name is still
  `gltf_mesh_<n>` or `gltf_node_<n>`); and a mesh's bind shape matrix (`Mesh::bind_shape_matrix()`), which was always the identity.
- `ModelBuilder` and `MeshBuilder` (`model_builder.h`, `mesh_builder.h`; `pyedge.ModelBuilder`, `pyedge.MeshBuilder`): a second model in
  memory beside `ModelData`, which needed a renderer and drew nothing. Make a model with `add_geometry()` on a `ModelData`; to read a
  glTF's vertices without a GPU, load it into a `StaticModelPTBNT` on a `NullRenderer` (`vertices()`, `indices()`) or read it with
  `GltfLoader::read()`.

## [3.1.0] - 2026-12-06

### Added

- A `.edge` model from its bytes, kept wherever a program keeps them: `Model::read_bytes()` and `Model::load_from_bytes()`
  (`read_file()` and `load_from_file()` are these of a file's bytes, with the same errors, named by the name given). A `ModelCache`
  reads its `.edge` files with the reader `read_edge_files_with()` gives it, by the name `load()` was given, and never asks the disk.
- A font from its bytes: `Font::from_bytes()`, the constructor of a file being this of the file's bytes, with the same errors,
  named by the name given.
- A pass is drawn through its `DrawList`s: `begin_pass(target, clear, pass_type, lists)` makes `lists` of them (one by default),
  `draw_list(i)` gives one, `DrawCall::execute(list)` and `Scheduler::flush(list)` draw into it, `DrawList::set_viewport()` sets its
  viewport, and they are drawn in their order. The renderer's own draws and viewport (`DrawCall::execute()`, `Scheduler::flush()`,
  `set_viewport()`) are list 0's. Vulkan records a pass of several lists on as many threads at once, a secondary command buffer
  for each (`max_draw_lists()`; 1 on the other renderers, where a pass of more is `std::invalid_argument`): its uniform buffers
  hand out blocks atomically, its pipelines and descriptor sets are looked up under a shared lock and made under an exclusive
  one, and `IndexBuffer::highest_index()` may be asked by several threads at once.
- A `ModelCache` that keeps the models it reads: `ModelCache(renderer, gltf_options, ModelCache::Keep::ALWAYS)` holds each model
  itself, so a file is read once for the cache's life whether or not an instance of it lives (a scene generator that places
  models, lets them go and places them again); its `sweep()` releases the models nothing but the cache holds.
  `Keep::WHILE_USED`, the default, is the cache as before. pyedge: `ModelCache(renderer, keep_cpu_copy=True, keep_models=False)`.
- Downloads that ride in a frame, on every renderer: `Renderer::download_in_frame(textures, rects)` takes each texture as the frame
  has drawn it so far, with no submit of its own and no wait, and `finish_downloads(textures)` waits for that frame and puts the
  texels in the CPU copies (left as they were until then). With rectangles (`TextureRect`), only those are taken and the rest of the
  copy is left as it was: an atlas of which a frame drew some tiles. A texture has one download pending at a time and is not
  downloaded otherwise meanwhile. Vulkan records the copy into the frame's command buffer, Metal blits in it, OpenGL ES reads at
  once. `wait_frame(serial)` and `frame_drawn(serial)` wait for or ask about one frame submitted.
- `Material::revision()`, moved on by every setter: a Vulkan list remembers each material's pipeline and descriptor set until the
  material changes.
- `Model::build_octree(world, lod)`: the collision octree of any level of detail, level 0 by default. pyedge:
  `build_octree(world_matrix, lod=0)`.

### Changed

- A mesh's geometry is on the CPU once, the copy its buffers keep: `BasicStaticMesh::vertices()` and `indices()` are a `std::span` of
  it (they were a `std::vector const &` of the mesh's own), good until the geometry is next set or the mesh goes, and
  `TriangleIterator` takes spans. A mesh's copies (`Mesh::shallow_copy()`, so every instance of a `ModelCache`'s model) share it, and
  `morph_target_deltas()`, instead of each copying it; a copy given geometry of its own has it alone.
- `Mesh::insert_triangles()` takes the level of detail.
- The `.edge` format is version 12, without morph weights and the clips that moved them. Versions 10 and 11 are read; a file of them
  that would have to be morphed is refused, and so is one of any version whose morph target has not as many offsets as its mesh has
  vertices.

- A backend's pass is its lists: `Renderer::do_begin_pass()` returns them, the backend's own and kept from pass to pass, and
  `do_draw()` and `do_set_viewport()` are the `DrawList`'s (`draw_list.h`). A renderer that records on one thread has an
  `InlineDrawList<R>` member, which forwards them to its own. `Material`'s texture getters return
  references.

- A model no longer has a scheduler: it is given one at each draw, and draws into as many as it is given. `Model::draw()` and
  `draw_instances()` (and `Mesh::draw()`, `draw_instances()`) take the `Scheduler &` first, and throw `std::invalid_argument` for one
  of another renderer than the model's. The models' constructors take the renderer alone (`Model(std::shared_ptr<Renderer>)`, an instance
  `Model(std::shared_ptr<Model const>)`); `load_model(renderer, filename, options)` and `ModelCache::load<M>(filename)` take no
  scheduler, and `Model::scheduler()` is gone. pyedge the same: `StaticModelPTBNT(renderer)`, `model.draw(scheduler, camera, world)`,
  `model.draw_instances(scheduler, camera, worlds)`, `pyedge.load_model(renderer, filename)`, `ModelCache.load(cls, filename)`.
- An instance of a model is made of its prototype's `shared_ptr` and holds it: `Model(Model const &, std::shared_ptr<Scheduler>)`, which made one
  that does not, is gone.
- `ModelCache` holds its prototypes weakly and each instance holds its prototype (`Model::prototype()`): a file is read once
  for as long as any instance of it lives, and its GPU buffers and textures go with its last instance -- a cache kept for a
  process holds what it draws now, not every file it ever drew. `ModelCache::sweep()` (pyedge: `ModelCache.sweep()`) forgets
  the released entries; `prototypes_count()` counts the live ones.
- The log is edge's own, on the standard library: spdlog (and its fmt) is no longer fetched, linked, installed or asked for by
  `find_package(edge)`, and no public header includes it. Lines at or above the level go to `std::cerr`, or to a sink:
  `edge::set_log_sink()`, `edge::set_log_level()` (`warn` by default), `pyedge.set_log_level()`. `EDGE_LOG_*` take
  `std::format` arguments.
- The oldest compilers and systems are those with `std::format`: GCC 13, Clang 17, Apple Clang 15, MSVC 19.3x; macOS 13.3 and
  iOS 16.3 (configure stops on an older `CMAKE_OSX_DEPLOYMENT_TARGET`).
- `edge::imgui` (`edge_imgui`) is a header, `imgui_renderer.h`, compiled against the program's ImGui (1.92 or newer), as ImGui's own
  backends are: the renderer can no longer be built against one ImGui and run with another.
- cereal is inside edge: `serialized_model.h` holds the structures of a `.edge` file and no longer includes cereal, and `edge::edge`
  neither links nor installs it. `Model::read_file()` and `Model::write_file()` read and write a file's structures.
- An install has the public headers alone: `vulkan_renderer.h` and `gles_renderer.h` name the classes their renderers are built of
  without including them, so the 11 `vulkan_*.h` of the Vulkan renderer's internals (its device context, descriptor cache,
  uploader, presenter, ...) and `gles_gpu_timer.h` are no longer installed or included by a program that includes the renderer.
  A program that used one through `vulkan_renderer.h` includes it itself from edge's sources; `VulkanGpuTimer::HISTORY` is
  `GpuTimer::HISTORY`.

### Removed

- Morph targets are no longer played: `Mesh::set_morph_targets()` and `set_morph_weights()`, `WeightsSampler` and
  `Animation::weight_samplers` are gone. A mesh has its targets as data (`morph_targets_count()`,
  `BasicStaticMesh::morph_target_deltas()`). A glTF with default weights that are not zero, or with a clip that moves them, is a
  `GltfLoader::load_error`. Why, and how to play them again, is at `morph_target_deltas()` in `static_mesh.h`.
- `edge::init_logging()`, `edge::log()`, `pyedge.init_logging()` and `$EDGE_LOG`: edge writes no log file. A program that wants
  one gives a sink that writes it.
- `libedge_imgui.a`, and from an install of edge built by itself, the ImGui it fetched: `libedge_imgui_core.a`, `edge::imgui_core` and
  ImGui's headers under `include/edge/imgui`. A program links its own ImGui.
- `edge::BoundedInputArchive`, and the structures' `serialize`, `save` and `load` members: read a file with `Model::read_file()`.
- The previous frame's matrices (motion vectors), which every draw paid for and nothing drew with: `motion.h` (`Placement`,
  `PlacementHistory`), `edge_motion.glsl`; `DrawCall::set_previous_world_matrix()`, `set_previous_instances()`, `set_previous()`,
  `reset_previous()`, `shader_previous_world_view_projection()`, `shader_previous_world()`, `previous_visible_instances()`,
  `previous_joint_matrices()`, `has_previous()`, `shared_joint_matrices()`; `UberDrawCall::set_previous_joint_matrix_array()`;
  `Model::reset_previous()`, `Mesh::reset_previous()`; `Camera::cut()`, `cuts()`; `Renderer::frame_index()`, `previous_frame()`;
  `GLESRenderer::previous_block_writes()`, `MetalRenderer::previous_block_writes()`; and pyedge's of these. In `edge.glsl` the draw
  constants (`dc`) are `world_view_projection` and `world_matrix` alone (128 bytes, were 256): `previous_world_view_projection`,
  `previous_world_matrix`, `EDGE_BINDING_PREVIOUS_INSTANCES` (21), `EDGE_BINDING_PREVIOUS_JOINT_MATRICES` (22) and
  `EDGE_FLAG_PREVIOUS_UNKNOWN` (256) are gone, and with them the descriptor set's bindings 21 and 22. `DrawCall::commit()` no longer
  reads or writes the renderer's record of each camera, a model's mesh keeps no history of its draws, and a skin's joint matrices set
  after `commit()` are drawn whatever their count. Shaders that include `edge.glsl` are rebuilt against it.

### Fixed

- `set_vertices()` on a copy of a mesh (an instance of a `ModelCache`'s model) gives it a vertex buffer of its own: it wrote the one
  every copy draws. With another count of vertices it makes a buffer of that size: more than before wrote past the buffer.
- pyedge from `pip install -e .` finds its compiled module: it looked only beside `__init__.py`, where an editable install has none, so every name
  of the binding raised `AttributeError`, saying to build what was built.
- A checkout has the same bytes on every platform (`.gitattributes`): with Windows' `core.autocrlf` the sources had CRLF, and
  `edge::pipeline_hash()` was another than elsewhere, so a `.edge` file made on one platform looked stale on the other.

## [3.0.1] - 2026-11-07

### Fixed

- A wheel that cannot find its shaders no longer lists a directory of the build it came from among the places it tried.
- What a file says is checked when it is loaded: `.edge` skins, indices, triangle ranges, positions, mip levels, materials' modes and bools;
  glTF accessors against their buffers and types; DDS layers, mip levels and sizes. A damaged file is an error, never a read out of bounds, a
  hang or a crash.
- A draw of a range past its buffers, or of a buffer or texture of another renderer, is `std::invalid_argument` on every backend.
- The Vulkan instance stays for the process once made, so making and dropping renderers no longer runs a driver out of file descriptors.
  `VulkanInstance::release_unused()` lets it go.
- `Texture::save_to_file` refuses a format it cannot write, and writes what its extension says; an unknown extension is an error.
- `load_model("robot.glb")` works for a bare file name. The README's frame compiles and runs.
- Texture sizes are checked against the device's limits, and a failed creation leaks nothing. The null backend refuses what Vulkan refuses.
- As a subdirectory, edge no longer builds its tests. Relative directories to `edge_convert_models` are those of the calling list file.
- pyedge: an import against a pyrove of another compiler is an `ImportError` that says what to do. `hasattr(pyedge, name)` answers when the
  binding cannot load. The wheel's bundled libraries are not exported, and it carries their licence notices and `edge.glsl`.
  `help(pyedge)` lists every function and overload.
  `EDGE_PYTHON_BINDINGS_DIR` that names no module no longer costs an installed package its own: it warns and uses that.

### Added

- pyedge wheels for macOS on Apple silicon, and a Metal backend in pyedge, which `backend="auto"` takes on a Mac.
- `sdl_vulkan_device_for_window`: the device that can present to a window, on a machine with several.

### Changed

- `Camera::set_translation_rotation` is gone, from C++ and from Python: it took Euler angles in a vector. Build the matrix and give it to
  `set_view_matrix`.
- `Texture` of no size or a negative size is `std::invalid_argument`.
- A name of pyedge whose binding cannot load raises `AttributeError` from the `ImportError`, which was raised directly.
- pyedge's null backend raises `ValueError` for `frames_in_flight`, `joint_matrices` and `device_uuid`; it was `RuntimeError`.
- ImGui's headers install under `include/edge/imgui`, on `edge::imgui_core`'s include path.
- Dependencies are fetched by commit; Conan pins spdlog 1.15.3 and meshoptimizer 0.22.
- pyedge has no source distribution on PyPI: where no wheel fits, pip says so at once. `docs/install.md` has the build from source.
- pyedge requires exactly the pyrove edge builds against, not a range: the two are released in lockstep, pyrove first. Publishing pyedge fails
  if that pyrove is not on PyPI yet.

## [3.0.0] - 2026-11-06

First public release.
