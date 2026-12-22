# 2026-12-21: CPU-engine storage for live frames, atomics and clumps

**Done** — Opt in with scene import and `GTASA_LIBRW_OBJECTS=1`. Allocate the PC registry's final
payload size with the CPU engine allocator; track live allocations in librw lists. The heap-backed
frame clone unwinds only completed child plugins on failure and restores the source root links.
Close clumps before remaining atomics and never retain the next link across host cleanup. Static
caller-owned frames remain outside the stores. No intended visual change.

**Learned** — This replaces the three PC free lists, not the PC object ABI or stream callbacks.
The CPU reader's global allocation-location helper is not thread-local. Use the engine's selected
memory functions directly, with one lock per store. Open and close require quiescent callers.

**Checks** — Linux x86-64 CTest 20/20 integrated, 7/7 disabled, identical disabled binary.
ASan/LSan/UBSan passed including allocation failure, release from two threads, nested cleanup and
reopening. One isolated RTX 3060 world run closed with no pending objects: 14,655 frames, 4,656
atomics and 1,473 clumps released. No long-session or other platform sign-off.

**Next** — Geometry has variable-size attributes and separate morph arrays. Migrate both without
mixing their allocators; keep shared material and geometry references alive through clone teardown.
