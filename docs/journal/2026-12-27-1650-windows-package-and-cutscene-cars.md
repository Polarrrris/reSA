# 2026-12-27: packages for Windows and Linux, and the opening's taxi is yellow again

**Why.** The game could only be played on a PC by building it. While testing the packages, the opening's taxi was white
with the disc's files.

**Done.**
- `package/build.sh linux|windows` makes a package that is ready to play, with the scripts that re3 and reVC share (`pc/`
  in PortMaster-Ports). `play.sh` or `play.exe` makes the game's files from the disc's image at the first start.
- `port/mingw/`: this port for Windows ([linux-port.md](../linux-port.md#windows)). The other files only have
  `PLATFORM_MINGW` branches; the Linux build compiles what it did before.
- `packages.yml` builds both on GitHub, and a tag makes a release with them. `release.yml`, the original project's, only
  runs by hand now.
- `ps2import` marks vehicles' atomics with the car pipeline, as PC's files do. For files made before, 13 vehicles of the
  cutscenes are named in `FixCutsceneVehiclePipe`.

**Learned.**
- PC's files mark 15 of the cutscenes' vehicles and 194 models in `gta3.img` (tuning parts, mostly) with pipeline
  0x53F2009A. PC names six more in the program. The disc says it another way (rights to 0x53F20084, or to RenderWare's
  own reflection, 0x1100D and 0x1100E), which `ps2import` dropped. The game then used RenderWare's reflection with the
  file's coefficient of 1.0, which made yellow white.
- In interiors, 15 kitchen units have RenderWare's reflection on the disc and no mark on PC. They stay as they were.
- On llvmpipe, large triangles that reach behind the camera are drawn in the fog's colour in the PlayStation 2 picture.
  Not on an RTX 3060. Its fog there isn't a sign of a fault in the game.

**Checked.** The opening against the original in PCSX2. A new import has all of PC's marks (194 of 194 and 15 of 15).
Linux: the package with a window manager, on llvmpipe and an RTX 3060. Windows: only in Wine 10, on llvmpipe: the first
start from a `.chd`, the opening, on foot and on the bike, the pause menu, quitting, with the disc's and with PC's
files, a folder with spaces and Chinese letters, a crash on purpose. Not checked: real Windows, its graphics drivers,
sound to the ear, pads.
