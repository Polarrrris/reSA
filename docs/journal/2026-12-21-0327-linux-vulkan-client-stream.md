# 2026-12-21: Out-of-line Vulkan client streams

**Done** — The opt-in graphics path snapshots client vertices and indices in a 4 MiB librw
stream. The existing queue carries a 12-byte command (opcode, tagged offset, epoch), not a game
pointer. Keep the original ordering, draw-time GPU ring copy and native controls. No visible
change intended. Zero lengths, synchronous teardown and layouts with internal word padding keep
the inline path.

**Learned** — Finish does not copy live bindings. Recycle only after Flush has completed both
SetSafe calls and the worker reset. Handling contiguous data alone left 341,785,428 inline bytes
in one run. Gather the immediate-mode arrays at their original offsets as one snapshot too.

**Checks** — Linux x86-64 CTest 12/12 integrated, 7/7 disabled, disabled binary byte-identical.
Stream-only ASan/UBSan and TSan passed. Four isolated RTX 3060 world runs consumed 8,719,679
references in total. A separate instrumented full run sent all 2,213,310 client commands by
reference; the runtime control sent none. A 128 KiB stress build completed 23,972 stream resets.
Four Vulkan launcher modes reached the menu. Five static menu samples matched the native build.
These are transfer and lifetime checks, not proof of gameplay visual equivalence or speedup.

**Next** — The host still owns queue dispatch. Preserve binding lifetime and order when moving
vertex descriptions and draw dispatch. Do not infer record sizes from the legacy size table.
