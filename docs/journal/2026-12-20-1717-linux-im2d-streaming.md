# 2026-12-20: Borrowed Vulkan Im2D and streamed PC textures

**Done** — GTASA_LIBRW_VK uses explicit Im2D queue modes. The game snapshots the PC vertices and
indices, not a pointer to game memory. On the render thread librw validates, converts into a single
frame allocation and records sparse vertex bindings, optional indices, and a draw. The host selects
the shader, projection, descriptors and render target. Non-Im2D geometry keeps its own path.
GTASA_LIBRW_WORLD=1 reads supported memory-streamed D3D9 STRUCT chunks with the CPU librw engine,
including mip levels, and transfers them to RWMBR rasters. The outer loader owns extensions, filter
promotion, and the streaming cursor. The game's original route stays available for other formats.

**Learned** — Zero-byte tail levels are present in stock DXT1 chains. Use a prefix of the last populated
level, matching the native reader's scratch buffer. Keep the D3D9 order for CPU locks and swap R/B for
32-bit GPU uploads only. A malformed or failed texture must not leave a partially published raster.

**Checks** — Linux x86_64 CTest live/off 7/7 each, GL3 and UI regressions, recording sink for all five
Im2D topologies, and RTX 3060 Xvfb runs of the new and control paths through state 9 and shutdown.
The PC archive check compared 26,004 textures / 74,498 levels, including 6,078 multi-level textures.
Five samples of a static menu matched VK-02 byte-for-byte. The play capture exercised single-level,
multi-level and BGRA imports. See reSA-VK-03/world-comparison.png; world captures are not frame locked.

**Next** — Check real hardware visuals and long streaming sessions. The game still owns scene data,
shader selection, GPU resources and presentation. No controller changes.
