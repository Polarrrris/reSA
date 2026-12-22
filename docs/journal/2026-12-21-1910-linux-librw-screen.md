# 2026-12-21: Linux M2 — Im2D submission

**Before** — A recording sink accepted 30 normal packed draws from the old
callback, then caught a null index pointer with count four reaching
`emu_ArraysIndices`. This is a malformed-input fixture, not a reported game
crash. The projection check compares float values rather than bytewise signs
of zero. Local diagnostic: `logs/m2im2d.9M5fLwZ7/screen-before-after.png`.

**Changed** — `renderer/screen.cpp` installs the two primitive callbacks.
They validate spans and camera dimensions before drawing, share the screen
projection, restore three matrix stacks, and select either unmodified PC
vertices or the reader's packed stream. Backend selection is not cached
across opens. Alpha and depth changes no longer call an empty vertex
selector on this path. The registry-on link removes `baim2dgl.cpp`: 52
RWMBR inputs (51 distinct), no PC RenderWare objects. No DSO change.

**Checked** — Live and probe 29/29 each; registry-off 22/22 and reader-off
7/7, both off executables unchanged. QEMU AArch64 24 plus DXT, presentation
and Im2D. The new test passed under ASan/UBSan with and without the borrowed
path. Vulkan GPU checks, worker, host, native and 32-reopen handoff passed.
Five opening samples on Vulkan and one on software GLES matched their
respective prior x86-64 builds; the Vulkan samples were one static image.
x86-64 and QEMU GLES reached state 7. No physical ARM, gameplay visual,
long-play or non-Linux gate claim. No new package or deployment.

**Next** — Audit `baintogl.cpp` device, target, view and clear callbacks,
including native texture uploads and the anisotropy hook. `barstate.cpp` is
the other substantive driver unit. Arrays, shaders and render queues still
use RWMBR; removing the driver is not full renderer independence.
