# 2026-12-21: Geometry, morph arrays and material lifetime

**Done** — Extend CPU-engine storage to materials, variable-sized PC geometry and morph arrays.
Allocate replacements before releasing old data. Check texture set count, triangle size and morph
count before computing a new allocation size. The live probe now edits multiple morph targets,
clones material colour and tests shared geometry references in both destruction orders.
`vk-full` enables the stores; use `GTASA_LIBRW_OBJECTS=0` for the previous allocator path.

**Learned** — Simply comparing allocated and freed hid objects reclaimed in bulk at shutdown.
Eight geometries, eight morph arrays and eight materials were still live. A separate diagnostic
build traced both grass model sets. After cloning and deleting the source clump, each replacement
mesh had two references; so did each at the final release. `RpAtomicSetGeometry` takes its own
reference. On the new storage path, drop the creator's reference there: the same eight traces now
show one and one, and all six stores have zero pending. This is a lifetime fix, not a visual change.
The scripted world test rejects unmatched totals, nonzero pending counts and wrong close order.

**Checks** — Linux CTest 20/20 integrated, 7/7 disabled, disabled binary unchanged. CPU ASan/LSan/
UBSan and an isolated RTX 3060 world run with selected host units under ASan passed. Host ASan
had leak detection disabled; this is not a whole-game leak or visual sign-off.

**Next** — Storage is not an ABI conversion. The PC registry, mesh and material-specific plugins,
reference-count operations and parts of the rendering queue remain host code.
