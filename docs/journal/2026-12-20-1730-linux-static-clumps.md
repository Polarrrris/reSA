# 2026-12-20: Static PC clumps through the CPU librw reader

**Done** — Opt in with `GTASA_LIBRW_SCENE=1` in the Linux librw build. For memory-backed
`CFileLoader::LoadAtomicFile`, project the single-root, single-geometry, single-atomic PC STRUCTs
into a bounded RW_NULL stream. `rw::Clump::streamRead` connects the frame, geometry and atomic.
The PC reader borrows the decoded attributes, triangles, sphere and atomic flags and skips those
payloads in its original stream. It still owns frame names, materials, plugin callbacks, rights,
resource lifetimes and rendering. Unsupported layouts use the PC route before any cursor advance.
No visible change intended: this replaces model decoding, not the shader or the draw path.

**Learned** — Some stock DFFs have a UV animation dictionary before the clump. Untextured models
can have zero UV sets, while some interiors use three. Keep the CPU engine locked for reads and
teardown, but not while calling game material code that can re-enter the texture reader.

**Checks** — `port/linux/tests/librw_scene.py` compared all supported static clumps against PC
bytes: 12,124 in gta3.img and 1,751 in gta_int.img, with 840 and 150 routed to the PC reader.
Malformed data, callback failure and recovery passed. Linux x86_64 live/off CTest 7/7 each;
the off executable matched its pre-change SHA256. UI, world textures and GL3 checks passed.
RTX 3060 isolated `librw_vk.sh` runs with modes `1 1`, `1 0` and `0 0` reached state 9,
captured nonblank frames and shut down. The new path logged at least 512 clump imports.

**Next** — Multi-atomic hierarchies, split loads and skinning are outside this path. No long-session,
other-platform or physical display validation yet.
