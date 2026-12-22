# 2026-12-21: Vulkan queue traffic and texture ownership

**Done** — Traced three sandboxed RTX 3060 world runs with the vk-full flags and one with
the same integrated executable with those flags disabled. Diagnostic objects and executable
only; no renderer change. Each run hit 41 of 56 commands. Of 65 RWMBR link inputs, the backend
table is built twice, one source has no code and one defines data. LLVM recorded function hits
in 46 of 62 mapped sources. This includes static constructors, not just draw dependencies.
The detailed trace hit the Vulkan table, ES2 shader builder and two ES2 texture constructors,
not the ES2 texture commands. Unobserved commands and files are not proven removable.

**Learned** — The two CPU vertex/index commands carried 87.45–88.21% of consumed queue bytes
in the three full runs (including headers and padding, not CPU time). Count actual cursor deltas:
rqSetVertexDescription consumed 168 bytes including the opcode, not the table's 144 plus four.
PortRendererClose flushes and joins, then switches the queue to synchronous operation; a probe
on RenderQueue::Kill alone missed shutdown. Both SetSafe calls ran on all 3,356 detailed flushes.

**Checks** — In the staging run 4,839 mips came via librw/import.cpp and 247 via texcreate and
baintogl. All 5,086 reached rqTextureMip and rwvkGpuUploadImage. 61 used a caller pointer with
synchronous flush, the rest inline copies. Producer and consumer counts and input bytes matched
in all four runs. No same-frame ordered image update was exercised. No performance conclusion.

**Next** — Isolate vertex/index payload storage first, retaining dispatch order, SetSafe and
flush/reset lifetimes. Keep the texture pointer and ordered-update paths until separately tested.
