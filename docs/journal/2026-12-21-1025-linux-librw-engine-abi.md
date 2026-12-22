# 2026-12-21: Game-facing RenderWare ABI in the Linux CPU reader

**Done** — Integrated the engine candidates under the existing registry option, including
matrix and vector operations using upstream librw, frame synchronization, mesh unlock,
geometry and clump input, typed device and plugin services, animation and HAnim,
images, textures and streams. The reader owns the game-layout engine slot and its
lifecycle. It binds module descriptions before the first game call, uses a separate
bootstrap record and unwinds attached plugins on start failure. PC plugin callbacks
still receive PC-layout data. The GL3 and Vulkan librw copies remain in separate scopes.
No player-visible change intended; visual equivalence is not established.

**Learned** — Core providers for direct game references fell from 169 to zero without
removing any of the 219 names (208 reader, 11 platform). The linked reader gained 327
RenderWare ABI definitions. The registry test used to define its own engine slot;
ASan detected a duplicate after the ownership change. It now installs its fake globals
in the real slot. The reader link rejects unresolved symbols. The asset comparison
covered 14,865 archive models and 56,758 plugin record values and spans.

**Checked** — Linux CTest 26/26, registry disabled 22/22, librw disabled 7/7. The ABI
checks include engine startup failures, teardown, mesh rollback, dirty-tree transforms,
short reads, keyframe offsets, bitmap round trips, PNG headers and Im3D open failure.
Four isolated ABI/registry tests passed with ASan and UBSan. The partly ASan-instrumented
world, GPU, allocator modes, host, native and 32-reopen handoff checks passed. AArch64
built and matched the provider checks. QEMU passed 24/24 with MALLOC_ARENA_MAX=1 only
on the emulator, removed from its guest; default 23/24 still fails win32_handles with
an unchanged test executable. No on-device or other OS validation.

**Next** — A direct-import count is not an engine replacement. The renderer still
imports 25 PC names and the platform still imports _rxPipelineDestroy (also in that
set). The executable still links the RWMBR device, Rx pipelines, resource management,
material and light readers, image resampling/quantization, plugin hooks and legacy
module allocation. Replace those services and audit callback, inline and layout
dependencies separately before excluding the PC units. Retain VK-10.
