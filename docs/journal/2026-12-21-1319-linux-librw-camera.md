# 2026-12-21: Reader camera lifetime and view submission

**Done** — Registry-on builds no longer link `bacamera.c` or `babincam.c`. The reader
owns the camera registry, module, CPU data, stream rollback, projection, world view,
clump membership and camera records in clump streams. The GPU interface takes value
packets and opaque target handles rather than a camera pointer. The game-facing ABI is
still PC-compatible. No visible change intended. Keep VK-10 as the comparison build.

**Learned** — The old read trusted the struct length and leaked the camera on extension
failure. Read only the fixed fields, check any skip, reject short records and destroy a
partly read object. A world switch invalidates the sector span immediately. A clone can
share the frame, world and borrowed buffers, never the sector array or an intrusive link.
Raster shutdown precedes camera shutdown; restore the active target before releasing it.

**Checked** — 8,192 perspective/parallel cases matched the previous CPU view, planes,
corner signs, corners, bounds and GPU matrices bit for bit. An isolated ASan/UBSan fixture
using real reader camera, frame and clump operations with empty geometry and stub world
services checked two cameras, world-first teardown and all 324 truncated prefixes per
allocation mode. Registry on/off and reader off: 26/26, 22/22 and 7/7. AArch64 host-arena
sandbox: 24/24. Four leak-checked suites, partially ASan-instrumented world without leak
checking, GPU, native and host controls, both world allocation modes, 32-reopen probe,
scene and rig checks passed. The live object store reported 35 camera allocations, 35 frees
and zero pending. No visual equivalence, long-play, deployment or non-Linux build claim.

**Next** — `docs/linux-librw-coverage.md` records the remaining boundary. The driver,
queue, public camera reads, host visibility walks and non-camera stream services remain.
The 15 PC and 63 RWMBR link inputs are inventory, not a measure of independence.
