# 2026-12-24: the HUD at the screen's edges, and a round radar

The user's request: the HUD's proportions and places were wrong; place it as re3, reVC and reLCS do.

**Done.**
- **The screen's edges by default.** HUD Aspect opened in the 4:3 box in the middle (#5554), so on a wide screen the radar
  and the money were far from the edges. Widescreen is now the default, and Restore Defaults'. The key is new,
  `[Display] HudWidescreen` (1), because `HudAspect=0` was written to every sa.ini without anyone choosing it. 4:3 is
  still there, in the menu's HUD Aspect row.
- **A round radar.** PC's is 94 x 76 on 640 x 448, which on a 4:3 screen is 94 x 81 pixels. It's 82 x 82 now, 40 from the
  left and the bottom (it was 30 from the bottom): the size and place reVC and reLCS use (re3's is 47 from the bottom).
  What's placed by the radar moves with it: the blips, the altimeter, the trip skip, the zone's and the vehicle's name.
- **A square weapon icon.** PC's is 47 x 62 pixels on a 4:3 screen, its square picture squeezed. It's 62 x 62 now, wider to
  the left, with the ammo count in its middle; re3's and reVC's are 64 x 64.

**Checked** headless on Vulkan, at the start of the game on foot: 640x480, 1280x720 and 2560x1080, a sa.ini with an old
`HudAspect=0`, and `HudWidescreen=0`.

**Not checked:** the altimeter and the aviation radar in a plane, the trip skip, a weapon with ammo, the two-player HUD, and the R36S.
