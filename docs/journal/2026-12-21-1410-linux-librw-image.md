# 2026-12-21: Reader image module and wire format

**Done** — Registry-on no longer links `baimage.c` or exports `LibrwBindImages`.
The reader supplies 21 former PC symbols and registers the module between camera and
raster. The image store drains outstanding plugin objects before closing format and
path storage. Pool and direct allocation modes track a private prefix, not plugin bytes.
Keep VK-10 unchanged for comparison. No visible change intended.

**Learned** — The old reader did not check descriptor reads, allocation or payload
lengths. Check stride and total size before allocation; a successful file seek is not
proof of row padding at EOF. A 4-bit index occupies a byte. Reject invalid indices,
zero output padding and unwind on short rows, palettes or constructor failure. Only the
outer caller knows the parent IMAGE length. Failed path growth preserves the old path.

**Checked** — Against the pre-change implementation, 4,096 positive gamma values
matched all 256 entries in both directions. 3,072 canonical 4/8/32-bit images matched
byte for byte with zero source padding. Engine tests include every truncated prefix
and failed write limit for three fixtures, bad strides, allocation failures, decoder
path changes, restart and outstanding images across three storage modes. Registry on,
registry off and reader off: 26/26, 22/22 and 7/7. AArch64 host-arena: 24/24. Four
leak-checked sanitizer suites, partially ASan-instrumented world without leak checking,
GPU, native, host, both world allocation modes, 32-reopen probe, scene and rig passed.
The live image store reported two allocations, two frees and zero pending; all thirteen
stores balanced. No visual, long-play, physical ARM or deployment claim.

**Next** — 14 PC and 63 RWMBR inputs remain. `batextur.c` still opens module storage,
sets default callbacks and binds `LibrwTextureHost` and `LibrwTxdHost`. Move dictionary
and texture ownership before replacing the native texture standard slots; account for
`TxdLoad.cpp` as well as dictionary streams. See `docs/linux-librw-coverage.md`.
