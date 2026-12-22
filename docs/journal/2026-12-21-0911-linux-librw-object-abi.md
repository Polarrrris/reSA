# 2026-12-21: Material lifetime and atomic membership in the CPU reader

**Done** — With the Linux reader registry enabled, the CPU DSO now provides material creation,
cloning, texture replacement and destruction plus clump atomic insertion, removal, iteration and
counting. The executable no longer defines those eight operations. The reader uses the registered
PC layout, not a cast to a native librw class. It takes current surface defaults at creation, retains
before releasing a texture, and frees a failed construction after the registry unwinds the prefix.
Iteration saves the next link before calling code that may destroy the current atomic.

**Learned** — Comparing the game objects by name, seven of 219 references moved from core to
reader (208 to 201 core); the material clone is referenced from a runtime test instead. Checked
all eight imports and exports on x86-64, the reopen probe and ARM64, and the original definitions
in both control builds. The counts do not measure calls or eliminate the PC ABI. The executable
still owns registration, stream reads, fallback free lists and texture destruction.

The extra world control with `GTASA_LIBRW_OBJECTS=0` failed the texture gate: two wrappers were
retired, both before the change (saved executable and libraries) and after the ABI switch. The grass
replacement code dropped its creator reference only for the new allocator. `RpAtomicSetGeometry`
retains the mesh regardless of allocator. Dropping the creator reference for both integrated paths
made the same test release 2,967 of 2,967 textures with zero retirement. No gate was relaxed.
No visible change intended; no visual parity claim.

**Checks** — Isolated CTest 24/24 integrated, 22/22 registry off, 7/7 fully disabled (unchanged
executable). Standalone ASan/UBSan checks of the ABI and registry/decoder passed, not a sanitized
whole game. Compared 14,865 models and 56,758 records. GPU, worker world, host scheduling, native
control, free-list control and 32 synchronous reopens passed. Scene runs required the live record
marker. The worker world released 17,180 pool allocations, all 5,280 materials and 2,953 texture
wrappers; all twelve stores reported zero pending. ARM64 built. QEMU passed 21/22 including the
new ABI test; the unchanged `win32_handles` binary reported 84,868 KB mapped after 64 thread exits
against the 65,536 KB limit. No handheld, Windows or macOS validation. No package changes.

**Next** — Replace atomic and clump construction and geometry ownership, including constructor
failure, clone traversal and frame teardown. Keep tracking PC field access, collision internals,
effect attributes, remaining plugins and RWMBR separately from the symbol inventory.
