# 2026-12-21: Linux M2 — DXT fallback and VK-11

**Reproduced** — A direct 5x5 DXT5 conversion wrote outside both the 16-bit
and 32-bit scratch images under ASan. The legacy scratch allocation used a
minimum of four pixels, not the next multiple of four. The queue also counted
25 bytes instead of 64. The registry-on reader had explicitly rejected this
shape. This was a decoder fixture, not an observed crash during gameplay.

**Changed** — The reader and queue now agree on whole input blocks. A new
CPU reader service checks both spans, interpolates in the original precision
and writes just the logical extent. Native Vulkan uses the mapped destination;
GLES restores unpack alignment after packed uploads. The borrowed Vulkan path
still stages padded blocks. The integrated game links 54 RWMBR inputs, down
from 55, and no PC RenderWare source objects. The old swizzler remains in
differential tests and off builds. Do not mix VK-11 with older libraries:
check `LibrwDecodeDXT` and `rwvkStreamOpenV3`.

**Checked** — Live and handoff CTest 27/27 each, registry-off 22/22, reader-off
7/7. Both off executables matched their backups. QEMU passed the existing 24
checks plus `librw_dxt`. Each DXT run compared 28,288 levels with cropped
aligned reference images, including ASan/UBSan on x86-64. A separate offscreen
llvmpipe fixture called the GLES fallback and read 8,100 pixels, checking unpack
alignment restoration. Local diagnostic card: `logs/m2dxt.L20rpN5c/dxt-before-after.png`.
Vulkan GPU suite, world, pooled/page allocation, host, native and the 32-reopen
probe passed. The two VK-11 folders each verified 15 package files and 410
external data files. Private x86-64 launcher copies reached state 5 on Vulkan
and GLES; QEMU GLES reached state 7 with 69 HUD textures. No deployment.

**Remaining** — No physical ARM, ATC device, forced native Vulkan BC fallback,
long-play, gameplay visual or non-Linux gate claim. The next driver boundary
is presentation (`bawines2.cpp`): audit finish, swap flags, alternate targets
and array retirement before replacing the raster show callback. Do not count
an empty `drvequat.cpp` as a migrated feature.
