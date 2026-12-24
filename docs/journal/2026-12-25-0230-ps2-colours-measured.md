# The PlayStation 2's colours and glow, measured on the original

**Method.** The disc's game in PCSX2 (software renderer), with the colour, alpha and limit tables and the glow's settings
written in its memory and the picture measured each time. No code of the console's version was read.

**Colour filter.** `picture * (colour1 + colour2 * alpha2 / 128) / 128`, as worked out on 2026-12-24, but the first
colour's alpha has no effect and the second's scales it. The alphas come from `timecycp.dat` now, which is the disc's
table but for one ambient colour.

**Glow.** Always on in the original: `clamp(2 * blur - limit, 0, 255) * 35 / 256` added. `CPostEffects::Ps2Glow` draws it
with PC's blends in the screen's corner (inverted, half the limit added, inverted, doubled), copies it and restores the
corner. `PS2Glow=0` turns it off.

**Checked.** The start's alley at 07:30, the player and camera at the original's coordinates: ours beside the original's.
Linux x86-64 with Vulkan's validation, no messages; arm64 builds. Not checked: the R36S's speed with it, the other
renderers, night vision, Windows, macOS.
