# Linux: replacing the RenderWare core with librw

A migration checklist, not a feature parity claim. The CPU reader (`GTASA_LIBRW_DIR`, including an
`RW_NULL` build) and the separate Vulkan fork (`GTASA_RWVK_DIR`) do not share a plugin registry,
object layout or ownership. Never reuse an offset or cast a live object across those boundaries.
For supported memory streams, `scene_import.cpp` now calls `PortLibrwAssemble` in `scene_build.cpp`
instead of rereading the whole clump through `RpClumpStreamRead`. It assembles PC-compatible
objects using the reader's frame list and a mix of reader and host services. Unsupported
imports still take the compatibility stream path. A failed import is not retried as an unsupported model.
A CPU graph is not a native librw-owned clump.

## Reproduce the boundary inventory

After building `gta_sa` locally with non-LTO Linux objects and GNU nm:

```sh
python3 port/linux/tools/librw-inventory.py ../build/live
python3 port/linux/tools/librw-inventory.py ../build/live --details
```

The TSV lists distinct C symbol names matching `_?[Rr][wptx][A-Z_]...`, the object group that
references them, the groups defining them, and the referring sources. The build database selects
actual target objects, not survey units, standalone tests or stale files on disk. The optional
`reader` group covers the `gtasa_registry` C and C++ objects linked into the CPU DSO, not its upstream C++
objects. The filter does not count `Librw*` entries or function pointers. A provider is a definition,
not proof it was called, linked into the final image or implemented correctly. `outside-scan` is
not necessarily a link error. Macros, inline access, C++ wrappers, offsets and indirect callbacks
require separate inspection. For example, `RwRenderStateSet` is used even though it is not a
separate game import in this build.

Historical Linux x86-64 baseline (graph ABI stage, December 2026):

| Consumer | Objects | External names by provider |
|---|---:|---|
| Game | 367 | 169 core, 39 reader, 11 platform |
| PC RenderWare | 69 | 25 renderer, 10 platform, 33 reader |
| Renderer and queue backends | 74 | 74 core, 22 reader, 3 platform |
| Platform and shims | 27 | 33 core, 4 reader |
| CPU reader compatibility objects | 7 | 0 matching external names |

Both disabled and registry-off builds have 208 core and 11 platform game imports. The integrated
build keeps the same 219 names. Seven changed provider in the material batch and 32 in the graph
batch. The 39 reader imports still have PC signatures and layouts. The integrated renderer
has **more** core imports than disabled (74 vs 54): the bridges and runtime lifecycle test still call PC APIs.
The three additional names since the memory dispatcher (`RpMaterialStreamRead`, `RpGeometryGetPluginOffset`
and `_rpGeometryGetTKListFirstRegEntry`) are referenced in this group only by `tests/librw_runtime.cpp`.
Moving dispatch out of RWMBR does not retire those dependencies. Of the eleven game references to
platform code, seven are D3D9 compatibility names and four are anisotropy calls.

### M2 registry-on link and ownership boundary (December 2026)

The Linux registry-on live, reopen-probe and AArch64 builds link **0 PC RenderWare
source objects** and 43 RWMBR inputs into the game, with Vulkan as the only backend. The CPU reader
DSO links 137 objects, none compiled from `src/RenderWare/` or RWMBR. Match the final
Ninja link commands against `compile_commands.json` for both targets: the 25 PC survey
entries are not link inputs. Registry-off and reader-off retain 71 PC and 65 RWMBR inputs.
In live, all 220 matching game names resolve to the reader (209) or platform (11).
The renderer references 66 reader and three platform names. The inventory counts 68
registry objects, not the entire DSO.

**This is not an independence test.** The reader registers the game core, including reserved
module slots and the World, Skin and MatFX descriptors. `platform/librw_engine.c` supplies
file, scene and draw hooks. Rebuild the executable and CPU DSO together: the old world,
world-light and clump-stream binders are gone. PC layouts, plugin offsets and game
callbacks remain. Window requests, render states, Rx nodes, GPU format mapping and the
queue still reach the renderer. The original PC units remain available in the off builds.

