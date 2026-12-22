# 2026-12-20: Linux librw asset and draw check

**Done.** On Linux x86-64, configure `port/linux` with `-DGTASA_PORT_ARCH=x86_64` and
`-DGTASA_LIBRW_DIR=/absolute/path/to/librw` (tested with aap/librw 18532c2). Run `gta_sa --data <PC folder>
--librw-check`. This diagnostic runs after the data directory is selected but before RWMBR or mods start. It draws
loadsc0 from LOADSCS.txd, then the DFF/TXD pair for LAe2.ide object 17697 directly from the user's IMG v2 file.
It reads back both frames to reject flat results, not to assert pixel parity. No assets are included or changed.

**Learned.** With SDL offscreen and Mesa llvmpipe, the model had 840 vertices, 531 triangles and 11/11 textured
materials. `bash port/linux/tests/librw_check.sh <exe> <PC folder>` in a disposable sandbox with input hidden also
checked a missing dictionary and truncated archive. All seven upstream CTests passed with the option on and off.
Normal startup with the bridge linked reached game state 9 on RWMBR GLES and shut down on a timed SDL quit.

**Decided.** Keep librw, its SDL/GL context and loader private to a shared library exporting only PortLibrwCheck.
No change to normal gameplay rendering. Leaving GTASA_LIBRW_DIR empty omits the library and the diagnostic.

**Next.** Map the live camera, raster ownership and Im2D states at the renderer boundary. Do not initialise a
second SDL window on the game's render thread. The diagnostic is not an in-game renderer or a Vulkan test.
