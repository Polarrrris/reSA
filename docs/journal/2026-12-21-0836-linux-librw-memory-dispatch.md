# 2026-12-21: CPU clump assembly and memory plugin dispatch

**Done** — Since VK-10 the CPU allocator has expanded to twelve PC-compatible object classes.
The game now releases the remaining effect blueprints, moon mask, grass, vehicle dirt and missing
asset notification resources through normal teardown. TXD parents use shared lifecycle rules;
the integrated Vulkan build keeps per-texture anisotropy. The fork derives sampler and material
state and plans presentation for the borrowed GPU. Supported CPU imports assemble a clump graph
without a second PC clump read. No visible change intended.

**Decided** — Keep the original stream pointer and temporarily bound its memory span rather than
copying a substream: nested scene callbacks match both pointer and cursor. The CPU reader walks
memory chunks, validates six game record envelopes and requires exact consumption. Skip uses the
same bounds without callbacks. Host code still owns payload interpretation, object ABI, outer
extension lookup, non-memory I/O and writes. These changes require the matching executable and
DSOs. No package change.

**Checks** — Linux x86-64 CTest 23/23 integrated and 7/7 disabled. Registry tests include nested
failure, limit restoration, unaligned input, unknown chunks, skip, bad indices and record sizes.
Both archive rig comparisons passed (12,964 + 1,901 clumps). A separate VM probe fed 108,207
geometry, material and clump extension spans through the built DSO with consuming test callbacks;
56,758 records across all six validated IDs, no rejections. This tests framing, not gameplay.

RTX 3060 GPU tests, isolated worker world, host scheduling, native control and 32 synchronous
reopens passed. Worker world: 17,119 pool allocations freed, zero discarded, all twelve stores
at zero pending, 2,958 textures released without retirement. ARM64 cross-build passed. QEMU
20/21, including registry; `win32_handles` exceeded its mapped-memory threshold after 64 thread
exits on two runs. Its executable hash did not change across the rebuild. No target-device or
Windows/macOS test, no claim of visual parity.

**Next** — Separate payload decoding and ownership from the remaining host callbacks. Track the
actual PC and RWMBR calls in `docs/linux-librw-coverage.md`; passing world tests is not parity.