* `skin_abi.c` manages the aligned matrix cache, skin lifetime and stream records, including
  the older inverse-matrix prefix. `fx_stream.c` provides MatFX module and stream services.
  `skin_pose.c` now prepares atomic-space and world-space palettes from node frames,
  local matrices or world matrices. The reader owns the scratch palette; consume it
  before the next preparation or module close. A shared hierarchy and frame number
  do not uniquely identify the skin or atomic transform. CPU blending uses packed
  byte indices, a positive weight prefix, byte strides and optional normals.
  `skinmbr.cpp` retains array locks, GPU vertex packing and 3x4 uploads. The live
  game imports three reader services, not `_rpSkinGlobals` or the old C++ helpers.
  Both plugins use renderer backends; these are not native librw rendering pipelines.
* `mesh_abi.c` and `mesh_topology.c` own builder storage, mesh streams, triangle lists,
  strip construction and graph callbacks. A rejected optimization leaves the builder with
  the caller. Compare non-degenerate triangles by material and winding, not just index
  counts. Ignore-winding callbacks may reverse orientation.
* `world_abi.c`, `world_links.c` and `world_stream.c` own BSP traversal, links and streams.
  A streamed world owns one allocation for the tree and arrays. Release constructed leaf
  plugins, ties, entries and meshes before freeing that allocation; separately created
  sectors own their arrays. A sector uses a borrowed material window when rebuilding meshes.

* `frame_abi.c` registers a reader module with no PC frame globals. The reader owns dirty-list
  initialization, dynamic allocations and teardown. `framelist_abi.c` calls the reader stream,
  registry and graph operations directly. The optional `PortLibrwFrame` cursor supplies native
  words only for an active scene import; a negative return is fatal, not a fallback. The game
  still accesses `RwFrame` and plugin payloads directly. Static frames belong to their callers.
* `raster_abi.c` owns the context stack and keeps a private record **before** the game payload.
  There is no inline RWMBR device plugin, device size registration or `RasterExtOffset`. Only
  live allocated rasters have a record: never pass stack format queries to `LibrwRasterData`.
  `raster_pixels.c` handles images, palettes and packed pixels. A view borrows its root and must
  be destroyed before it. Shutdown drains views before owners. A target owns its color texture;
  an independent replacement is released separately. Native imports copy retained
  base pixels using the same allocator as teardown. Rebuild the executable and reader together.
* The renderer still accesses `LibrwRasterState` and supplies typed GPU operations (target,
  texture, upload, row readback and viewport). These handles are not native `rw::Raster`s.
  `device_system.c` handles requests and `raster_ops.c` fills the standard table.
  `renderer/raster_backend.cpp` submits GPU clears, camera copies and textured quads.
  The display descriptor is copied; its callbacks must outlive the open engine.
* `camera_abi.c` owns registration, module lifetime, allocation, updates, cloning and
  streaming. `camera_projection.c` builds the CPU view and frustum. `camera_links.c`
  owns sector storage and clump membership; a clone inherits the world, not the sector
  array or clump link. `clumps_abi.c` handles the camera records directly. Atomic and
  clump visibility walks run in `world_links.c` over a borrowed sector span.
  `clumps_abi.c` also handles frame and geometry lists, atomic, light and plugin streams.
* `camera_view.c` prepares the GPU matrices, half-pixel shift, clear rectangle and
  target transitions. Updates are not nested. Complete an outstanding view before
  draining raster storage. The adapter still selects RQ targets, applies winding and
  matrices, manages GL clear state and queues work. Fog and immediate draws still
  read the public camera payload. This is not a native `rw::Camera` or a standalone
  renderer. Rebuild both sides of the device and clump stream descriptors together.

* `images_abi.c` owns the image registry, object storage, pixel lifetime and gamma tables.
  `image_io.c` owns the search path and format list. A decoder can change the path without
  invalidating an active search. `image_stream.c` reads and writes an IMAGE body with a
  16-byte STRUCT descriptor followed by rows and an optional RGBA palette. Wire stride
  may differ from the reader stride. Row padding is not image content; output padding
  is zeroed. The read entry expects the caller to have consumed the outer chunk header;
  it cannot enforce a parent length that the ABI does not pass in.
* `textures_abi.c` owns the texture and dictionary module, stores, pools, default dictionary,
  current pointer and callback slots. Dictionary membership does not increment the reference
  count. Detach before dropping the dictionary's reference; a material can outlive the
  dictionary. Close dictionaries before standalone textures, rasters and images.
  `texture_images.c` implements default image reads, names and mip generation. The game's
  TXD store can still replace the default find and read callbacks.
