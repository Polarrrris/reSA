# 2026-12-22: Linux M2 — a Vulkan host of our own; nothing of RWMBR in the registry-on link

**Done**: `renderer/vulkan/` replaces the render queue and its Vulkan backend: the stream's producer end, the device, frames
and swap, textures and targets, pipelines, the disk caches and the draws. There is one path. With no render thread the
same commands run on the caller. The second command queue, the GLSL builder and translator, the runtime shader
compiler for the host, the precompiled SPIR-V table and the buffer objects are gone from this build. The swap's passes
(gamma, FXAA, Smooth Gradients) are embedded in the fork. Stream interface V6 has only self-contained draws, stored geometry,
state, textures and targets.

`glue/renderer_settings.cpp` holds what both renderers share: pacing, gamma, antialiasing, screenshots. RWMBR is back to
upstream's text (31319d3) but for three fixes: light guards, the spot direction's fourth component and releasing the
swapchain before the window. It draws the registry-off and reader-off builds, which no longer use the fork.

**Checked**: live 29/29, registry-off 16/16, reader-off 9/9 (the fork's tests left the registry-off list), 18 units on AArch64
under QEMU, both GPU tests. Worker, no-worker with 4x MSAA, and 32 reopens with the clip probe pass. The validation layer with
synchronization checks reports nothing with one sample, or with 4x MSAA and FXAA. ASan and UBSan report nothing in the
new code. The five opening frames are identical to the build before.

**Not checked**: long play, minimising and resizing by hand, HDR or VRR displays, physical ARM.

**Open**: the crash while skipping the opening came back once, in the handoff probe; 54 aimed runs afterwards were clean, so
it is about one in fifty. It is again a call of `CEntity::Remove()` on a destroyed entity, in the game's code. Marking freed pool
slots for ASan showed other uses of destroyed objects (`CCover::Update`, `CCarCtrl::RemoveDistantCars`,
`CEntity::ResolveReferences`, `CWorld::ShutDown`), none of which calls `Remove()`. The crash report now names the caller of a
stale call, so the next one will tell.

**Next**: M3, native librw objects and one librw copy.
