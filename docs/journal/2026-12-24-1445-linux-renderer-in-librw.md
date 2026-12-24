# 2026-12-24: the renderer's host code moved to librw-vulkan

The user's plan: one renderer for the GTA ports (re3, reVC, reSA), in librw-vulkan.

**Done.**
- `port/linux/renderer/vulkan/` (device and window, the swap, textures, pipelines and their list, the render thread, about
  2,600 lines) is librw-vulkan's `vkrenderer.h` and `src/vulkan/hosted/`. What's left here is `renderer/host.cpp`, the table
  that gives it the window, the settings, the cache folder and the screenshots, and `renderer/pipeline_defaults.h`, reSA's
  first list of pipelines. The recorded list's format is the same, so players keep theirs.
- Below it, memory, frames in flight, uploads, the swapchain, the background pipeline thread and the pipeline cache's file
  are shared with the backend re3 and reVC use (`vkcore`, `vkwarm`).
- The build gives all of librw's Vulkan units the system's Vulkan headers first. `vkframe.cpp` had the bundled ones, without
  `VK_EXT_present_timing`, while the game's side had it: by the code, Frame Pacing below the refresh rate would have
  stopped the game on a driver with that extension.

Needs librw-vulkan of today or later.

**Checked** on x86-64: the five opening frames are the same pictures as before, ctest 20/20, both GPU tests, play under the
validation layer without an error, 11 settings and failures (no device, a missing cache folder, ...) against the build
before: the same but for one message's wording. Frame times side by side: the same. The user played it on the R36S.

**Not checked:** the timed presents, since no driver here has the extension.
