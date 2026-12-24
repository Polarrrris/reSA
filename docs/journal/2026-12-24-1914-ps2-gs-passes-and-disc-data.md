# 2026-12-24: The console's GS maths, its own passes and the disc's data

**Why.** Changing PC's picture by measured amounts wasn't close enough. Now the PS2 picture is drawn as the console draws
it, and can use the disc's own map, models and textures.

**Done.** The table in [ps2-picture.md](../ps2-picture.md): GS maths in every draw, the passes for the colour filter,
glow and haze, vehicles' reflections, shadows, sky, grass and draw distance; `port/linux/tools/ps2import.cpp`.

**Learned.**
- The scene is 32-bit on the console. Only the copy to the screen is 16-bit, and dithered.
- PC's brightness ramp (1.2 - 0.7 * brightness) also changed the PS2 colours at the slider's middle.
- PC's grass seed is below 1 and becomes 0 as an integer: all patches alike.
- Grass that seemed too dark at night was missing from the recording instead: patches are made only as they come within
  80 m, and the player had been put there directly.
- 4-bit textures under 32 texels wide are stored in the order of a 32 texel wide transfer. Read otherwise, the sun's
  reflection on the sea had stripes, which looked like a depth fault.

**Checked.** Linux x86-64: pairs of pictures with the recordings; twelve of the renderer's and settings' tests, with
Vulkan's validation in five (only `librw_gpu_test`'s four older messages about a shader capability). arm64 builds. Not
checked: the R36S's speed, Windows, macOS.

**Next.** Rain, interiors, cutscenes, the lamps' glows; the disc's effects, HUD and fonts.