* `txd_abi.c` handles texture references, TXD headers, extensions and rollback.
  `native_texture.c` bounds the native STRUCT separately from the plugin extension. The
  generic reader runs plugins; `TxdLoad.cpp` retains its own split cursor, filter promotion,
  timing and anisotropy policy. The caller still supplies the outer chunk boundary. File
  and custom streams stage a native record in memory; memory streams borrow the bytes.
  The writer supports retained single-level 32-bit BGRX/BGRA texture rasters only. The
  game save helper checks representability before opening a file, not atomic replacement
  on a later I/O failure. Never infer missing or compressed mips from level zero.
* Registry-on omits `baimage.c`, `batextur.c`, `babintex.c`, `bantexgl.cpp`, `texcreate.cpp`,
  `d3d8tex.cpp` and `xboxtex.cpp`. Registry-off retains the legacy import path. Rebuild
  executable and reader together: the `LibrwDevice` stream callback is gone. The raster
  backend's `uploadNative` takes format, level dimensions, index/count, byte length and
  borrowed pixels. Level zero returns an owned opaque texture handle. A failed later
  upload leaves that handle with the raster for teardown. Neither the descriptor nor
  its pixels may outlive the call in the queue. No decoder gets a plugin stream.
* `native_import.cpp` reuses `LibrwReadUi` and `LibrwReadWorld`; the executable selects
  UI files and resolves paths. Failed UI import releases the partial dictionary. Only
  an unsupported world layout (zero), not an invalid record or failed upload (negative),
  can select the compatibility parser. `GTASA_LIBRW_WORLD=1` permits omitted sub-block
  mips in validated chains by reusing the previous block prefix. The strict compatibility
  parser requires explicit sizes and pixels. The D3D9 paths retain BGRX/BGRA base bytes
  separately from RGBA uploads. DXT1/1A, DXT3 and DXT5 stay compressed at this boundary.
* D3D8 uses explicit raster locks for linear levels, including luminance expansion;
  DXT and paletted D3D8 are not supported. Xbox validates its palette and total span,
  uploads only the compressed base and skips the remaining payload. Raw Xbox data is
  not unswizzled; a returned descriptor does not imply usable pixels. There is no full
  cube-map decode. Supported 16-bit mobile records still use the ordinary raster path.

Run `librw_engine_abi` for poisoned standard slots, allocator modes, failed construction,
borrowed handles, mip rollback, frame, camera, image and texture streams, world switches,
TXD plugin and truncation failures, shared texture references and shutdown.
For omitted-level and partial UI rollback coverage, run that executable in the same
sandbox with `GTASA_LIBRW_WORLD=1` and `GTASA_TEST_UI_TXD` pointing at `models/hud.txd`.
These tests intentionally leave live objects (including one camera mid-update) for cleanup;
the final allocations and frees must match.
The live world has the stricter **zero pending before cleanup** requirement.

### M2 RWMBR inventory and migration order

Count objects from the final `ninja -t commands gta_sa` link, not files found by a glob.
The table groups the 59 M1 inputs by SDK directory. The GLES2 and Vulkan targets each
compile `rq/RQBackendTable.cpp`. An object with no strong global definitions, such as
`drvequat.cpp`, is not a migrated feature.

| SDK group | M1 | After M2 | Boundary to preserve |
|---|---:|---:|---|
| `driver/mbr` | 9 | 0 | |
| `gl2toes2` | 19 | 0 | |
| `plugin` | 3 | 0 | |
| `world/pipe` | 4 | 0 | |
| `rq` common | 8 | 0 | |
| `rq/es2` | 8 | 0 | |
| `rq/vulkan` | 8 | 0 | |

1. **Skin (first batch).** Exercise `librw_engine_abi` for both spaces, different atomics
   sharing a hierarchy, invalid palettes, four weights, optional normals and stride guards.
   `skin_reinstance` checks stored vertex bytes with a stubbed pipeline; it is not alone
   evidence that the game uses the reader. Check the actual `skinmbr.cpp.o` imports too.
