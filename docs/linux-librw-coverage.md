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

## Queue and GPU boundary

Threaded full graphics uses librw stream snapshots for client geometry,
layouts, shader values, texture selection, draws, render state, buffer binds, uploads and releases.
The same stream carries build, sampling, mip, target, present and readback requests. Upload
snapshots own source bytes, not destination handles. Preserve `Set` even for zero bytes.
The PC callbacks still own buffer wrappers. `vk-full` selects the fork's worker on the host's
context thread. `GTASA_LIBRW_WORKER=0` keeps host scheduling for comparison; queue-rate tracing
also retains it. A finish drains without invalidating borrowed views. A flush detaches those
views before stream reset. Stop and join precede device release. The worker now drains only the
fork's typed stream. Publishing a host packet while it runs is an error; `librw_vk.sh` requires
`rwvk: worker host bytes=0` on join. Ship the matching `rwvk/src/librw.so` with the executable:
`rwvkStreamWorkerOpen` no longer accepts a host packet callback. Context binding, thread creation,
host scheduling controls and synchronous rendering after close/reopen remain host responsibilities.

An explicit zero-part snapshot binds an empty client array, distinct from unbinding. The non-null
marker survives a flush. Immediate arrays follow the raw byte offsets in `emu_glEndInternal`, not
per-array word padding. The disabled Vulkan vertex-state capability has no GPU object; the host
still invalidates the producer's caches. For real GPU buffers allocate replacements before retiring
old allocations. Compare vertex/index upload counts and padded bytes against Vulkan world allocations,
separately for staged and direct memory.

### Target-relative clears and the V3 stream

The renderer receives top-origin rectangles from the camera and raster standards. Clip
against the selected target, not the window. Drop empty intersections before encoding:
the all-zero scissor means disabled, not empty. The legacy queue brackets the clear with
`rqTargetScissor` and its reset. The typed FIFO instead copies the bottom-origin rectangle
into `RwvkClear`. The worker does not drain legacy scissor commands. No draw scissor is
installed by a typed clear. This does not implement arbitrary GL scissor state.

**Rebuild the executable and `rwvk/src/librw.so` together**, including registry-off builds
with the Vulkan fork. The clear record grew from 28 to 44 bytes; `rwvkStreamOpenV3`
separates it from V2. Keep existing VK-10 packages intact. The clear change alone did not
change the CPU library ABI; VK-11 also needs the new DXT entry point.

With registry and `GTASA_LIBRW_HANDOFF_PROBE` enabled, `tests/librw_clip.cpp` wraps the
first camera clear in the diagnostic executable only. On a 16x10 texture it checks the
RGB values of every pixel after a subcamera clear, two full clears, a raster clear, empty
intersections and an oversized rectangle. Require the marker with `GTASA_TEST_CLIP=1`.
This is not a depth/stencil readback or a gameplay screenshot.

### Stream resource lifetimes

The Vulkan stream owns program, texture and target wrappers and sampler state. A target colour
is a sampler alias, not a separately owned texture. The consumer borrows `rwvkStreamTargets`
in creation order to rebuild colour images on a Smooth Gradients change. Do not retain the array
across target changes or teardown. Only the native backend uses `nativeTargets`. The executable
and Vulkan DSO must match: the new enumeration symbol is not present in the VK-07 package.

At device close require `adopted = released + retired` and `pending = 0` for each kind. Targets
must be explicitly released. Dispatch totals count only typed commands; a synchronous call after
worker join still updates device lifetimes. The normal world test requires matching target command
counts. An opt-in diagnostic build checks two shared-depth targets and a texture across the worker
handoff, then 32 synchronous reopens on the **same** device. Only this probe expects synchronous
adopt/release deltas of 0/0 programs, 32/33 textures and 0/2 targets. Both completion markers are
mandatory. Do not ship this build.

From the VM project root, using the existing private HOME/input-free Vulkan sandbox:

