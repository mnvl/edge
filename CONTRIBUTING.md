# Contributing

Contributions are welcome as GitHub pull requests.

You are also welcome to fork the project under the terms of its [license](LICENSE.md).

For a security problem, see [SECURITY.md](SECURITY.md).

## What goes where

edge is a minimalist graphics engine, and its core (`edge::edge`) takes what has one right answer and needs the renderer's own
parts: backends, buffers, textures, passes, the model and its file, the binding contract of the shaders. What is a choice of look or
of a game's pipeline is kept out of the core:

- a pass or a shader that makes a look, built of what the core gives any program (`Fxaa`, `Bloom`): `edge::fx`;
- what makes a game's models ahead of time (levels of detail, atlases, texture compression): `edge::asset`;
- what a game decides (how its scenes are lit, what its animations blend to and when, its formats and tools): the game, or its own
  engine on top of edge.