2. **Mesh entry and callback boundary (second batch).** The RWMBR input count is unchanged.
   `nodeOpenGLAtomicAllInOne.cpp` imports `LibrwMeshAtomic` and installs `LibrwMeshReinstance`;
   the sector node imports `LibrwMeshSector`. `openglpipe.cpp` passes `emu_ArraysDelete` to
   `LibrwMeshDestroy`. The reader owns the resource lifecycle, not the GPU arrays. Check the
   actual node imports and `mesh_entry.c.o`, not just the absence of legacy helper names.
   The reader adds four exports (878 to 882); rebuild the game with its matching CPU DSO.

   `mesh_layout.h` is shared by the reader and renderer. `GTASA_LIBRW_MESH_ENTRY` retains
   the aligned header: 48 + 8 bytes before the first LP64 mesh, not 48 + 4. This changes no
   stream record. Off builds retain the old layout, unchecked index allocation and partial
   construction risk. Rebuild all header consumers, including custom pipes, Skin and MatFX.

   `librw_engine_abi` checks three-mesh index rebasing (including the full 16-bit span),
   unindexed ranges, ownership, serial replacement, rejection, dirty locks and cleanup.
   A partial resource counts only initialized slots, including the rejecting callback's slot.
   Atomic callbacks receive the atomic even when the geometry owns the entry. Skin saves
   the default reinstance callback; MatFX saves the default instance callback. Test these
   wrappers with the reader in addition to the standalone Skin mock and the world smoke run.
3. **Device operations (third batch).** Registry-on drops `bastdogl.cpp`, `basprigl.cpp`
   and `bautilgl.cpp` from the game link. The separate renderer adapter is not counted as
   an RWMBR input. Check `LibrwBindDisplay` and `LibrwPackIm2D` imports, the reader's three
   new objects and the adapter's GPU references. The CPU DSO adds two exports (882 to 884).
   Rebuild the executable with its matching reader. Device light accessors remain unchanged.

   Check the standard table directly for lock conflicts, failed readback/upload and invalid
   rectangles. Reuse caller-held compatible locks. Preserve the camera copy's root origin,
   view offset, clipped extents and opaque X byte. Do not release the borrowed target texture.
   Quad and clear command tests check state restoration. The registry-on path now uses
   target-relative clears rather than the empty `emu_glScissor` (see below). Off builds
   still use the legacy standards and do not have the partial-clear fix.

   `display_im2d.c` dispatches lines and triangles through the open device. Fallback packing
   swaps red/blue and clamps depth in scratch storage released at stop. A failed growth
   leaves the previous allocation intact. The borrowed Vulkan path bypasses this conversion.

4. **DXT fallback (fourth batch, VK-11).** `DXTTextureSwizzler.cpp` is no longer a
   registry-on game input. The two differential tests deliberately keep the legacy
   decoder for aligned reference images. Check `LibrwDecodeDXT` imports in `RQTexture`,
   `RQES2Texture` and `RQVKTexture`, not just the source list. Both off builds retain
   the old decoder. Do not run the old decoder on a 5x5 level.

   `librw/dxt.h` counts whole compressed blocks for the native reader and queue.
   `dxt.c` writes only logical pixels into a separate, tightly packed destination.
   Require the exact input byte count and sufficient output capacity. The 16-bit
   fallback interpolates in 565 precision; do not derive it by truncating RGBA8.
   The GLES adapter restores unpack alignment and avoids ATC conversion for the
   entire non-power-of-two chain on ATC devices. Native Vulkan can expand directly
   into the ring. The borrowed GPU continues using `rwvkStageMip` and its own padded
   row pitch. Hardware BC sampling is not expected to match CPU interpolation exactly.

   Run `librw_dxt` and `librw_engine_abi` for cropped rows, input and destination
   bounds, and a 5x5 native record. Ship the reader exporting `LibrwDecodeDXT` and
   the Vulkan DSO exporting `rwvkStreamOpenV3` with the matching executable. VK-10
   is not interchangeable. `vk-original` is a renderer control, not a registry-off build.

