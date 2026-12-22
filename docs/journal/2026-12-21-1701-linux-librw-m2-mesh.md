# 2026-12-21: Linux M2 — mesh entries and pipeline callbacks

**Done** — Registry-on atomic and sector nodes now ask the CPU reader for a mesh
entry. `mesh_entry.c` selects the owner, invalidates stale entries, rebases indices,
walks instance callbacks and handles reinstance and rollback. `mesh_layout.h` is the
shared C/C++ in-memory layout. The renderer supplies the primitive table, GPU array
operations and plugin callbacks. No stream change or visible change intended.

**Learned** — With a three-mesh resource in a filled arena, rejecting the second
callback reached a third handle of `0xa5a5a5a5a5a5a5a5`. Failing the second index
allocation instead reproduced a UBSan null store in `openglpipe.cpp`. Initialize a
slot before counting it, but count it before entering its callback: even a rejected
callback may already own a GPU array. Both reproducers now pass with the renderer
cleanup trampoline and instrumented reader. The off paths retain the old risks.

**Decided** — Keep the one-morph cache on the geometry, other morph caches on the
atomic and sector caches on the sector. Reinstance rejection drops the whole entry;
only clear the geometry lock after a successful default update. Do not skip Skin's
wrapper on an unlocked cache hit. MatFX still wraps the default instance callback.
The reader releases CPU indices and delegates stored-array deletion to the renderer.

**Checked** — `librw_engine_abi` now injects allocation and callback failures at all
three positions using the reader arena. Isolated Skin and MatFX fixtures exercised
reader reinstance and rejection with mock GPU calls. Ten renderer/test consumers per
configuration agreed on layout (LP64 offset 56 when enabled). Live and probe 26/26,
registry-off 22/22, reader-off 7/7, AArch64 host-arena QEMU 24/24. Four ASan/UBSan
suites, model/rig/UI/world checks, GPU, allocation and host/native controls, 32 reopens
and partial ASan world passed. Live 1280x800; 13 object classes with no pending objects.
The three integrated links retain 0 PC and 58 RWMBR inputs; one new reader object,
four new imports and no removed reader exports. Both off executables are byte-identical.

**Next** — The GPU callbacks, pipeline nodes, draw paths and device still belong to
the renderer. These checks do not establish visual parity, long-play stability,
physical ARM behavior or full renderer sanitizer coverage.
