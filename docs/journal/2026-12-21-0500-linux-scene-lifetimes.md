# 2026-12-21: Share scene plugin lifetimes across the Linux registries

**Done** — Register the same typed NodeName, PipelineID and three visibility payloads on RW_NULL
and the integrated PC scene path. Only the registry that owns an object may supply its offsets.
The native registration path remains available. No intended visual change.

**Learned** — Cloning a 23-byte name into a poisoned PC slot left byte 23 at 0xa5. Terminate the
new slot explicitly. Preserve the full pointer-sized hierarchy ID and both 16-bit atomic fields.
A clump clone inherits its visibility callback but starts at alpha 255, not the source fade value.
The first lifetime test failed on upstream Frame::numAllocated (see the 1800 lifetime journal).
Track each real allocation and free instead; don't change the upstream reader or ignore frame leaks.

**Checks** — Linux x86-64 CTest 19/19 integrated and 7/7 disabled, identical disabled executable.
256 CPU clone cycles, both destruction orders, address accounting and ASan/LSan/UBSan passed.
Static and extended sandbox runs on RTX 3060 each checked 128 live PC clones after engine start;
the reader matched both archives. No full gameplay or cross-platform sign-off.

**Next** — Separate allocation ownership from the PC object ABI. Preserve clump-before-atomic
shutdown and the original stream and registry fallback.