5. **Presentation (fifth batch, VK-12).** The registry-on display binds `PortShowRaster`
   in `renderer/present.cpp`. `bawines2.cpp` and the empty `emu_ArraysProcessQueue`
   are absent from the game link. The device descriptor keeps the 16-bit raster depth.
   No CPU reader or stream ABI change. Both off configurations keep the old driver.

   Resolve an alternate target before `Finish`. Skips still finish and restore the
   target but do not update pacing or smooth gradients. Submit exactly one swap via
   the typed FIFO or the host queue and recheck the target before restoring it.
   `Finish` is not a GPU reclamation fence. `ImplArrays.cpp` now balances a shared
   reference even if an array is unlinked before upload. The last owner queues its
   buffers for deletion; the backend still decides when GPU memory can be reused.

   `librw_present` checks operation order, flags, two consecutive skips, target changes,
   partial and complete batch cancellation and final buffer release. Pair this with
   `librw_vk.sh` for real worker, host, native and synchronous handoff coverage.

6. **Screen-space submission (sixth batch).** The registry-on display binds `PortInitIm2D`
   in `renderer/screen.cpp`, not `baim2dgl.cpp`. The fixed layout needs no vertex selector
   when blending or depth state changes. The reader still installs line and triangle
   wrappers. Both callbacks now use one validated draw path; reject malformed or oversized
   spans before touching the matrix stacks. The active camera view determines the projection,
   not its root raster. Preserve the PC depth mapping and the flipped-target pixel bias.

   `librw_screen` uses real matrix stacks and a recording sink to exercise all five modes,
   both callbacks, three target cases and a backend change. The borrowed path takes raw PC
   bytes; native rendering uses `LibrwPackIm2D`. This is not a replacement for GPU and GLES
   checks: the emulator still selects the shader and submits arrays.

7. **Device callbacks (seventh batch).** `PortBindLibrwDevice` and the anisotropy hook live in
   `renderer/device.cpp`; `baintogl.cpp` serves the off builds only. Matrices are written to the
   current stacks directly, so the matrix mode is untouched: every caller must leave it at
   `GL_MODELVIEW`. A clear passes its own color and depth and reads the stencil value from
   `RwOpenGLGetStencilClear`. Three emulator calls remain: the scaled viewport, the readback
   and the shaders' camera position. `librw_device` covers this without a GPU.

8. **2D drawing (eighth batch).** `renderer/screen.cpp` sends each Im2D draw and raster rectangle as
   one `RWVK_SCREEN` record: transform, constant fog, alpha threshold, vertices and indices.
   `librw/screen_draw.cpp` records it with four embedded programs from the fork (`vkscreen.cpp`).
   No emulator matrix, client buffer, vertex layout or translated shader takes part. Texture zero and
   the blend, depth and stencil commands that precede it in the stream still apply. Lighting, texture
   matrices and environment maps never do. The stream interface is V4: rebuild both sides together.
   Registry-on builds need `GTASA_RWVK_DIR` and link no GLES backend; GLES stays in the off builds.

9. **3D drawing (ninth batch).** The replacements are in
   `renderer/`: `render_state.cpp` (D3D9 render states), `draw_state.cpp` (what a draw takes besides its vertices),
   `mesh_pipe.cpp` (atomic and sector nodes), `mesh_lights.cpp`, `mesh_skin.cpp`, `mesh_matfx.cpp` and `custom_pipes.cpp`.
   `librw/draw.cpp` sends Im3D. Each draw is one `RWVK_MESH` record; `vulkan/draw.cpp` records it on the render thread.

   The producer writes `portDraw.block` directly. The stream compares it with the last block it accepted and sends the rows
   that differ, so there are no dirty flags to keep. A bone palette is sent when its serial changes. A geometry is one GPU
   buffer until it is locked; from then on its vertices stay on the producer's side and travel with every draw, as the
   day and night buildings change theirs all the time.

   Texture stage 1 is bound through `PortSelectTexture` before the draw. `Overlay` in `mesh_matfx.cpp` puts back the
   states of a second pass. Local lights only switch lighting on: the game turns its point lights into directional ones.

   `librw_mesh` covers the producer's rules, `librw_dispatch` the record, and `librw_mesh_gpu` compares every variant with the
   emulator's generated shader on a real device. Run the last one in the GPU sandbox after any change to `mesh.vert` or
   `mesh.frag` (then `shaders/mesh.sh`).

