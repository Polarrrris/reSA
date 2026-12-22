# 2026-12-22: Linux M2 — device, view and clear callbacks

**Done**: `renderer/device.cpp` replaces `baintogl.cpp` in the registry-on link: 51 RWMBR inputs (50 distinct),
no PC RenderWare objects. Views, the restored viewport's projection and camera clears no longer go through the
emulator's matrix mode, clear color or stencil toggles. `baintogl.cpp` is back to one path, for the off builds.
No reader or Vulkan DSO interface change.

**Checked**: live and probe 32/32 each, reader-off 9/9, registry-off 24/24. Both off executables are byte-identical
to builds made just before the change. The new `librw_device` test compares the matrices with the old emulator call
sequence and passed under ASan/UBSan. 27 AArch64 tests passed in QEMU. Vulkan worker, host and native runs, the
32-reopen handoff and the clipped clear probe passed. Software GLES reached state 7. The five opening samples match
the previous batch, but all five are the same static image. Not checked: gameplay visuals, long play, physical ARM.

**Learned**: the link count overstates progress. Units that left the RWMBR folder still call it. Outside
`gl2toes2` and `rq`, 14 objects use 66 `gl2toes2` symbols (`device.cpp` 6, `screen.cpp` 12, `raster_backend.cpp` 13).
Those two folders are 16,702 lines and leave the link only when that number reaches zero.

**Next**: `barstate.cpp` is the last substantive driver unit. Decide first whether to keep replacing units one by one
or to move each draw type to one interface over `rwvk`.