```sh
cmake -S src/port/linux -B build/handoff-test -G Ninja -DGTASA_PORT_ARCH=x86_64 \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
  -DGTASA_LIBRW_DIR="$PWD/librw" -DGTASA_RWVK_DIR="$PWD/rwvk" -DGTASA_LIBRW_HANDOFF_PROBE=ON
cmake --build build/handoff-test --target gta_sa -j4
tools/vk-isolated env GTASA_LIBRW_GRAPHICS=1 GTASA_TEST_CLIP=1 bash "$PWD/src/port/linux/tests/librw_vk.sh" \
  "$PWD/build/handoff-test/gta_sa" "$PWD/game" 1 1 1 handoff
```

### VK-10: GPU work versus host policy

Keep the executable with both CPU libraries and the Vulkan DSO built for it. VK-09 lacks the
ordered mip and target binding APIs. Controls without `GTASA_LIBRW_GRAPHICS=1` retain the
original implementation.

| Operation | Vulkan fork | Linux host |
|---|---|---|
| Shader | `rwvkBuildProgram` and `rwvkBuildStage`: stage sharing, disk-cache namespace, cached module validation, glslang compilation and module creation | PC shader flags, source keys, disk I/O, warm-up and diagnostics |
| Uniforms | `rwvkTranslateBound`: resolve named vector/matrix slots, bone array and aligned block size during translation. `rwvkGpuUniform`: check the device limit, align and copy dirty or expired slices, reuse clean ones across readback | PC slot names and IDs, CPU block and per-shader cache storage, dirty notifications and texture selection |
| Sampling | `rwvkStreamSamplerInfo`: derive sampler key and settings from stream state and device limits | Texture wrappers and capability input; separate native path |
| Material | `rwvkPipelineMaterial`: blend factors, write mask, input formats and strides | Render-state inputs and vertex layout selection |
| Mip | `rwvkStageMip`, `rwvkGpuWriteMip`: stage and convert, check mip extents, select upload batch or draw order, serialize rewrites and publish the resulting layout | Texture wrappers, prior draw-use signal, current layout and rendering flag |
| Target | `rwvkGpuSetTarget`, `rwvkGpuHasDepth`, `rwvkGpuBeginTarget`: register shared or private depth, validate live attachments, choose views and MSAA surface. `rwvkInitTarget`, `rwvkClipBlit`: initialization and paired clipping | PC wrapper creation, current target and viewport, format policy, lazy resolve trigger and barriers around host state changes |
| Readback | `rwvkReadPixels`: region validation, transfer, host visibility, split submission, RGBA16 conversion, buffer retirement | Stop rendering, invalidate state, encode screenshots |
| Display | `rwvkFinishFrame`: choose the acquired image, view and signal semaphore together, record the post pass and submit; `rwvkGpuPresentPaced` plans and presents on the borrowed GPU | Surface lifecycle, timing inputs, display settings, waits and capture requests |

The world owns cached shader modules. Post stages are standalone and the host releases them after
pipeline creation. A failed cache lookup is not a failed shader build. Test a second launch with
the same private cache as well as a fresh profile. The GPU-only `librw_gpu_test` needs a sandboxed
Vulkan 1.3 device and is separate from CTest. It exercises the stage cache and retry, invalid mip
sizes, borrowed source lifetime, split readback, a missing display and two-slot retirement.
Unlike the ring, the upload batch ends on every submission, including a synchronous readback.
The GPU test snapshots a texture before a second draw-ordered upload and compares both results.
It also exercises target color replacement, invalidation of retired depth and, when supported,
4x MSAA selection and resolve. A borrowed attachment is identified by handle and allocation ID.
A uniform cache belongs to one shader on one GPU. Its frame changes when the ring resets, not
when a synchronous readback resumes recording. `librw_translate` compares bound and unbound
output with the native translator and checks wrong types, absent slots and oversized blocks.

The typed resource dispatch still enters host adapters. This is not a replacement for the whole
PC object model or all of RWMBR. Exercise
CJ changes, streaming between interiors and outdoors, mirrors and post effects in addition to
startup, menu comparisons and isolated world runs. None of those smoke tests certifies full parity.
