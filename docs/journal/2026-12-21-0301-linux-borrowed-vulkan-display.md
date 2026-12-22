# 2026-12-21: Borrowed Vulkan display and final shutdown

**Done** — `vk-full` turns on UI, Vulkan draws, world textures, scene, rig and graphics together.
The fork owns the push descriptor and pipeline layouts, swapchain, views, per-image present
semaphores, acquire and present. The host forwards present timing and IDs. Only final window
shutdown after worker and queue completion releases the borrowed path's device and instance;
RenderWare close/reopen still keeps them. No visible change intended.

**Learned** — A failed replacement also retires oldSwapchain. Drop those handles even on failure.
Acquire semaphores belong to frame slots; only reuse a present semaphore for the same image.

**Checks** — Linux x86-64 CTest 11/11 integrated, 7/7 disabled, disabled binary byte-identical.
Sandboxed RTX 3060: explicit GPU tests and four full world runs passed with balanced buffers
and images. The launcher reached the menu in all four Vulkan modes. Resizing vk-full produced
five swapchains and one final release. Five fixed samples matched the same static native menu.
Mock WSI covered partial creation failures, incomplete enumeration and out-of-date handling.
No validation-layer, other platform or gameplay visual sign-off.

**Next** — Not a standalone renderer. The live target still links 65 RWMBR object inputs including
native alternatives, not 65 proven runtime dependencies. Trace the RenderQueue commands and
texture upload bridge before changing them. The PC driver, custom pipes, shader builder, surface,
device selection, pacing and disk cache still participate.
