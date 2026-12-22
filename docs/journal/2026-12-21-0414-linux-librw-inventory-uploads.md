# 2026-12-21: Core dependency inventory and ordered static uploads

**Done** — Added the Linux [coverage checklist](../linux-librw-coverage.md) and an object-level
C symbol inventory. Threaded full graphics now snapshots static vertex/index updates in the
librw stream. Bind even on an empty update, copy only the input bytes, zero-pad index words and
retire the old allocation after successful replacement. No visible change intended.

**Learned** — Both builds still import the same 219 game-side RW names. The two 128 KiB probes
saw 14 legacy command types, neither buffer update among them. Removing dispatch does not transfer
PC clump or plugin ownership. Anisotropy attach success is not evidence of a functional setter.

**Checks** — Linux CTest 13/13 and 7/7, unchanged disabled executable, dispatch ASan/UBSan,
stream TSan, GPU check, five fixed menu frames and four isolated RTX 3060 world runs passed.
18,712 normal static uploads matched world counts and bytes. No full gameplay, performance or
other platform sign-off.

**Next** — Preserve ordered texture/shader and target lifetimes. Test Frame/name registration,
copy, stream and failed-load cleanup independently before changing PC object ownership.