10. **Vulkan host (tenth batch).** Registry-on builds compile nothing from RWMBR. `renderer/vulkan/queue.h` is the producer's
   only way to the render thread and `texture.h` its handles. Every command takes the stream; without a thread each is
   drained before the call returns. `device.cpp` picks the device and paces the swap; the fork owns memory, frames,
   swapchain images and modules. Pipelines are found on disk by the program's name (`programs.txt`), so change the name in
   `draw.cpp` with a shader's inputs. `PortTarget` keeps its depth first: the stream tells a target from its color by address.

   The entries above describe steps on the way. Files they name under RWMBR or `librw/` as registry-on no longer are.
   Run `librw_vk.sh` with and without `GTASA_LIBRW_WORKER=0`, the handoff probe, and the validation layer after a change here.

`gl2toes2` symbols imported by objects outside `gl2toes2` and `rq`: 0 (58 from 12 objects before the ninth batch, 66 from 14
before the eighth).

Source searches for offsets or callbacks include disabled branches. Confirm active
providers with the target flags and object imports. A missing direct reader import
in the queue does not rule out an indirect call or a borrowed pointer.

## PC plugin tables and live object storage

With the CPU reader enabled, `GTASA_LIBRW_REGISTRY=ON` replaces `batkreg.c` and `batkbin.c` at
build time. The reader DSO owns stable pages of PC entries, registration and lifecycle traversal
(`librw/registry.c`). `registry_stream.c` walks memory extension chunks for both read and skip.
Reads retain stream identity, narrow the limit during callbacks, require exact consumption and
restore the enclosing limit on return. Unknown chunks and explicit skips do not invoke readers.
Both preflight and host adapters use the CPU record decoder described below. The reader also links `librw/registry_bridge.c` for registration and stream writes. This is a compatibility table, not a translation of PC
offsets into native librw classes. A runtime choice of renderer does not restore the old registry.
Use a separate build with `-DGTASA_LIBRW_REGISTRY=OFF` for that comparison. `librw_registry`
checks registration, offsets, rollback, unknown chunks, always callbacks, reset, nested memory
reads, unaligned headers, skipped chunks, short reads and malformed records.

### Material lifetime and clump membership

With the replacement registry, `librw/object_abi.c` implements `RpMaterialCreate`, `RpMaterialClone`,
`RpMaterialSetTexture`, `RpMaterialDestroy`, `RpClumpAddAtomic`, `RpClumpRemoveAtomic`,
`RpClumpForAllAtomics` and `RpClumpGetNumAtomics` in the CPU reader. The original implementations
are excluded, not called through forwarding stubs. Verify `U` in `nm -D gta_sa` and `T` in
`nm -D librw/libgtasa_librw_ui.so`. The game still uses PC struct fields, plugin offsets and list
sentinels. `RpMaterialClone` is used by the runtime test rather than directly by game objects.

Material and light modules now own their stores and free lists in the reader. A private link
tracks non-store payloads even with free lists disabled. Close drains lights; material owners
must release their references before MatFX closes. `LibrwBindMaterials` and `LibrwBindLights`
are gone. `librw_object_abi` tests core module order, three storage modes, self-assignment,
borrowed references, constructor rollback and mutable iteration. `librw_engine_abi` exercises
light teardown, cached texture references, material rights, list aliases, refcount overflow,
truncated streams and failed module starts. Disabling reader allocation alone does not switch these
operations back to PC. Both allocators must drop the grass mesh creator's reference after
`RpAtomicSetGeometry`; test `GTASA_LIBRW_OBJECTS=0` as well as `1` with `GTASA_TEST_RECORDS=1`.

### Frame, atomic, clump and geometry operations

At the graph ABI stage the registry-on CPU library added 45 C ABI definitions. This excluded
`batypehf.c` and the corresponding implementations in the host units. Only 32 of those were directly imported by
`gtasa_game`. Check all three boundaries separately: reader exports, dynamic imports from `gta_sa`
and the object-level inventory. Some exports are used only inside the DSO or by tests.

| Reader unit | Operations in the CPU library | Still on the host |
|---|---|---|
| `frame_abi.c`, `framelist_abi.c` | Frame module, plugin registration, dynamic allocation, hierarchy cloning and rollback, synchronization, attachment, traversal and frame-list streams | Optional scene cursor, caller-owned storage, public layout and game plugin callbacks |
| `graph_abi.c`, `clumps_abi.c` | Atomic and clump lifetime, shared geometry, interpolated bounds, frame assignment, clone mapping, instance and render traversal, registration and streams | Pipeline callbacks, optional scene cursor and game plugins |
| `materials_abi.c`, `material_list.c` | Material rights, reference ownership, list allocation and streams | Game reference owners and effect callbacks |
| `geometry_abi.c` | Plugin-expanded geometry layout and lifetime, morph arrays, material list references, triangle assignment, lock invalidation, `RpGeometryUnlock` mesh building, streams and registration | Optional scene import and game access to public arrays |

