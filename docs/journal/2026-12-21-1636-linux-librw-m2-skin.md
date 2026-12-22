# 2026-12-21: Linux M2 — skin transforms and mesh alignment

**Done** — Mapped the 59 live RWMBR inputs (58 paths) and their direct object-level
imports. `x86matbl.cpp` supplied two helpers used by the renderer and a third for
world-space output. The registry-on reader now implements both palette spaces and
CPU blending in `skin_pose.c`. The renderer owns GPU packing, upload and array locks.
All three integrated links now have 58 RWMBR inputs (57 paths), no PC core inputs
and 132 reader objects. The reader adds three exports (875 to 878). The game no longer
imports `_rpSkinGlobals`. The 220 matching game names retain their M1 providers.

**Learned** — Reusing a palette by hierarchy and render frame alone can apply another
atomic's transform. Reuse the allocation but compute the requested pose each time.
The isolated comparison linked the original M1 blend object only into the test. All six
space/source combinations agreed on the matrix vectors. The 512 strided vertex cases
matched byte-for-byte, including padding, absent normals and weight-prefix termination.
The renderer callback fixture exercised both weight formats, CPU fallback and array
unlock on an invalid bone index. The standalone mock alone does not test the real DSO.

Instrumenting the callback fixture exposed a separate LP64 misalignment, reproduced
with the pre-M2 `skin_reinstance.cpp` and node. A 48-byte resource and four-byte
header put the first 8-aligned mesh at byte 52. Allocation and access both advance
by the header size. Registry-on aligns that header, moving the mesh to byte 56 without
changing disk records. All ten active header consumers per build agree. The standalone
and integrated fixtures then passed ASan/UBSan. Both off builds keep their legacy
layout and byte-identical game executables; the legacy alignment risk remains there.

**Checked** — Live and probe 26/26 each, registry-off 22/22, reader-off 7/7. AArch64
cross-build and host-arena QEMU 24/24. Four ASan/UBSan suites (65 instrumented reader
objects), scene/rig/UI/world fixtures, GPU, both allocation paths, host/native controls,
32 same-device reopens and partial ASan world passed. Live: 1280x800, 13 object classes
with no pending objects. No visible change intended. No visual equivalence, long-play,
physical ARM, full renderer sanitization or GPU leak claim.

**Next** — See `docs/linux-librw-coverage.md` for mesh entry ownership and callback
rollback checks before splitting renderer responsibilities further.
