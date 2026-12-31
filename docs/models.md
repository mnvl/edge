# Models and the .edge format

## Mesh types

A `Model` is of meshes of one type, the one it is made with: `Model(renderer, mesh_type)` (`pyedge.Model(renderer, pyedge.STATIC_PTBNT)`).
It loads a glTF as meshes of that type, and a `.edge` file or a `ModelData` whose meshes are of it; `Model::mesh_type()` says it.
`load_model(renderer, file)` makes a model of the type the file's meshes are, for what opens a model without knowing it.

| Mesh type (`mesh_type.h`) | Vertex | Use |
|-------|--------------|----------|
| `STATIC_PNT` | Position, Normal, TexCoords | Static geometry without normal maps |
| `STATIC_PTBNT` | Position, Tangent, Binormal, Normal, TexCoords | Static geometry with normal maps |
| `STATIC_PTBNTC` | + Color (glTF `COLOR_0`, a vec4 at shader location 10) | For a material's own shader that reads vertex colors |
| `SKINNED_PNJWT` | Position, Normal, JointIndices, JointWeights, TexCoords | Skeletal animation |
| `SKINNED_PTBNJWT` | + Tangent, Binormal | Skeletal animation with normal maps |
| `SKINNED_PTBNJWTC` | + Color | Skeletal animation with vertex colors |

A `MeshType` is two fields, whether the mesh is skinned and its vertex format; these six are the ones a model can be of
(`Model::has_meshes_of()`), and any other is `std::invalid_argument` (`ValueError`).

`ModelData` is a model in memory, of no renderer: what the glTF reader gives, the asset tools change and a `.edge` file holds
(`model_data.h`). A model loads one with `load()`.

## A model made by hand

`ModelData.add_geometry()` makes a mesh from numpy arrays, and a joint that holds it. The data **does not draw**: a
model of `STATIC_PTBNT` loads it, directly or from the `.edge` file it was written to. (In C++: `edge::add_geometry()` and
`edge::append_geometry()`, with the vertex components of your choice.)

```python
import pyedge
import numpy as np

renderer = pyedge.create_renderer(64, 64, backend="auto", offscreen=True)
scheduler = renderer.create_scheduler()

# Build
data = pyedge.ModelData()
floor = data.add_material("floor")
data.add_geometry(
    "floor",
    positions,                     # [N, 3] float32
    indices,                       # [M] or [T, 3], uint16 or uint32
    normals=normals,               # [N, 3] float32
    texcoords=texcoords,           # [N, 2] float32
    tangents=tangents,             # [N, 3] float32
    binormals=binormals,           # [N, 3] float32
    material=floor,
)
data.write_file("scene.edge")      # to keep it; not needed to draw it

# Render
model = pyedge.Model(renderer, pyedge.STATIC_PTBNT)
model.load(data)                   # or model.load_from_file("scene.edge")
model.material(floor).set_diffuse_texture("textures/floor.png")
model.check()
model.always_visible = True

camera = pyedge.Camera()
camera.set_perspective_projection(fov, aspect, z_near, z_far)
camera.look_at(eye, target, up)

world = pyrove.mat4()
world.identity()

rt = renderer.create_render_target(width, height)
clear = pyedge.RenderPassClearState()

renderer.begin_frame()
model.draw(scheduler, camera, world)
renderer.begin_pass(rt, clear)
scheduler.flush()
renderer.end_pass()
renderer.finish_frame()

pixels = rt.color_texture.download()  # bytes, BGRX format
```

## The triangles of a model

edge draws a model and builds nothing to collide with. `Model::for_each_triangle(world, lod, visit)` hands over each triangle
`draw(camera, world, lod)` would draw, placed by the world matrix, at the pose the model is in (a skinned mesh skinned on the CPU),
with the number of its mesh among the joints that hold one. What is made of them is the program's: an octree, a navigation mesh, a
physics engine's shape.

```cpp
rove::octree<rove::triangle<3>, int> octree(model->bounds(world), 16, rove::scalar(1e-5));
model->for_each_triangle(world, 0, [&](rove::triangle<3> const &triangle, int mesh) { octree.insert(triangle, mesh); });
octree.build();
```

