# 2026-12-20: Vulkan world draws and static geometry uploads

**Done** — With GTASA_LIBRW_VK=1 and GTASA_LIBRW_GRAPHICS=1, the borrowed Vulkan
world caches shader stages, program pairs and pipelines, builds vertex bindings and push
descriptors, and records draws. Static vertex and index buffers now use that world for creation,
binding, direct writes or staged copies. The PC host provides the pool and ring allocations,
upload barrier and frame-fence retirement. It still translates the shader source. Module and
pipeline ownership ends only after worker join and device idle, not at a renderer reopen.

**Learned** — The previous integration moved module lookup after key generation and changed
native pipeline lookup from map membership to a handle test. A cached failure would be retried.
Restoring the ordering and membership check made the disabled executable, symbol file and
Vulkan objects byte-identical to the pre-world build. The recording test also exposed an
unreleased candidate on key rejection. With a valid world the rejected new handle is now
destroyed immediately; the winning pipeline remains live until shutdown.

**Checks** — Linux x86-64 Release CTest 9/9 integrated (including Im2D and world command
sinks), 7/7 disabled. The world test passed under ASan/UBSan with leak detection. In isolated
RTX 3060 runs the staged path copied 4,646 static buffers and the direct path wrote 4,484
with zero staged copies. Each captured a nonblank 1280x800 frame and shut down. The two
opening sequences are not deterministic; counts are coverage, not performance or visual parity.
Two retries with textures and Im2D on, scene and world graphics off did not reproduce the
historical exit 139. No visible change intended. No Vulkan validation layer, physical display,
long session or cross-platform verification.

**Next** — Compare generated shader stages and uniform layouts against the PC translator before
changing their ownership. Keep the host submission and retirement boundary until independently tested.
