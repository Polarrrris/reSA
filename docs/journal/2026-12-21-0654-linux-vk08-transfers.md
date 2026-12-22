# 2026-12-21: VK-08 stage compilation, transfers and display submission

**Done** — The Vulkan fork now selects cached or compiled stages for both program pairs and
standalone post stages. The host provides cache file I/O, not a GPU compilation callback.
Stage mips from the real level extent with padding only for decoded block storage. Initialize
target images and clip camera blits in the fork. Keep the acquired view and its ready semaphore
together through frame submission. Synchronous pixel reads now use the fork's frame split,
including the transfer-to-host dependency and 16-bit conversion. Normal Linux builds only;
no diagnostic renderer interposition in either test package. No visible change intended.

**Learned** — A clear of 0.5 produced raw UNORM16 32767 on the test device. Its converted byte
is 127, not 128. The exact pixel check now uses one and two thirds, away from this rounding tie.
The GPU LeakSanitizer run is NOT clean: 549 bytes in 12 allocations. A minimal instance/device
open-close without librw, the previous GPU test and the new instrumented GPU test all report
identical allocation sizes and call sites in NVIDIA glcore/glsi 620.85.02. No suppression added.
The CPU-only clipping and mip differential probe passed ASan, LSan and UBSan (250,000 rectangles,
23,199 mip plans and invalid lengths). Keep the two results separate.

**Checks** — CTest 22/22 integrated, 7/7 disabled, 20 selected AArch64 QEMU tests. The sandboxed
RTX 3060 GPU test exercised retry, stage sharing, bad regions, 8/16-bit pixels and retirement.
Cold/warm launches compiled 195/0 stages with 1/196 disk hits. Five fixed menu samples matched
VK-07 byte for byte; these are not a gameplay comparison. Worker, host, native, window capture,
handoff, four mode changes and virtual pad reconnect passed. Ten 30-second input cycles reported
9,704 presents, 5,881 buffers and 3,513 images all freed. Both packages verified their manifests
and 410 linked data files. ARM64 offscreen GLES passed the launcher menu and a separate world
run (state 9, two nonblank captures, six object stores balanced). No ARM Vulkan ICD in QEMU.

**Next** — See `docs/linux-librw-coverage.md` for the remaining PC adapters and ownership gates.
No real-device, visual, validation-layer, cross-platform or full story/save-flow sign-off.
