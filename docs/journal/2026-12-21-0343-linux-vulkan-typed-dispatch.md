# 2026-12-21: Typed Vulkan dispatch

**Done** — In the full threaded path, librw-vulkan now interprets vertex layouts, indexed and
non-indexed draws, texture selection and shader selection including dirty uniforms and bone rows.
One ordered 12-byte marker per command still goes through the host queue. The fork maintains
layout changes across flushes; PC callbacks retain the actual buffer bindings, draw preparation
and resource lifetimes. Native and synchronous paths remain. No visible change intended.

**Learned** — Indexed offsets are byte offsets; non-indexed offsets count vertices. Reflect uniform
locations on the consumer only. Copy the upper 3x3 as three padded columns from the 4x4 input.

**Checks** — Linux CTest 13/13 integrated, 7/7 disabled, disabled binary byte-identical. Dispatch
ASan/UBSan, stream TSan and explicit GPU test passed. Four isolated RTX 3060 world runs accounted
for 17,953,443 commands including 21,502 bone updates. Five static menu frames matched native;
not a gameplay visual sign-off. No other platform tested.

**Next** — Audit residual queue use and stress flush boundaries with typed dispatch. The goal is
librw as the RenderWare core, not just a Vulkan backend; RWMBR has not been removed.
