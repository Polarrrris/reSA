# reSA

*Grand Theft Auto: San Andreas* (PC, 1.0) as a native Linux and Windows program, drawn with Vulkan by
[librw-vulkan](https://github.com/Polarrrris/librw-vulkan). The game's code comes from
[sa_modern](https://github.com/Almamu/sa_modern); its RenderWare is replaced by librw, the way re3 and reVC do it.

- **librw instead of RenderWare.** The game's frames, models, textures, animations, skins and effects are librw's own
  objects. In this build nothing of the decompiled RenderWare or of the mobile OpenGL ES renderer is linked.
- **Vulkan only**, with a render worker thread and optional MSAA.
- **30 steps a second, smooth pictures.** The game always runs its original 30 steps a second; at a higher frame rate the
  pictures between two steps are worked out ([docs/frame-steps.md](docs/frame-steps.md)).
- **The PlayStation 2's picture**, as an option: the colours, light, fog, glow and passes of the console, measured on the
  original ([docs/ps2-picture.md](docs/ps2-picture.md)).
- **The PlayStation 2 version, too.** `ps2import` makes a complete game folder from your own disc, without the PC
  version: its map, models, textures, sounds, music, scripts and text.
- **PC's game and visuals** without that option, with sa_modern's fixes, SDL2 for the window, keyboard, mouse and pads, and a resizable window.

**Want to play?** The [releases](https://github.com/Polarrrris/reSA/releases) have packages for Windows, Linux and the Steam
Deck. `package/build.sh linux` or `package/build.sh windows` builds them, with Docker.

This repository contains no game files. You need your own copy of the game: version 1.0 for PC, or the
American PlayStation 2 disc, version 3.00 (SLUS-20946).

## Status

- **x86-64:** plays on a Steam Deck. The opening is also run automatically under the Vulkan validation layer and
  AddressSanitizer.
- **aarch64:** plays on an R36S (Mali-G31, 1 GB of memory), with the PlayStation 2's picture and the disc's files too. The packaged port is
  [reSA-PortMaster](https://github.com/Polarrrris/reSA-PortMaster).

The game has not been played from start to finish on this build. Keep backups of your saves.

## Build

You need clang, CMake, Ninja, pkg-config, Python 3 and the development files of SDL2, Vulkan, EGL and OpenGL ES (Mesa),
OpenAL Soft, libvorbis and FFmpeg.

```sh
git clone https://github.com/Polarrrris/reSA.git
git clone https://github.com/Polarrrris/librw-vulkan.git
cd reSA
git submodule update --init thirdparty/gtasamf

export CC=clang CXX=clang++
cmake -S port/linux -B build/linux -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DGTASA_PORT_ARCH=x86_64 -DGTASA_RWVK_DIR="$PWD/../librw-vulkan"
cmake --build build/linux
ctest --test-dir build/linux
```

Without `GTASA_RWVK_DIR` you get sa_modern's own Linux port, with its RenderWare and OpenGL ES renderer.

## Run

```sh
build/linux/gta_sa --data "/path/to/GTA San Andreas"
```

The path is the installed game's folder, the one with `models/gta3.img` and `data/gta.dat`. Saves and `sa.ini`, the
settings file, go in `~/.local/share/gtasa-pc`; set `GTASA_USER_DIR` to use another folder.
[docs/settings.md](docs/settings.md) lists every setting.

`gta_sa` loads `librw/libgtasa_librw_ui.so` from the build folder, so keep the two together.

### From the PlayStation 2 disc

```sh
build/linux/ps2import DISC.iso NEW_FOLDER
build/linux/gta_sa --data NEW_FOLDER
```

DISC.iso is an image of your disc; unpack a `.chd` first with `chdman extractdvd -i DISC.chd -o DISC.iso`. It takes
5.3 GB. Then choose Options > Graphics > PS2 Graphics > Like the Original PS2. The two versions' scripts differ, so
don't load one's saves with the other: give each its own `GTASA_USER_DIR`. More in
[docs/ps2-picture.md](docs/ps2-picture.md#the-game-from-the-playstation-2s-disc).

## How it fits together

| Path | What it is |
|---|---|
| `src/Game/` | The game, from sa_modern |
| `port/linux/native/` | The RenderWare functions the game calls, as thin calls into librw |
| `port/linux/renderer/` | Meshes, lights, effects and the game's own pipelines, and the Vulkan queue |
| `port/linux/platform/` | Window, input, sound and files |

[docs/linux-librw-coverage.md](docs/linux-librw-coverage.md) describes the objects, the device and the checks.
`docs/journal/` has a note for each piece of work. The other platforms and tools in this tree are sa_modern's and are
documented in [its README](https://github.com/Almamu/sa_modern/blob/31319d32a8189b4870c819669834ed42b75c428a/README.md);
they are not tested here.

## Credits and licence

- [Almamu and the sa_modern contributors](https://github.com/Almamu/sa_modern) for the game's source and the Linux port
- [aap and the librw contributors](https://github.com/aap/librw) for librw
- [SilentPatch](https://github.com/CookiePLMonster/SilentPatch) for fixes, credited at the code

As sa_modern, this is free software under the [GNU General Public License, version 3](LICENSE) or, at your option, any
later version. The libraries in `thirdparty/` keep their own licences ([docs/third-party.md](docs/third-party.md)).

*Grand Theft Auto: San Andreas* belongs to Rockstar Games and Take-Two Interactive, and nothing here grants any right to
it. This is an unofficial fan project, not affiliated with or endorsed by either.
