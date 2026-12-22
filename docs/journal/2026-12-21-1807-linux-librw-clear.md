# 2026-12-21: Linux librw — target-relative partial clears

**Reproduced** — Wrapped the first camera clear in an isolated diagnostic link.
On a 16x10 camera texture the intended 5x3 red area overwrote 145 extra blue
pixels. A bottom-right 4x2 raster clear overwrote 152 extra pixels. The same
failure appeared on the Vulkan worker, host consumer, native Vulkan and Mesa
software GLES. Both standards passed a rectangle to an empty GL scissor stub.
The old window-height conversion would also misplace a texture clear.

**Changed** — The registry-on renderer clips against the selected target, drops
empty rectangles and uses the full path for a covering rectangle. The native
queue brackets the clear with its existing scissor commands. The typed worker
never consumes those packets, so the Vulkan fork now copies the rectangle
with the clear instead of mutating draw state. The command grew by 16 bytes;
rebuild with the matching `rwvkStreamOpenV3` library. Both V2/V3 mismatches
failed eager symbol binding. No package update. The legacy off paths and the
standalone GL scissor stub are unchanged in scope.

**Checked** — Six RGB readbacks per mode, 3,840/3,840 pixels correct. The local
comparison `logs/clip.Nt2q5m/clip-before-after.png` is enlarged target data,
not a gameplay capture. Live and probe 26/26 each, registry-off 22/22, reader-off
7/7, AArch64 QEMU 24/24. The resource test also rejects a short record and
invalid rectangle. ASan/UBSan passed stream, dispatch, worker, resources and the
recording fixture. Vulkan GPU, world, both allocation paths, host, native and
32 reopens passed. Reader-off stayed byte-identical. Registry-off uses V3;
its executable is not byte-identical. No player files, deployment or commits.

**Remaining** — No depth/stencil readback, gameplay visual check, physical ARM,
validation-layer or non-Linux gate claim. Check in-game evidence before publication.
The integrated links still have 55 RWMBR inputs. Audit the remaining driver and
queue consumers before removing any further modules.
