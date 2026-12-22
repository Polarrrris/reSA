# 2026-12-21: Frame, atomic, clump and geometry ownership in the CPU reader

**Done** — The Linux registry build excludes `batypehf.c` and replaces 45 more PC ABI operations
with implementations in `frame_abi.c`, `graph_abi.c` and `geometry_abi.c`. Frame trees, attachment
links, atomic and clump cloning, shared geometry, interpolated bounds, morph storage and triangle
material references now use the CPU reader's lifecycle and allocation interfaces. The module
bindings retain host services for synchronization, render callbacks, resource and mesh cleanup,
light/camera removal, material capacity, errors and fallback allocation. These are PC-compatible
payloads, not native librw classes. No visible change intended; no visual parity claim.

**Learned** — A frame clone temporarily replaces each source root with the corresponding copy.
On failure, restore source roots and discard only constructed payloads and their owned allocations.
Reject an atomic with no corresponding cloned frame rather than returning an incomplete clump.
`librw_graph_abi` injects failures at each of the five construction steps in a two-atomic clone,
checks failed morph growth, shared geometry, dirty links, render failure and both allocation modes.

A separate ASan fixture following the frame-first order in `LightsDestroy` reproduced a write to
a freed frame's list sentinel in `_rwObjectHasFrameReleaseFrame`, despite balanced world counters.
Detach surviving objects before freeing the frame, without destroying them. The same fixture passed
after the fix. The permanent graph test also destroys an attached subtree and a clump member first.

**Checks** — Comparing the exact game import sets, 32 names changed provider, none disappeared:
201 to 169 core, 7 to 39 reader, 11 platform. Verified the reader definitions and executable imports
on x86-64, the handoff build and ARM64. The registry-off and disabled executables were byte-identical
to their backups. CTest 25/25 integrated, 22/22 registry off, 7/7 disabled. Standalone graph, material
and registry/decoder ASan/UBSan tests passed. Compared 14,865 models and 56,758 game records.
GPU, worker, free-list, host scheduling, native control and 32 reopens passed. The worker run freed
17,173 pool allocations, balanced all twelve stores before cleanup and released 2,954 texture wrappers
without retirement. A separate isolated world run with ASan on the reader's seven C units passed;
leak detection was off for that run. This is not a whole-game sanitizer result.

ARM64 built. Default QEMU 22/23: unchanged `win32_handles` test, 76,612 KB mapped vs 65,536 KB.
A separate run with `MALLOC_ARENA_MAX=1` on the emulator and `-U MALLOC_ARENA_MAX` for the guest
passed 23/23. Neither test thresholds nor launcher defaults changed. No handheld, Windows or macOS
checks, packaging or deployment.

**Next** — Validate mesh rebuilding in `RpGeometryUnlock`, transforms and hierarchy synchronization,
streaming, vehicle and clothing reloads before retiring the corresponding PC services. Continue to
track direct field access, plugin payloads, world ownership and RWMBR independently of the symbol count.