In Python, `triangles, meshes = model.triangles(world, lod=0)`: a float32 array `(n, 3, 3)` of corners and an int32 array `(n,)`. pyrove's
`OctreeTriangle3.insert_triangles(triangles, meshes)` takes the two as they are (rove after 3.1.0).

## Poses, cross-fades and layers

`capture_pose(model)` takes the joints as data (`pose.h`); `clip_pose(model, clip, time, base)` is `base` with what the clip animates,
without moving the model; `blend_poses(a, b, weight)` mixes two, and with `joint_mask(model, "spine")` only the joints under one;
`apply_pose(model, pose)` sets and rebuilds them. A model posed so is posed by hand (no shared cached pose).

## .edge File Format

Binary format of edge's own (the structures of `src/model_data.h`, laid out by `src/model_file.h`,
which is edge's own: a program reads and writes a file with `Model::read_file()` and `Model::write_file()`). A file is read by the
edge that wrote it: version `MODEL_BINARY_VERSION` (14) only, and a file of another version is refused with a message to convert it
again from its glTF. So is a damaged
one: a length the rest of the file has no room for is refused before anything that long is allocated. Stores everything a model is
except what the renderer owns, and what made it:
- The pipeline (`edge::pipeline_hash()`, which `edge_convert --version` says) and the converter's options (none when the model saved itself)
- Textures, each once however many materials use it: size, pixel format, sRGB, mipmaps, the mip levels a DDS brought, and every texel
- Materials: every setting (cull and blend state, extra parameters, base colour, metallic, roughness, emissive, alpha cutoff, normal
  scale, occlusion and its strength) and their textures (diffuse, blend weights, normal, metallic-roughness with occlusion in its red,
  emissive)
- Meshes: vertex and index data (a vertex as the components of the mesh's vertex type and no more, packed; a compact mesh's, 13, a
  column at a time, every float but the joint weights in 16 bits over its range in the mesh, joint indices and indices as narrow as they
  fit: `compact_vertices()`, `pack_compact_vertices()` in `src/model_data.h`), morph targets (data: below), triangle groups with material indices, skin (inverse bind matrices), custom attributes (any glTF vertex attribute whose name starts with an underscore, kept as floats for the application), and for a
  skinned mesh its pose box
- Joints: hierarchy (parent and the order of the children), and each one's matrix in its parent and in the model
- Animations: the clips and their joint samplers, a sampler's keys as two arrays (14): the times, then ten numbers a key (translation,
  rotation, scale), each read in one copy

**Not stored**: shader programs, GPU resources. Whether the CPU keeps a copy of the texels is the loader's choice
(`load_from_file(filename, keep_cpu_copy)`; `ModelCache` takes it from its `GltfOptions`).

**Morph targets** are data: a mesh has a glTF's targets (`morph_targets_count()`, `BasicStaticMesh::morph_target_deltas()`, the offset of
every vertex a target) for the application to read, through a .edge file too, and edge does not play them. A model that is not drawn as it should be without -- default
weights that are not zero, a clip that moves them -- is refused by name (`GltfLoadError`, `std::runtime_error` for a file), never drawn
unmorphed. They were played on the CPU to November 2026; why that was taken out, and how to do it again (in the vertex shader), is at
`morph_target_deltas()` in `src/static_mesh.h`.

