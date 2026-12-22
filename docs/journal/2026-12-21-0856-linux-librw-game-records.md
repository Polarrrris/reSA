# 2026-12-21: CPU game records and host plugin ownership

**Done** — The integrated Linux build now uses a CPU decoder for both car material records,
night colours, breakable arrays, 2D effect entries and collision envelopes. The host copies any
retained data. Breakable texture pointers precede the wire arrays for native alignment. Effects
keep the four-byte count immediately before aligned entries. The collision adapter captures its
model owner before reading, and uses a private aligned copy instead of the shared scratch pad.
The renderer, game attribute logic and PC object layout have not been replaced.

**Learned** — The early lifecycle test runs before car pools exist. A later probe wrote and read a
material with non-default scales and a specular texture. The original Linux clone changed the
shared environment default (the new assertion failed after the existing 128 clone cases passed).
It copied a pointer-sized prefix into the destination slot's current target. The adapter now copies
the full value to independent storage. MatFX lends the environment texture; specular slots own a
reference and release it even if their pool cannot accept the read. Tests check the default,
independent edits, pool counts and both destruction orders. No intended visual change; no visual
parity claim.

**Checks** — Integrated CTest 23/23, disabled 7/7, isolated ASan/UBSan registry and decoder tests,
14,865 rig comparisons, GPU tests, worker world, host scheduling, native control and the separate
32-reopen probe passed. The three scene runs required the new live car and geometry marker. The
worker world released 17,031 pool allocations, discarded none, balanced all twelve stores and
released 2,941 textures without retirement. Independent wire-field and span comparisons matched
56,758 records across two archives, including 18,795 individual effects. Collision samples covered
212 COL3 and two untagged legacy records; COLL and COL2 had synthetic decoder tests only.

ARM64 rebuilt with the existing AArch64 sysroot. QEMU passed 20/21, including the decoder;
`win32_handles` reported 76,572 KB mapped after 64 thread exits against a 65,536 KB threshold.
Its binary hash was unchanged. No handheld, Windows or macOS validation. No package changes.

**Next** — Keep PC registration and ownership distinct from wire decoding. The game still imports
208 core names. Reduce the remaining host materialization calls, then check real streaming,
vehicle damage and effect reloads before retiring the associated ABI paths. See the coverage table.
