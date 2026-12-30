# Render targets

A target is colour attachments and a depth (`RenderTargetFormat`).  A fragment shader writes attachment i at its output location i:

```cpp
edge::RenderTargetFormat format;
format.color_formats = {edge::PixelFormat::R16G16B16A16F, edge::PixelFormat::R32F};   // layout(location = 0) out vec4; location 1: float
format.readable_depth = true;
std::shared_ptr<edge::RenderTarget> gbuffer = renderer->create_render_target(w, h, format);
gbuffer->color_texture(1);                          // a texture of its own, sampled by later passes, downloaded
```

No colour and a readable depth is a shadow map.  With `layers` (an array) or `cube` (six faces) a pass draws one layer, through the
target's `layer(i)`, and later passes sample the whole as an array or a cube:

```cpp
format.color_formats = {};
format.layers = 4;                                      // shadow cascades: sampler2DArrayShadow, set_global_shadow_texture
std::shared_ptr<edge::RenderTarget> cascades = renderer->create_render_target(2048, 2048, format);
for (int i = 0; i < 4; ++i)
{
    renderer->begin_pass(cascades->layer(i));           // layer i drawn, the others kept
    ...
    renderer->end_pass();
}
```

A cube's face i is drawn with `camera->set_cube_face(eye, i, near, far)`, and sampled with `edge_cube.glsl`:

```glsl
vec3 seen = texture(cube, edge_cube_direction(direction_from_eye)).rgb;
float lit = texture(shadow_cube, vec4(edge_cube_direction(p), edge_cube_depth(p, z_near, z_far)));   // p from the light
```

Edge draws images top row first, while a cube's faces are laid out for images drawn bottom row first: the faces hold the world mirrored
in y (`set_cube_face(eye, 2, ...)` looks along -y), and `edge_cube_direction` mirrors the direction back.  `test/test_render_targets.cc`
holds each of these to the pixels on Vulkan and OpenGL ES.


## Sun shadows

`fit_shadow_cascade(view, near, far, light_direction, resolution, caster_distance)` (`shadow_cascade.h`) gives the camera of a slice's
map and its texel's size; `cascade_splits()` the slices. Draw the casters with that camera into a depth target (a layer a cascade), set it
with `set_global_shadow_texture`, hand its `view_projection_matrix()` to the shader, and read with `edge_shadow.glsl`'s `edge_shadow()` or
`edge_shadow_layer()`.

## Passes over a finished picture

`Fxaa` and `Bloom` are a library of their own, `edge::fx` (`libedge_fx`), which a program that wants them links beside `edge::edge`:
they are a look, made of what edge gives any program, and the core does without them.

`Bloom(renderer, width, height, levels)`: `render(scene, threshold)` in a frame, outside a pass, from a linear (half float) target of
the scene; `draw(intensity)` in the pass that shows it adds the bloom. `Fxaa(renderer).draw(picture)` smooths hard edges of a picture as
it will be shown (after tone mapping and sRGB). Both are off unless called.

## Multisampling

`RenderTargetFormat::samples` (2, 4 or 8; at most `max_samples()`, and 4 everywhere) draws that many samples a pixel and resolves them
into the colour textures when the pass ends. The colours are `X8R8G8B8`, `A8R8G8B8` or `R16G16B16A16F`; there are no layers, cube or
readable depth: draw a depth the passes sample into a target of its own. Show the colour texture with `FullscreenCopy`.