**`edge_convert`** (`tools/edge_convert.cc`, built with edge) makes the file from a glTF:
`edge_convert [--srgb-color] [--mipmaps] [--no-compress] [--astc] [--pose-margin FRACTION] [--lods RATIO,...] [--lod-errors E,...] [--lod-min-triangles N] [--lod-lock-border] [--lod-prune | --lod-prune-stuck] [--tile METRES] [--atlas none|grid|xatlas] [--atlas-size N] [--atlas-keep MATERIAL]... [--max-texture-size N] [--bc7-rdo LAMBDA] [--no-emissive] [--no-occlusion] [--skinned-colors] [--compact-vertices] in.glb out.edge` (`--inputs`, `--version` for a build; `--lod-prune` lets a level of detail take away whole a piece not joined to the rest, as the bolts and rungs of a model built of many, which the simplifier cannot shrink, and `--lod-prune-stuck` only a level that hardly shrinks without it, for a piece gone counts more in a level's error than one shrunk: `LodOptions::prune`; `--lod-errors`, one a level and rising, bounds how far each level may move the surface in the model's units, where a level stops short of its ratio and pruning takes no larger piece: `LodOptions::max_errors`; without it a level reaches its ratio whatever it costs). A glTF with a skin becomes
a file of `SKINNED_PTBNJWT` meshes, one with vertex colors (`COLOR_0`) of `STATIC_PTBNTC` ones, any other of `STATIC_PTBNT` ones (a
skinned one with vertex colors drops them with a warning); the file is written whole or not at all, and the same input gives the
same bytes. Its textures are made BC7 with the whole mip chain (`src/model_textures.h`): colour (diffuse, emissive) is encoded for the eye and, with
`--srgb-color`, averaged into its mips in linear light, each texel weighed by its coverage (alpha: a clear texel lends no colour, an area all clear keeps its plain mean); normal maps are averaged as vectors; metallic-roughness and blend weights as numbers; a
texture a glTF brings as DDS is kept as it is. `--no-compress` keeps the 8-bit texels instead (`--mipmaps` then has the GPU make the mips). `convert_gltf_to_edge()` (`src/model_convert.h`) is the same from C++.

**Atlases** (`--atlas none|grid|xatlas`, `--atlas-size N`; `src/model_atlas.h`): a model from a stock site has a texture set for each of its materials, and
a draw call each. An atlas makes them one set (colour, metallic-roughness, normal map, emissive: each role its own texture, a material with none in a role
keeps none, and keeps its own factors, which only multiply its own part). `--atlas-size` is the most texels along a side; the atlas is as small as
holds the materials (a power-of-two square or half of one for `grid`, a multiple of 4 for `xatlas`) and they are made smaller together to fit.
- `grid`: a square cell for each set of textures, as large as a power of two nearest the side of the largest texture, packed along the Z-order curve, with
  a gutter of the texture's own edge texels. The texture coordinates move into the cell. A material whose coordinates leave 0..1 (a texture that tiles)
  is left with its own textures, and a warning.
- `xatlas`: the meshes are unwrapped anew (xatlas, fetched; vertices are split at the seams, everything else a vertex carries follows) and each
  triangle's texels are drawn into the atlas from its material's textures, at the density the textures had: no more texels than a texture has, so a
  tiling texture is flattened to its own size (use `none` for a ground), filtered down by mip level, with the chart edges drawn out 4 texels.
- Left alone in both: materials with a texture that is block-compressed already, with more than one diffuse texture or with blend weights. Nothing is
  done for fewer than two different sets of textures. A model whose meshes have morph targets that move texture coordinates, a vertex that two
  packed materials share (`grid`), or levels of detail already is refused. The atlas is made before the levels of detail.
- `--no-emissive` leaves out the light of the materials (no emissive texture, no emissive colour). Occlusion is in the red of the
  metallic-roughness texture (glTF's ORM), which the atlas carries as numbers; `--no-occlusion` leaves it out (`GltfOptions::occlusion`).

**The pose box.** A skinned mesh is culled against a box in model space: that of the pose it is in. In a cached pose
(`Model::set_cached_pose(clip, time)`), the pose's own box, shared by every instance in it; posed by hand (joints set and rebuilt, a clip's time
set: `Model::posed_by_hand()`), `AnimatedMeshCache::bounds_in()` of its palette -- each joint's box of the vertices it pulls, through its
matrix -- worked out once per pose, which holds any pose however it was made; or the box a caller that knows it gave for such poses
(`BasicAnimatedMesh::set_hand_pose_bounds(box)`), for which no vertex is looked at. Before it is posed, the union of its vertices in the bind
pose and at 60 samples a second of every clip, grown by half the farthest a vertex moves between two samples and by
`GltfOptions::pose_margin` of its size on each side (`BasicAnimatedMesh::pose_bounds()`, the box the file
keeps; `set_pose_bounds(box)` sets it and the one for poses made by hand together).

