# 2026-12-22: Linux M2 — all 3D drawing on the Vulkan fork, `gl2toes2` out of the link

**Decided (user)**: no sign-off per draw type. World models, skins, vehicle and building effects and Im3D moved in one
batch, then `rq` follows. The user plays the result at the end.

**Done**: every 3D draw is one self-contained stream record: flags, a vertex layout and the rows of a plain uniform block
that changed since the draw before. The fork has one vertex and one fragment source; a variant is a specialization constant.
`renderer/` has new small units for draw state, render states, nodes, lights, skins, effects and the game's own
pipelines. The registry-on link has no `gl2toes2`, driver, world, plugin or skin object left: 16 RWMBR inputs, all in `rq`
(43 before), and no emulator symbol outside it (58 from 12 objects before). Stream interface V5. The game's scripted opening
queued about 6.1 million commands before and 2.6 to 3.2 million now; the bytes per draw are the same.

**Changed on purpose**: a locked geometry always gets whole new vertices (the old default reinstance wrote only the
locked parts into fresh memory). Sector prelit colours are four bytes, not four floats. Skins with more than 128 bones are
refused; the CPU blend path served GPUs without room for the palette, which Vulkan 1.3 devices all have. Lights that never
shaded anything (point, spot) are no longer sent; they still switch lighting on.

**Checked**: live and probe 30/30, registry-off 24/24, reader-off 9/9. 234 pairs of old and new shaders with random
vertices, matrices, palettes, lights and stage 1 operations differ in no pixel by more than 2/255 (RTX 3060). 18 units passed on
AArch64 under QEMU. Worker, no-worker with 4x MSAA, 32 reopens with the clip probe, and registry-off Vulkan passed.
The Khronos validation layer (1.4.370, unpacked in `logs/`, synchronization checks on) reported nothing through the
opening. Three ASan and UBSan runs of the whole game reported nothing in the new code; the findings are the game's own misaligned objects.
Side by side, twelve pictures of the opening, Grove Street and the bicycle look the same as the build before.

**Not checked**: long play, bump and dual maps in a real scene (unit tests only), physical ARM.

**Open**: the crash while skipping the opening (previous entry) did not return in this batch's runs, too few to say more.

**Next**: the Vulkan backend and the stream host leave RWMBR; the queue and the old stream commands go.
