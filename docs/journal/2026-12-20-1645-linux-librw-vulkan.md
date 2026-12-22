# 2026-12-20: Shared Vulkan drawing and Deck defaults

**Done** — The optional GTASA_RWVK_DIR fork exports a small borrowed Vulkan API, built separately from
GTASA_LIBRW_DIR. GTASA_LIBRW_VK=1 with the Vulkan backend converts PC vertices to librw Im2D, builds
pipelines for the host's shader modules and dynamic rendering, binds sparse vertex streams and records
indexed and non-indexed draws into RWMBR's active command buffer. Quads keep RWMBR's special handling.
No second SDL window, device, command queue or present. This is a hybrid, not a world/asset pipeline rewrite.

**Learned** — On Xvfb/NVIDIA, normal game shutdown aborted inside XCB via NVIDIA after the pool shutdown.
The same run exits cleanly with swapchain views, swapchain and surface released before SDL destroys the window.
Input glyphs switch with input events independently of ControlMethod. The portable launcher seeds a fresh
Deck profile with HudAspect=1 and ControlMethod=1 and never edits a previous profile.

**Checks** — Linux x86_64 live/off CTest 7/7 each, GL3 check, UI mip and malformed input tests, and both modes
of port/linux/tests/librw_vk.sh under the isolated Xvfb/RTX 3060 harness. Both reached state 9, captured
1280x800 world frames and exited normally. The health bar moved 107 pixels to the right at the same size.
Local comparison artifact: reSA-VK-02/HUD-comparison.png. No external publishing.

**Next** — Physical Deck controller and visuals, longer gameplay, device/swapchain stress and validation layers.
