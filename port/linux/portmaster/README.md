## Notes

[reSA](https://github.com/Polarrrris/reSA) is GTA San Andreas for PC on
[librw-vulkan](https://github.com/Polarrrris/librw-vulkan). It is based on
[sa_modern](https://github.com/Almamu/sa_modern).

A test build for handhelds with 1 GB of memory (R36S). It needs a Vulkan 1.3 driver and glibc 2.38 or newer; there is no
OpenGL ES fallback.

## Installation

1. Unzip into `roms/ports/`.
2. Copy the files of the PC game, version 1.0, into `ports/gtasa/`: the folders `anim`, `audio`, `data`, `models` and
   `text`, and `stream.ini` (4.7 GB). `movies` is not needed.
3. Start "Grand Theft Auto San Andreas" from Ports.

The first start is slower, while the pipelines are made. They are kept in `ports/gtasa/userfiles/cache`.
Settings and saves are in `ports/gtasa/userfiles`; delete its `sa.ini` to get the handheld's defaults back.
Select + Start quits. If the game doesn't start, look in `ports/gtasa/log.txt`.
