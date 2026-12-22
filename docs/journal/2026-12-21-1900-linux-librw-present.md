# 2026-12-21: Linux M2 — presentation and shared arrays (VK-12)

**Before** — `bawines2.cpp` still provided the show callback and the 16-bit
raster depth in registry-on builds. Its post-swap `emu_ArraysProcessQueue`
was empty. The actual failure was earlier: `Store` counted each shared array,
but deleting one before `Construct` only unlinked it. The final uploaded
owner could not release the buffers. The old code passed the 192 frame
transitions and failed the zero-live-buffer assertion in `librw_present`.
This is a fixture result, not a reported gameplay failure.

**Changed** — The display binds `PortShowRaster` in `renderer/present.cpp`.
Resolve before finish, update pacing and smooth gradients only on a real
swap, send one typed or legacy command and restore the current target.
`ImplArrays.cpp` drops the unlinked reference and clears the batch pointer
before the last release. Do not destroy in-flight buffers at a swap.
Registry-on links 53 RWMBR inputs (52 unique), no `bawines2.cpp` and no PC
RenderWare objects. No DSO or packet change. Both off builds retain the
legacy path, including its pending-array issue.

**Checked** — Live and probe CTest 28/28 each; registry-off 22/22 and
reader-off 7/7 with identical off executables. ASan/UBSan with and without
the typed sender and QEMU AArch64 passed the new test. QEMU also passed
24 earlier checks and DXT. Vulkan GPU suite, worker, host, native world and
32-reopen handoff passed. Worker: 809 swaps and presents, 4,605 buffers
and 3,017 images all freed. Five sampled 1280x800 opening frames matched
before/after (one static image, not motion coverage). Diagnostic card:
`logs/m2present.IKMuQGbH/present-before-after.png`. The VK-12 packages each
verified 15 files plus 410 external data files. Private x86-64 copies reached
state 5 on Vulkan and GLES, QEMU GLES reached state 7. No deployment.

**Remaining** — No physical ARM, visual, long-play or non-Linux gate claim.
The queue, alternate-target emulator and stored-array implementation remain
RWMBR dependencies. Next audit `baim2dgl.cpp` and its state and submission
callbacks, including synchronous and typed paths. `drvequat.cpp` is empty.
