# 2026-12-21: Reader world defaults and device plugins

**Done** — The CPU reader registers the device raster extension, light data
and geometry/sector usage flags. The renderer supplies its raster size, driver
functions and terminal definitions before engine init. The sector registry and
mesh traversal live in the reader. The registry-enabled Linux link excludes
`wrldpipe.c`, `bapipew.c`, `basector.c` and `d3d9usage.c`. The unused geometry
sorting and D3D9 lost-device helpers are not part of the new ABI. Registry-off
builds keep their original providers. No visible change intended.

**Learned** — Publishing the atomic default before opening lights let the old
failure path leave a destroyed pipe in the globals. Publish only after both
nodes succeed. Clear defaults before termination, preserve borrowed overrides
and unwind the first node if the second fails. Emulator lights share the
all-in-one node lifetime. Cloned lights copy parameters, not slots; the free
stack grows before assigning indices. Destroy lights before registry teardown.

**Checked** — CTest 26/26, registry off 22/22, librw off 7/7 and AArch64
isolated host-arena QEMU 24/24. Four ASan/UBSan ABI suites, failure injection
for both shared node allocations with emulator calls stubbed, Vulkan GPU,
world, freelist, host, native, 32-reopen handoff and a partly ASan-instrumented
world passed. The latter excludes leak detection. Checked 14,865 models,
56,758 records, 2,500 resamples and 220 palette cases. No hardware deployment,
other OS checks or visual equivalence claim.

**Next** — Direct game/renderer/platform references to PC core stay 0/0/0.
PC link inputs fell from 55 to 51 and reverse core-to-renderer C names from
21 to 14 (MatFX and skin). The 64 RWMBR inputs remain. These counts omit
indirect calls: device system and state handlers, node init/body/term and
host world services are still required. Raster layout is backend-specific;
sector and light payloads still use the game ABI. Keep VK-10.
