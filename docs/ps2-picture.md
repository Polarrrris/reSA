# The PlayStation 2's picture

Not PC's: Options > Graphics > **PS2 Graphics** (Graphics in the PlayStation 2 menu style). All of it is off by
default. The settings are in `sa.ini`'s `[Display]` ([settings.md](settings.md)); the code is
`src/Game/Renderer/Ps2Picture.h` and librw-vulkan's `hosted/picture.cpp`.

**Like the Original PS2** sets every row as the console had it.

## The picture (PS2 Graphics)

Needs Linux's Vulkan renderer (librw-vulkan, which registers itself with `PortSetPs2Picture`). With the others the rows
are dark and off.

`Idle` begins the picture before the scene's clear and ends it before the HUD (Sharp HUD) or after it. In between, the
game draws as always, in the screen's coordinates; the renderer draws it into an image of the console's size and puts that
on the back buffer. Menus, loading screens and movies are drawn as without it.

| row | what it does |
|---|---|
| Resolution | 640x448, twice that, or the screen's |
| Screen Shape | 4:3 with black at a wider screen's sides, with the HUD in the box; or the full screen, with the wide view |
| TV Softening | neighbouring lines blended, as the video output's two read circuits did |
| Scaling | smooth or sharp |
| 16 Bit Colours | a dithered 16-bit frame buffer |
| PS2 Alpha Test | pixels that fail the alpha test are still drawn, and only leave the depth alone: soft edges on leaves and fences |

Antialiasing, FXAA and Smooth Gradients have no effect while it's on.

## The colours (PS2 Colour Tone)

`timecyc.dat` gives each region, weather and hour two colours that the whole picture is multiplied by. PC adds both
products to the picture:

    PC:   picture * (1 + (colour1 + colour2) / 255)
    here: picture * (colour1 + colour2 * alpha2 / 128) / 128

On the console's GS, 128 is a colour's 1.0. The formula is **measured on the original** (SLUS-20946 3.00 in PCSX2's
software renderer, 2026-12-25): the two colours and their alphas were set in the running game's tables and the picture
compared. The first colour's alpha has no effect.

`timecycp.dat`, which PC ships and doesn't read, is the console's table: it differs from the disc's `TIMECYC.DAT` in one
ambient colour. Its second alphas (127, but 212, 162 and 121 for three of Los Santos' sunny hours) are read from it;
`timecyc.dat` has 255 for all.

## The glow (with PS2 Colour Tone; `PS2Glow` in `sa.ini`)

The original adds the picture's bright parts to it once more, blurred, always. PC has this off, and its version of it
can't take the threshold away. Measured, as above, with the limit, the strength and the picture's level varied:

    picture + clamp(2 * blurred picture - limit, 0, 255) * 35 / 256

The limit is `timecyc.dat`'s, by region, weather and hour. The blurred picture is a quarter of the size. Works on every
renderer (`CPostEffects::Ps2Glow`).

## Compared, and what is left

In the alley where the game starts, at 07:30, the sky, the walls and the ground have the original's tint. Seen there and
not done: the original's haze in the distance is thicker, and its sun's glow larger. Not compared yet: building light by
day and night, car reflections, shadows, grass, water. (The names of SkyGFX's options, by aap, served as a list of what
to look at; no code or value is from it.)
