# 2026-12-21: VK-09 shader bindings and uniform uploads

**Done** — Full graphics now passes PC constant names in ID order to the Vulkan fork. Resolve
vector and matrix widths, signed offsets, bone capacity and padded std140 size directly from the
translated layout. The game no longer reconstructs field strings on this path. Check the device
range before allocating the CPU block. The fork owns uniform slice alignment, copying and reuse;
the host still owns the shader, CPU block, dirty bit and texture state. No visible change: same
shader sources, data layout and binding numbers. Keep the executable and three DSOs together.

**Learned** — A synchronous readback submits and resumes without resetting the ring. A clean
block must remain valid across that split but be copied again on the next frame, even without
another constant update. The GPU test also checks that a dirty upload preserves earlier draw data.

**Checks** — Integrated CTest 22/22; disabled 7/7 with identical executable to the pre-change
build. AArch64 QEMU 20 selected tests and the packaged offscreen GLES menu passed. Both CPU
architectures matched 2,288 flags and four effects; SPIRV-Tools validated 2,860 distinct stages.
The translation differential passed ASan, LSan and UBSan. RTX 3060 pixel/ring tests, world runs
with worker, host scheduling and native control, and a separate 32-reopen handoff probe passed.
The worker run released all 4,705 buffers and 3,030 images after 815 presents. All six object
stores balanced. Each package verified 15 files and 410 linked data files. Warm launch: 196 disk
hits and no recompiles. Five menu samples matched VK-08 byte for byte, but all five show the same
static frame. They do not demonstrate in-game visual parity.

**Open** — GPU LSan still fails: 549 bytes in 12 allocations. The fresh minimal Vulkan open/close,
VK-09 and previous VK-08 logs match by size, count and offsets into NVIDIA glcore/glsi 620.85.02.
No suppressions. Evidence: `logs/bind.7OuhdZ/` in the VM project root. No device Vulkan, validation
layer, manual visual, long play, save-flow or other-platform sign-off. Next: transfer batching and
attachment selection; see `docs/linux-librw-coverage.md` for remaining host policy.
