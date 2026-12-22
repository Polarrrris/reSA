# 2026-12-20: Static multi-atomic clumps and frame hierarchies

**Done** — GTASA_LIBRW_SCENE=1 now imports local frame matrices, parent indices, multiple
geometries and atomic attachments. The CPU reader reconstructs the file's frame indices from
parent and sibling order. Geometry lookup follows each atomic's index, not the atomic's position.
The PC reader still owns frame names, plugins, lights, material dictionaries and object lifetime.
The ordinary non-animated MI_TYPE_CLUMP path can use this in addition to LoadAtomicFile. Complex
hierarchies assembled from separate clumps, split loads, peds and vehicle clumps stay on PC.
No visible change intended: rendering, state and the default loader are unchanged.

**Checks** — CPU archive comparison: 12,367 matches / 597 native in gta3.img and 1,892 / 9 in
gta_int.img. The additional 384 hierarchies include 88 multi-atomic clumps and 294 with PC lights.
Archive eligibility is not a runtime dispatch count. Shared and reordered geometries, invalid parent
and attachment indices, truncated chunks and callback recovery passed. CTest live/off 7/7 each,
control executable SHA256 unchanged, GL3, UI and world texture regressions passed.

**Learned** — The stock opening did not reliably exercise multi-atomic streaming. An isolated
librw_hierarchy.sh run uses a private IPL with a stock street tree; two RTX 3060 runs logged a
3-frame, 2-geometry, 2-atomic import and clean shutdown. The source data is mounted read-only.
Stock scene-on and all-off runs also passed. One scene-off, Im2D/texture-on control run exited 139.
The old error trap only retained the report tail. The test now also prints the report head before
sandbox teardown. Three retries of that control passed with the same binary. Cause unknown, not fixed.

**Next** — Capture the faulting stack on recurrence. No long-run, physical display or cross-platform
validation. The CPU loader does not replace the Vulkan world draw or skin pipelines.
