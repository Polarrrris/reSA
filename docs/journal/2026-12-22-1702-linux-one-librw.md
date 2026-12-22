# 2026-12-22: Linux M3 — one librw

**Done**: the registry-on build has one librw source tree and one library. The CPU reader is built from the Vulkan fork, whose
core files are the same as upstream's at 18532c2, and the fork's host units are in the same shared object. The external
sub-build, the second `librw.so`, the GL3 check library and the glslang dependency are gone (three libraries of 2.3 MB before,
one of 1.4 MB now). `GTASA_LIBRW_DIR` is only needed for the registry-off build. The four functions the host shared with
the fork's own renderer moved to `vkhost.cpp`, which needs no engine; the fork still builds alone.

**Checked**: live 29/29, 18 units on AArch64 under QEMU, both GPU tests, worker, no-worker with 4x MSAA, handoff with
the clip probe, validation layer, ASan, the five opening frames, and the fork's standalone build.

**Next**: the game's objects are still PC RenderWare structures kept by our C reader, not `rw::` objects.
