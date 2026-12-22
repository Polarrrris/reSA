# 2026-12-21: PC plugin tables and Vulkan resource ownership

**Done** — The CPU reader now owns PC-compatible registry entries and lifecycle traversal;
the executable keeps the PC ABI and stream adapters. The Vulkan stream owns concrete wrapper
lifetimes and sampling state. In the follow-up, move the ordered target list from the host to the
stream, retaining the old list only without a stream. Remove each target before its destructor.
The host borrows the list only while rebuilding colour attachments. No visible change intended.

**Learned** — The old world check failed after a valid worker handoff. Of 37 targets created via
the queue, 35 were released there, two synchronously. Both were accounted for at device close.
Do not balance queue totals by inventing releases. The separate Linux linker-wrap diagnostic
checks the exact differences for every wrapper kind and 32 additional renderer reopens. The
normal test still rejects a target command imbalance. See `docs/linux-librw-coverage.md`.

**Checks** — Linux x86-64 integrated 22/22 and disabled 7/7. The earlier registry-off control
passed 21/21 before the target-list change. ASan/LSan/UBSan and separate TSan resource tests
passed. Isolated RTX 3060 worlds covered the worker, host scheduler, native control and the
opt-in diagnostic. A temporary format probe verified three live targets through RGBA8 and
RGBA16 UNORM changes. The new AArch64 build passed 20 selected QEMU checks with a single
allocator arena. VK-07 predates the target-list change; do not mix its binaries with this build.

**Next** — Remaining platform callbacks include shader compilation, texture and target image
operations, readback and presentation. No validation-layer, visual, handheld or full-playthrough
sign-off. Windows and macOS gates were not run on this Linux VM.
