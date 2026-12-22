# 2026-12-21: Reader texture lifetime and native dictionary streams

**Done** — Registry-on links neither `batextur.c` nor `bantexgl.cpp`. The reader owns
texture and dictionary allocation, plugin lifetime, callback state, default image/mip
services and TXD streams. `LibrwBindTextures` and `LibrwBindTxd` are gone. The full
and split game paths use the reader native entry instead of a device standard slot.
Rebuild the executable and CPU DSO together. VK-10 remains the comparison build.

**Learned** — A dictionary transfers, not duplicates, a reference. On rollback detach
its textures before dropping them; retained textures may survive until the final material
release. Stop drains dictionaries before standalone textures. The previous backend's
`CreateTextureData` returned a zeroed descriptor. Emit a D3D9 record only for complete,
retained, single-level 32-bit BGRX/BGRA data. Reject unsupported saves before opening
the destination. Native payload and plugin readers must not see each other's bytes.

**Checked** — Registry on/off and reader off: 26/26, 22/22, 7/7. AArch64 host-arena:
24/24. Four leak-checked ASan/UBSan suites; three storage modes, restart, failing default
dictionary, material lifetime, manual/auto mip rollback, cached reference, two-texture
TXD round trip, every truncated prefix and plugin failures. Supplemental sanitizer fixtures
used the extracted game load/save code with timing/effect stubs and synthetic 16-bit mobile
records. Partially ASan-instrumented world (no leak check), GPU, native and host controls,
both world allocation modes, 32-reopen probe, scene and rig passed. The live store had
2,993 texture and 250 dictionary allocations, matching frees and zero pending. No visual,
long-play, physical ARM, full format coverage or deployment claim.

**Native import follow-up** — Registry-on now links 13 PC and 59 RWMBR inputs.
`PortImportNative`, `d3dToRQ` and the D3D9/D3D8/Xbox renderer readers are absent from
live, reopen-probe and AArch64 executables. `native_import.cpp` adapts RW_NULL UI and
world mips. `native_texture.c` validates compatibility payloads and owns the raster,
retained base and rollback. The queue receives only an opaque handle and a borrowed
level. Rebuild both halves together: the device callback layout changed.

**Rechecked** — Same CTest and AArch64 host-arena totals, four leak-checked sanitizer
suites, mobile and game fixtures, UI/world byte comparisons, scene, rig, GPU, both
allocation modes, host/native controls, 32 reopens and partial ASan world (leaks off).
The live store freed all 2,989 textures and 252 dictionaries with zero pending. Synthetic
records exercised failed uploads at each level, missing extensions, DXT5, BGRA mips,
D3D8 565/luminance and Xbox DXT selection. The HUD test failed its second upload and
released the first. Supplemental ASan/UBSan runs fed 31,531 native STRUCTs from
`gta3.img`, `gta_int.img` and `player.img` through the game ABI with a mock GPU. World
mode matched 85,983 compressed levels and 1,261 raw bases. The strict path accepted
26,809 records and rejected all 4,722 with omitted sub-block mips, as before.

**Remaining** — No real D3D8/Xbox archive, visual, long-play or physical ARM validation.
Compressed, GPU-only and mip-chain writeback still require their own source data.
See `docs/linux-librw-coverage.md`.

## M1: Core registration, material references and lights

Registry-on no longer builds `badevice.c`, `balight.c`, `bamateri.c` or `bamatlst.c`.
The reader owns the module order and pool lifetimes. Material serialization initializes
unused fields, writes one chunk per distinct pointer and refers back to the nearest alias.
The list allocator is no longer supplied by the geometry host. Direct allocations need
explicit tracking because a free-list walk would miss lights on shutdown.

Live, reopen-probe and AArch64 link inputs: 13 to 9 PC, still 59 RWMBR. Verified 22
moved definitions and one new game binder, no reverse imports or copy relocations.
Registry on/off and reader off passed 26/26, 22/22, 7/7; AArch64 host-arena 24/24.
Four ASan/UBSan suites, texture fixtures, scene/rig/UI/world comparisons, GPU, both
allocation modes, host/native controls, 32 reopens and partial ASan world passed.
The live store freed 5,218 materials and 73 lights with zero pending. No visual,
long-play, physical ARM or deployment claim. World, clump, geometry, mesh, skin
and MatFX still have PC inputs.
