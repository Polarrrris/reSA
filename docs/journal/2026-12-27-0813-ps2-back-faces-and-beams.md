# 2026-12-27: PS2 picture: signs the right way round, headlight beams to their end

**Why.** Issue #1 (ZLau92): with PS2 Graphics on, Binco's hanging signs were mirrored from both sides and headlight
beams were cut short.

**Done.**
- librw-vulkan's hosted renderer drops back faces in the PS2 picture too, as the game asks (`pipelines.cpp`).
- A blended draw that writes no depth has no alpha test there (`draw.cpp`).
- Both rules are now said once, in librw-vulkan's `vkgsrules.h`, for this renderer and the one re3 and reVC use, which
  had the alpha test right all along. Whose VU programs cull is an argument there.
- So is the video output, in `ps2out.glsl` and `gsPicture`: flicker filter, 16-bit dithering, smoothing, the picture's
  shape. That San Andreas shows a 16-bit frame buffer, and is a little darker for it, is a constant there. reSA's
  picture stays the same. re3's and reVC's changes with 16 Bit Colours on (off by default), by up to 8 of 255 darker:
  they stretched the 5 bits to the full range, the console leaves the three bits below empty.
- The grass sets no culling of its own, so `CPlantMgr::Render` turns it off in the PS2 picture.
- A test pad file's `place` and `car` drop what the pictures between two steps would move (`CFrameSteps::Reset`). They
  run outside the game's steps, and with a Frame Rate above 30 the next picture could move a model that `place` had
  removed: a crash in `RwCameraBeginUpdate`. Only tests have these lines; the game removes things in its steps.

**Learned.** New recordings of the original (PCSX2's GS dumps of SLUS-20946 3.00):
- **The console does leave out back faces.** Its VU programs do it, not the GS, so "the console draws both sides of
  everything" was wrong. In Binco 10,400 triangles of one facing are drawn and 412 of the other, 12,998 aren't. People
  are drawn from one side; vehicles, trees and the grass from both.
- III and Vice City are different: RenderWare's own programs draw both sides (one place in III, four in Vice City: about
  as many triangles of either facing, 0 and 5% left out).
- Binco's hanging signs are two single-sided squares, back to back, and each stands behind the other one's face. Without
  culling the nearer one is always the mirrored one.
- A beam's alpha is 16 of 128 at most (up to 12 in the recordings) and it has no alpha test. The renderer's console
  reference, never under 8, left a short stub with a hard end.

**Checked.** Linux x86-64, before and after: Binco from both sides and a car at night, against the original; seven
places outdoors and Binco with PC's and the disc's data; three more interiors. No Vulkan validation message. The
director's tests: 11 with the PS2 picture on and 6 with it off, no faults; those 11, Binco, the car and five places
again with the shared rules. The old and new output shaders on one test picture, all 8 settings: no pixel differs for
reSA, and for the others only with 16-bit colours. reVC in PS2 mode, 4:3, before and after: a hotel, two streets and a
car at night are the same to the pixel, with 16-bit colours as said above. re3 wasn't run. Not checked: arm64, Windows,
macOS.