`librw_graph_abi` exercises both allocation modes, injection of allocation and plugin failures,
child reparenting, independent subtree destruction, shared geometry and render callback failures.
Source frame roots temporarily point to clones; restore them before clump plugin copying or any
failed return. A frame does not own its attached light or camera. Detach survivors before releasing
the frame, including for frame-first shutdown. The frame module no longer borrows a host service table. These are still PC-compatible objects, not native
`rw::Frame`, `rw::Clump` or `rw::Geometry` instances.

`GTASA_LIBRW_SCENE=1` uses the shared NodeName, PipelineID and visibility payload rules.
`GTASA_LIBRW_OBJECTS=1` additionally delegates the allocation and live lists for PC frames,
atomics, clumps, geometry, morph arrays, materials, rasters, textures, dictionaries, cameras,
lights, worlds and images to the CPU reader's allocator. The PC ABI still determines the exposed
payload layouts; private storage does not count toward game plugin offsets. No PC pointer is a `rw::Frame`,
`rw::Atomic` or `rw::Clump`. Caller-owned static frames are not allocations. The thirteen store reports
must balance with `pending=0` before shutdown cleanup. A balanced total alone can hide leaks.
The Linux `vk-full` launcher sets both options; `GTASA_LIBRW_OBJECTS=0` selects the compatibility pools.

The clone tests preserve the full hierarchy ID, atomic model and flags, and clump callback.
A new clump starts at alpha 255. Name storage includes a terminator even for 23-byte names.
The CPU fixture tracks actual allocation addresses: librw 18532c2 does not decrement its debug
frame counter on hierarchy destruction. Sandbox tests also exercise the real PC registries,
shared geometry, morph relocation, material colour copies and both destruction orders.

## Game records and resource ownership

`GTASA_LIBRW_REGISTRY=ON` builds the Linux record adapters with `GTASA_LIBRW_RECORDS`.
`game_records.c` decodes little-endian fields without casting file bytes to host structures.
`game_input.h` borrows bounded memory or owns a temporary copy for file/custom streams. The input
must outlive all borrowed views. The host callbacks still use PC offsets, game pools and resource APIs.
Ship a matching reader DSO: older packages lack `LibrwDecodeGameRecord` and `LibrwNextEffect`.

| Wire record | CPU reader | Remaining host responsibility |
|---|---|---|
| Environment material | Five floats, ignore the serialized pointer | Quantize for the game, copy full pool entries without writing the shared default; environment texture is borrowed |
| Specular material | Coefficient and terminated copy of a 24-byte name | Own one texture reference per active slot, release on replacement, allocation failure or destruction |
| Night colours | Presence and exact vertex span | Separate day and night tables, replace only after both copies succeed; day defaults to night if no prelight exists |
| Breakable | Version, three counts, array offsets and triangle/group indices | Copy arrays, align native texture pointers, resolve group names and release references with the geometry |
| 2D effects | Validate the list, iterate positions, types and payload spans | Interpret type-specific attributes and own light textures, signs and the aligned effect array |
| Collision | Distinguish legacy, COLL, COL2 and COL3; bound legacy array lengths and check modern header sizes | Bind to the captured model owner; `CFileLoader` still materializes the model and interprets internal offsets |

The decoder is not a full validator for collision internals or every effect subtype. Real archive field
comparisons exercise the decoder, not all resource side effects. Set `GTASA_TEST_RECORDS=1` in the
isolated scene test environment to require the live car and geometry marker. The fixture runs after
car pool creation, checks both destruction orders, verifies default isolation and reference counts,
and tests replacement, malformed input and retained copies of night colours, fragments and effects.

## Startup and ownership gates

`src/Game/Core/Main.cpp:PluginAttach` has 17 calls. The table separates available mechanisms
from PC-owned state. A row is not complete until its game objects are created, used, cloned where
applicable, and destroyed without the corresponding PC registry or callbacks.

