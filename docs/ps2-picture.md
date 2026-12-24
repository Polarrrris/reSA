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

## The light and the distance (with PS2 Colour Tone)

Measured on the original like the colours, with the filter neutral and the ambient tables set to several values, or read
from the disc's data files:

| What | PC | Console, and here |
|---|---|---|
| The weather's ambient on buildings, roads and ground | added once, and only to models with the light flag | added twice, to all with colours of their own |
| How bright a surface gets | its texture's colour | up to twice it (Vulkan renderer only) |
| View distance and haze | `timecyc.dat`'s 800 to 1500 m | no more than 450 m in Los Santos, 450 to 550 in San Fierro, 550 in Las Venturas, 850 to 1000 in some of the country: eight boxes in the disc's `seabed.ipl` that PC's maps don't have. `PS2Haze=0` keeps PC's |
| The sun's glow | cut off by trees and walls in front of it | over them, while the sun itself can be seen. `PS2Coronas=0` keeps PC's |
| Brightness following the player from light to shade | 0.5 at 0.0005 a step | 0.4 at 0.0008 (`stream.ini`) |
| Dark parts | as drawn | a little darker: the 16-bit frame buffer drops 3.5 of 255 on average each time it's written, twice before the glow |

A game installed from PC's own files also had no sunlight on people and cars, in every look: its `timecyc.dat` lacks the
multiplier's column and it was read as 0. It's 1 now, as on the console, when the column is missing.

## Compared, and what is left

Ten pairs of pictures at the same place, hour and weather (`place`, `light` and `plain` in a test pad file): the alley
where the game starts under six weathers, Grove Street, San Fierro, Las Venturas and the country. Walls, roads and people
in the alley are mostly within a tenth of the original's.

Seen and not done: some buildings' own night colours are brighter on the disc than in PC's models (the hotel in Las
Venturas), and PC has more trees. Not compared yet: car reflections, shadows, grass, water, rain, interiors. (The names
of SkyGFX's options, by aap, served as a list of what to look at; no code or value is from it.)
