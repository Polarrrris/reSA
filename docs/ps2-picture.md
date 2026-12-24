# The PlayStation 2's picture

Not PC's: Display Setup > Advanced > **PS2 Graphics** (Graphics in the PlayStation 2 menu style). All of it is off by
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
    here: picture * (colour1 + colour2) / 128

On the console's GS, 128 is a colour's 1.0. This formula is **worked out, and not yet compared with a PlayStation 2**.
What speaks for it:

- `timecycp.dat`, which PC ships and doesn't read, has the same colours, with 127 where PC's alphas are 255.
- The night vision sets both colours to 64, 64, 64: exactly 1.0 here, 1.5 with PC's formula.
- Most hours' two colours add up to about 255, where both formulas are equally bright. Only the tint is stronger here.

14 of the 184 lines in `timecycp.dat` have another alpha than 127 for one of the colours. They aren't used here.
