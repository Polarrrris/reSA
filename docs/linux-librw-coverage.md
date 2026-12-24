# Linux: RenderWare on librw

Two kinds of build exist:

- **Native** (`GTASA_RWVK_DIR`, the Vulkan fork of librw): the game's RenderWare objects are librw's own. No file of
  `src/RenderWare/` or RWMBR is in the link, and Vulkan is the only renderer.
- **Registry-off** (`GTASA_LIBRW_REGISTRY=OFF`): PC RenderWare and RWMBR as upstream has them, with librw only reading some
  files. The hooks for it in `src/RenderWare/` are `GTASA_LIBRW_SCENE` and `GTASA_LIBRW_WORLD`. The rest of this file is
  about the native build.

## Objects

With `GTASA_LIBRW_NATIVE` the structures in `src/RenderWare/include/` and `effectPipes.h` have librw's fields first, in its
order, and what only PC has after them. `port/linux/librw/native_layout.cpp` checks every shared field at compile time. An
`RpClump *` is an `rw::Clump *`; nothing is copied or looked up. `native::sizeObjects` gives librw the larger sizes before
the first plugin is attached, so a plugin's offset is the same on both sides.

`port/linux/native/` holds the RenderWare functions the game calls, as thin calls into `rw::`:

| File | RenderWare |
|---|---|
| `engine`, `plugins`, `stream` | Start and stop, memory, files and strings, plugin lists, streams |
| `math`, `frame`, `camera` | Matrices, vectors, quaternions, frames, cameras |
| `raster`, `image`, `texture`, `native_texture` | Rasters, images, textures and dictionaries, D3D9's native textures |
| `geometry`, `scene` | Geometries, materials, atomics, clumps, lights, the world |
| `animation`, `skin`, `effects` | RtAnim, HAnim, skins, MatFX, UV animations |
| `immediate` | Im3D |

Where PC and librw disagree the difference is at the call, with a comment: for example the bump coefficient, which PC
keeps negated and librw as the file has it.

## The device

`LibrwDevice` (`port/linux/librw/device_abi.h`) is all librw knows of the renderer: targets, textures, the view, clears, the
window, Im3D's draw and the three pipelines. A pipeline is `rw::ObjPipeline` with the renderer's callbacks after it
(`PortMeshPipe`, `renderer/mesh_pipe.h`); the game's custom ones are made by `PortPipeCreateAtomicPipe`. A geometry's
vertices are built at its first draw, again after a lock, and released with it.

## Checks

- `librw_native`: scenes, skins, animations, effects, streams, lights and Im3D through the game's API. Every object has to be
  gone at the end.
- `librw_mesh`, `librw_device`, `librw_screen`: the renderer's side against a recording stream.
- `tests/librw_vk.sh` plays the opening. With `GTASA_PORT_TRACE` the engine reports what is left when it ends: eight
  geometries and materials, the grass models the game never destroys.

## Drawing

The fork's `vkrenderer.h` (`rwvk/src/vulkan/hosted/`) owns the queue, the worker, textures and presentation.
`renderer/host.cpp` opens it with the port's settings and callbacks, and `renderer/pipeline_defaults.h` is its first list of
pipelines. `docs/journal/2026-12-22-1657-linux-vulkan-host.md` and the entries it follows describe them.
