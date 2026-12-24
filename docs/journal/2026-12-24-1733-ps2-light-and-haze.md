# The PlayStation 2's light, haze and sun glow

**Why.** With the colours right, the picture still wasn't the original's: no haze, no sun glow over the walls, people and
shaded walls too dark.

**Found** by setting the original's clock, weather, place and light tables in PCSX2 and measuring both games' pictures:

- The disc's `seabed.ipl` has eight time cycle boxes that end the view at 450 to 1000 m. PC's maps don't have them.
- PC tests the depth of every corona, so what stands in front cuts the sun's glow.
- The ambient light counts twice on prelit geometry, with or without its light flag.
- `timecyc.dat` as PC shipped it has no directional multiplier, and `fDirLightMult` was read as 0: no sunlight on people
  and cars. That is in every look. It defaults to 1 now, and the short RAINY_COUNTRYSIDE line is read right too.
- The dark parts are darker by the 16-bit frame buffer's lost bits.

**Tried and dropped.** Starting a building's day/night value at 0 for models read at night: the game already forces the
colours when it creates the building, and both versions gave the same picture.

**Checked.** Linux x86-64: the ten pairs of pictures, the look without the PS2 settings, the renderer's and settings'
tests with Vulkan's validation (`librw_mesh_gpu_test`: 234 shader pairs, no difference, its block now keeps the light's
limit at 1; `librw_gpu_test` gives the same four messages about a shader capability as before this work). arm64 builds. Not checked: the R36S's speed, the other renderers, Windows, macOS.
