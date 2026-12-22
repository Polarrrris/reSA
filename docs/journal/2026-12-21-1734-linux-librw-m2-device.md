# 2026-12-21: Linux M2 — device dispatch, raster operations and Im2D

**Done** — The registry-on reader now dispatches device requests and installs the
raster standard table. It chooses CPU or GPU copy, checks formats and rectangles,
handles CPU clears, rebases view coordinates and prepares textured quads. It also
builds line and triangle indices and packs fallback Im2D vertices. The renderer
keeps window and GPU operations, presentation, projection, render states and the
borrowed Vulkan submit path. Its single texture slot no longer requires four heap
allocations or a cached engine allocator. No visible change intended.

**Learned** — With a caller-held destination write lock, a failed source read in
`basprigl.cpp` released the caller's lock. With both locks held, UBSan caught a
null argument to `memcpy`. Borrow compatible locks and release only those acquired
by the operation. Test the standard callback's result: PC's public render wrappers
return the source even when a standard fails. The post-effects copy uses the camera
width, not a possibly stale stride. Target color textures remain borrowed.

**Decided** — Keep the existing device descriptor and add an explicit display
binder. Restore effective depth and blend state after temporary commands. Do not
restore a zero viewport for views, or read a clear color the emulator cannot query.
The scissor implementation is still a stub; passing a clip is not proof of GPU
partial-clear behavior. The legacy off paths retain their old code and risks.

**Checked** — Live and probe 26/26 each, registry-off 22/22, reader-off 7/7, AArch64
host-arena QEMU 24/24. Four ASan/UBSan suites, Skin, MatFX, model, rig, UI, world,
GPU, both allocator paths, host/native controls, 32 reopens and partial ASan world
passed. A recording renderer fixture checked 64 quad states, 128 clear calls and
copy failure/reuse. The integrated links have 0 PC, 55 RWMBR and 136 reader inputs;
both off executables remain byte-identical. No visual, long-play, physical ARM or
full renderer sanitizer claim.

**Next** — Evaluate GPU clipping separately before changing emulator or queue
semantics. The remaining driver, draw, shader and queue paths are not independent.
