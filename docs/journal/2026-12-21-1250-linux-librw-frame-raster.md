# 2026-12-21: Reader frame and raster lifetimes

**Done** — Registry-on builds no longer link `baframe.c`, `babinfrm.c`, `baraster.c` or
`baconvgl.cpp`. Frame-list import now has one optional cursor, not a table of host stream,
allocation and graph callbacks. The reader owns frame and raster module open/close, view
lifetimes, the context stack, CPU pixels, image conversion, locks and mip generation. The
game still sees its ABI payload. Renderer-facing state is not a game plugin. No visible
change intended. Keep VK-10 as the comparison build.

**Learned** — The old mip lock set aside the base pixels before allocation could fail and
then saved the reduced dimensions as the originals. Allocate first, commit only on success,
and restore dimensions and pixels even after a failed upload. Distinguish the target's
borrowed color from a replacement texture. A raw store close cannot run plugin destructors;
exercise it with live objects in both allocation modes and with free lists disabled.

**Checked** — Registry on/off and reader off: 26/26, 22/22 and 7/7 CTests. AArch64 host-arena
sandbox: 24/24. Four ASan/UBSan suites with leak checking, a separate partly ASan-instrumented
world without leak checking, both object allocation modes, GPU, native and host controls,
32-reopen handoff, scene and rig checks passed. Seven packed formats: 917,504 comparisons
against the old conversion routines with no mismatches. No device deployment, long-play,
visual equivalence or non-Linux build claim.

**Next** — See `docs/linux-librw-coverage.md` for the remaining callback and payload boundary.
The host core registration, PC camera/texture/image and world services, device, nodes, blits,
native texture I/O and queue remain dependencies. Do not call this a standalone librw port.
