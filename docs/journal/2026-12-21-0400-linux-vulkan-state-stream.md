# 2026-12-21: Ordered Vulkan states and buffer bindings

**Done** — In the threaded librw graphics path the fork interprets 15 render-state operations,
client geometry, resident vertex/index buffer binding and ordered release. A single marker format
carries all of them. The former Vulkan create commands only consumed a pointer; update still owns
the upload. The PC callbacks still preserve client views across flushes and defer GPU destruction.
No visible change intended.

**Learned** — Keep blend and channel writes out of dynamic invalidation. The multiplicative blend
uses additive alpha. Preserve the separate vertex and index unbind rules, word padding on client
indices, and the order of unbind and release even if the stream fills between them.

**Checks** — Linux CTest 13/13 integrated, 7/7 disabled, standalone dispatch ASan/UBSan and mixed
stream TSan, isolated GPU check, four RTX 3060 world configurations and both disabled paths passed.
The 128 KiB diagnostic ran 22,066 nonempty resets and compared 7,680 state cases to native handlers.
Shared producer changes altered the disabled binary; its five fixed menu captures and the integrated
ones matched the preserved pre-change control. Not a gameplay visual or performance sign-off.

**Next** — Static buffer updates, shader builds, texture and target lifetimes, presentation and the
host ordering queue still depend on RWMBR. Preserve frame retirement and ordering when moving uploads.
