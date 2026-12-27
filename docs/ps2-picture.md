# The PlayStation 2's picture

Not PC's: Options > Graphics > **PS2 Graphics** (Graphics in the PlayStation 2 menu style). All of it is off by
default. The settings are in `sa.ini`'s `[Display]` ([settings.md](settings.md)); the code is
`src/Game/Renderer/Ps2Picture.h` and librw-vulkan's `hosted/picture.cpp`.

**Like the Original PS2** sets every row as the console had it, Frame Rate too: 30, a picture for each of the
game's steps and none worked out in between. The row can be changed again afterwards.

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
| Dark parts, without PS2 Graphics | as drawn | a little darker, as the passes' whole numbers leave them |

A game installed from PC's own files also had no sunlight on people and cars, in every look: its `timecyc.dat` lacks the
multiplier's column and it was read as 0. It's 1 now, as on the console, when the column is missing.

## What the console's GS does (with PS2 Graphics; the Vulkan renderer)

Not PC's picture made to look alike: while the picture is drawn, the renderer calculates as the GS does and the game
draws the console's own passes. The numbers are from recorded GS commands (PCSX2's GS dumps of SLUS-20946 3.00) and from
the code and VU programs in the disc's executable. The console's are the numbers in `CPs2Picture`, librw-vulkan's
`gs.glsl`, `mesh.frag` and `console.frag`.

| what | the console, and here |
|---|---|
| Every model | whole numbers, 128 is a colour's 1.0 (so up to twice the texture), colour and fog linear on the screen, always blended |
| Alpha test | 64 of 128, half the material's for a faded one, and only the depth depends on it: what writes no depth, as a headlight's beam, has none |
| Back faces | left out, as on PC, but for vehicles, the models whose `.ide` flag says so, and the grass |
| Colour filter, glow, heat haze | the console's passes over the finished 640x448 scene; the haze is 120 squares of 50 pixels |
| 16-bit colours | dithered once, as the picture is copied to the screen |
| Draw distance | `ms_lodDistScale` 1.0, PC has 1.2 (`PS2DrawDistance`) |
| Light maps | none: PC adds one to the walls of three interiors (the boxing gym, a restaurant, the shooting range) |
| Vehicles | the environment and the light's reflection in passes of their own over the paint |
| Shadows | dark spots under people and vehicles; no stencil shadows and none drawn in real time |
| Sky | stars, low clouds and rainbow at 127 of 255; low clouds past the view distance are cut, which is most of them in Los Santos |
| Grass | faded by the square of its distance between 5 and 78 m, the weather's ambient added, an intensity for each plant, the opaque part leaves its depth, both sides drawn |

PC's grass also has a fault: a triangle's random seed is a number below 1 that is made an integer, 0, so every patch has
its plants in the same places. The console's starts from all of the seed's bits. Here, too, in the PS2 picture.

The water needed nothing: PC's sums give the console's colours.

## The game from the PlayStation 2's disc

PC's map isn't the console's (35,408 streamed objects, the disc has 26,006), nor are its textures, night colours, sounds
and texts. `ps2import` makes a whole data folder from the player's own disc. The PC version isn't needed:

    build/linux/ps2import DISC.iso NEW_FOLDER
    build/linux/gta_sa --data NEW_FOLDER

DISC.iso is an image of the American disc, version 3.00 (SLUS-20946), with sectors of 2048 bytes; others are refused.
A `.chd` is unpacked first (`chdman extractdvd`). It takes seconds and 5.3 GB. Neither the image nor the folder may be
passed on.

| what | how |
|---|---|
| map, scripts, paths, animations, settings of the world | the disc's files as they are |
| models | PC's file format, with the console's day and night colours; which of the game's pipelines a model has decides about its light |
| textures | in 256 colours as they are (the Vulkan renderer reads those) |
| sound effects | decoded to PC's 16-bit samples, the banks in PC's order |
| music, speech, cutscenes | as they are; `CAEAdpcmDecoder` plays the console's ADPCM in the place of Vorbis |
| text | the disc's English, and the lines that only PC's menus have, in words of this project (`ps2texts.inc`) |
| fonts | the disc's, with the few characters that PC's game looks for elsewhere moved there |
| the mouse's pointer and crosshair | drawn by the tool |

What the disc counts another way:

- **Mission sounds and speech.** The scripts number the 218 mission banks and the 354 speech contexts as on the disc, the
  game's code as on PC. `audio/config/ps2nums.dat` has PC's number of each; `CAEAudioUtility` reads it, and without
  the file nothing changes.
- **Memory for sounds.** `bankslot.dat` is made anew: PC's kinds of sound, with room for the disc's slightly longer ones.
- **Tracks** without PC's encryption end in `.pak`. They're used when PC's file isn't there.
- **Saves.** The two versions' scripts differ, so a save goes on only with the files it was made with. Give each its own
  `GTASA_USER_DIR`.
- **Button symbols.** The help texts show the console's buttons, not the keys that are set.

Six sounds are only on PC and stay silent: three for picking up ammunition, two foghorns, `AMPFIX`. Two models on the disc,
`shirt` and `mohican`, are damaged and nothing uses them.

## Compared, and what is left

Pairs of pictures at the same place, hour and weather, with the disc's data: Grove Street, the alley, the beach, the pier
at three hours, the wheat field, the desert, Las Venturas by day and night, cars at noon and in the evening, three interiors. A recording
made right after moving the player far has no grass near them: the console makes it only as a patch comes within 80 m,
so walk there.

Not compared yet: rain, cutscenes. (The names of
SkyGFX's options, by aap, served as a list of what to look at; no code or value is from it.)
