# 2026-12-20: Borrowed Vulkan frames, translation and materials

**Done** — The opt-in graphics path now uses the Vulkan fork for ES translation, glslang compilation,
material conversion, VMA resources, per-slot rings, command buffers, submission, fence retirement,
dynamic states, target transitions, blits, resolves and presentation draws. PC still supplies the
render queue, Vulkan instance/device and swapchain, descriptor layouts, timing and disk cache.
No visible change intended. The compiler cache is separated from the native shaderc path.

**Learned** — A synchronous partial submission must keep ring offsets and uniform slices. Between
submissions, retire resources on the last submitted slot, not the next free slot. The explicit
librw_gpu_test checks both conditions and reads back a clipped clear from a swizzled target.

**Checks** — Linux x86-64 CTest 11/11 integrated and 7/7 disabled. Disabled binary byte-identical.
Matched 2288 flag combinations and four effects, validated 2860 stages with SPIRV-Tools, and
compared 65536 BC blocks and 196608 packed colours. Four isolated RTX 3060 runs covered staging,
direct writes, 8/16-bit targets, FXAA, MSAA and window/back-buffer capture with balanced image and
buffer counts. Five fixed menu samples matched the disabled build but were the same static image.
Ten pre-change controls did not reproduce exit 139. A separate diagnostic run reported native
RenderWare misalignment; no causal link established. No visual or cross-platform sign-off.

**Next** — Verify swapchain and final device ownership separately, keeping native controls intact.
