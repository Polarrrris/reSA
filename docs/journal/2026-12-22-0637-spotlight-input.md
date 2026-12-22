# 2026-12-22: Spotlight direction has three components

**Done**: `emu_glLightfv(GL_SPOT_DIRECTION)` read a fourth value, but the callers in `opengllights.cpp` pass
three floats. It now reads three and stores 0 as w. Added the `spotlight_regular` and `spotlight_soft` host tests.
Both pass in an x86_64 Clang Release build with `GTASA_PORT_SANITIZE=ON`.

**Learned**: nothing was checked in the game, on a GPU or on other platforms.

**Next**: one default-configuration build and the existing host tests.
