# 2026-12-22: Linux M3 — the game's objects are librw's

**Done**: in the registry-on build the game's frames, clumps, geometries, textures, animations, skins and effects are
`rw::` objects. The C reader that kept PC RenderWare structures next to librw's is gone; its replacement is
`port/linux/native/`, 2,700 lines of thin calls. The hooks it had in `src/RenderWare/` are out again. Drawing goes through
librw's pipelines into the same Vulkan producer. `linux-librw` and `resa-vk` still hold the build before this.

The fork got what the game needs and librw lacked: all of HAnim's matrix modes, time wrapping, cloned UV animations with their
own matrices, an effect's default blend, and skin weights sorted by size.

**Checked**: unit tests on x86-64 and on AArch64 under QEMU, the new `librw_native` test (nothing left at its end), full runs
with and without the worker, with 4x MSAA, with the handoff probe, under the validation layer (no messages) and under ASan
(the game's own grass models only). The fixed frames are identical; opening frames match the earlier build's to 0.06 of
255 on average once taken at the same moment. Registry-off and reader-off builds still build, pass and run.

**Open**: the rare crash while skipping the opening (`CEntity::Remove()` on a destroyed entity) was not seen in these runs
and isn't explained yet.