| Entry | Current boundary | Required evidence before switching |
|---|---|---|
| `RpWorldPluginAttach` | Reader World module with PC layout and renderer hooks | Camera/light add, detach and teardown; no retained scene links |
| `RpSkinPluginAttach` | Reader skin streams, pose and CPU blend; PC geometry layout and renderer bone uploads | Weight/index validation, reinstance after edits, clothes/body rebuild and unload |
| `RtAnimInitialize` | PC animation and interpolation calls | Keyframe scheme registration, blending and teardown |
| `RpHAnimPluginAttach` | Selected hierarchy reads; PC runtime | Node IDs, hierarchy clone, animated matrix and attachment comparisons |
| `NodeNamePluginAttach` | CPU name import and shared clone rules; PC offset | Retire PC registry and verify hierarchy lookup after streaming |
| `CVisibilityPlugins` | Shared lifecycle, separate Atomic, Frame and Clump offsets | LOD, alpha order and real vehicle render callbacks |
| `RpAnimBlendPluginAttach` | PC Clump extension | Association lifetime, independent clones and destruction |
| `CTxdStore` | Shared parent constructor and copy, PC offset and streaming owner | Parent lookup, shared references, unloading and reload |
| `RpMatFXPluginAttach` | Reader MatFX module and streams; renderer pipeline backend | Effect flags, environment coefficients, frame and texture lifetime |
| `RpUVAnimPluginAttach` | librw UV animation exists; game uses PC dictionary | Dictionary switching, time advance and UV transforms |
| `CCustomBuildingRenderer` | CPU night colour span, owned host tables | Changing time/weather and reinstance |
| `CCarFXRenderer` | CPU environment/specular reads, host material pools and atomic extension | Reflections and vehicle damage |
| `RpAnisotPluginAttach` | Texture extension in `GTASA_RWVK_STATES` builds | Compare requested level and selected sampler on real textures |
| `BreakablePluginAttach` | CPU layout and indices, host geometry and group textures | Fragment lifetime after geometry unload |
| `CCollisionPlugin` | CPU envelope, host model loader, zero-sized registration | Nested vehicle attachment, inner offsets and unload |
| `C2dEffect` | CPU list iterator, host effect attributes and resources | Lights, signs and effects after model reload |
| `PipelinePluginAttach` | CPU ID import and shared clone rules; PC offset | Selection of the intended SA pipeline and retirement of PC registration |

Under `src/Game` the direct registration sites are **14 object extensions**, **8 with stream
registration**. These counts are not the 17 startup calls. Group by destination when replacing
objects; do not register a plugin against one class and interpret its offset on another.

| Destination | Extensions (`*` has a stream registration) |
|---|---|
| Frame | Node name*, visibility |
| Atomic | Visibility, pipeline ID*, car environment instance |
| Clump | Visibility, animation blend, collision* |
| Geometry | Extra vertex colour*, breakable*, 2D effects* |
| Material | Car environment*, car specular* |
| TexDictionary | TXD parent |

`LibrwReadClumpPlugins` supplies sparse NodeName and PipelineID records in stream order. The PC
callbacks check the stream cursor and length before copying the decoded payload and skipping its
wire bytes. A missing plugin is distinct from an empty name or a zero ID. The CPU reader owns the
borrowed data only until the callback returns. Ship the executable with its matching reader DSO.
`librw_scene_import` covers the host boundary with a simulated reader; `librw_rig.py` checks the
actual reader against both archives. Full rig runs of `librw_vk.sh` require both import markers.

The fork's `src/rwplg.h` and `src/plg.cpp` provide registration, constructor, copy, stream and
destructor hooks. Compare callback order, extension offsets for the correct class, and ownership on
successful and failed reads. Cover `RwStuff/NodeNamePlugin.cpp`, `RwStuff/PipelinePlugin.cpp`, `RwStuff/TxdStore.cpp`
and `Animation/RpAnimBlend.cpp` explicitly: each accesses plugin memory by offset.

`src/Game/RwStuff/TxdLoad.cpp` requests maximum anisotropy at high quality. In
`GTASA_RWVK_STATES` builds, the texture extension in `port/linux/stubs/render_null.cpp` initializes
to one, copies the level, quantizes requests to 1/2/4 within the backend limit and forwards the
change to the raster when supported. Other builds retain the stub. The stored level is not by
itself evidence of which sampler was bound.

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
