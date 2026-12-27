# The Linux port

A native **Linux** build of the PC game (i386, x86-64 and aarch64), with **CMake**. (Until the split of 2026-12-07 it
was built alongside the matching builds and changed nothing they built; the matching decompilation is
[gtasa-windows-matching](https://github.com/Almamu/gtasa-windows-matching)'s now, and sa_modern's `src/` holds the
fixes and the ports' changes without switches.)

- **The port's switch is `PLATFORM_LINUX`**, defined only by `port/linux/CMakeLists.txt`. Its stand-in headers
  (`port/linux/include/`) are only on that build's search path.
- **Android's render and audio code** (`../gtasa-android/src`, the only source we may copy from) supplies the GL and
  OpenAL layers. It is ported **as close to the PC original as possible**: Android's visual and behavioural changes are
  left out (see [What not to take from Android](#what-not-to-take-from-android)).
- **x64 is for later** (#4421 covers the Windows side).

Tracking issue: #4427. This page is the plan; `port/linux/` is the skeleton.

The fixes that make the ports behave like PC are listed on the wiki's [Port fixes](https://github.com/Almamu/sa_modern/wiki/Port-fixes) page, and the fixes of
PC's own bugs (once under `GTA_FIXES`, now always built) on its [Fixes](https://github.com/Almamu/sa_modern/wiki/Fixes) page.

## Status (2026-12-01)

**What works.** The game builds for Linux i386 with clang and CMake (also x86-64 and arm64, and in CI) and plays on
the user's game files: the platform layer on SDL2 (window, video modes, full screen, ini settings, XDG user folder,
paths without case, a pthread CD stream, PC's start-up selection window with a renderer choice); the renderer on
RWMBR's render queue, GL ES 2 or Vulkan, with PC's own pipelines on it (the world, skinned peds, matfx, the building,
day/night building and car pipelines with their env maps and specular light), D3D9's lighting, blending, alpha test,
table fog and raster formats, PC's stencil and real-time shadows, PC's post effects and gamma ramp; sound through
OpenAL Soft with PC's audio device units, EAX on EFX and the radio's bass EQ; user tracks and the two movies through
FFmpeg; keyboard, mouse and pads through PC's DirectInput code; saves that move both ways between the port and the PC
exe. Thirteen fixed scenes (Grove Street by day, evening, night and fog, the skyline, the HUD, the main menu, two cars'
env maps, two Las Venturas buildings' env maps, the restaurant's matfx dual pass and the Four Dragons' matfx env map)
match the Windows build under wine ([Side by side](#side-by-side-with-the-windows-build-4464)).

**Checked on real Windows** (#4735, [Real Windows results](#real-windows-results-4735)): the 16 scenes on real D3D9
on a GTX 1050 and an HD 630 agree with the port to 0.2-1.4 levels (8x8 means), closer than wine did. Fog and texture
filtering match, PC's full-screen exclusive mode and Alt+Tab work, the post effects and underwater match, and saves
move both ways. The 3D sounds pan with DirectSound's software-3D law (#4771), within 0.2 dB of real DirectSound in all
28 cases, and the gamma ramp was judged fine by eye by the user on the laptop (2026-12-03). #4735 is closed; every
other sub-issue of #4427 is done.

## Troubleshooting

A black window, a message box that says the renderer could not start, or a start that ends at once is almost always a
missing **32-bit graphics driver**: the i386 build loads only 32-bit libraries, and most systems install only the
64-bit ones (#4745). What the game does about it, and how to find out:

- **Every start prints a `diagnostics:` line** on stderr: the build (`i386 (32-bit)` or `x86-64 (64-bit)`), SDL's
  version and video driver, the renderer and what it runs on (GL's version, vendor and renderer, or Vulkan's device,
  driver and loader), or why the renderer didn't start. For example:

  ```
  diagnostics: gta_sa i386 (32-bit), SDL 2.32.72 (x11), renderer OpenGL: OpenGL ES 3.2 Mesa 26.3.0, Mesa, llvmpipe (LLVM 21.1.8, 256 bits), software rendering; Vulkan loader 1.4.357, not used
  diagnostics: gta_sa i386 (32-bit), SDL 2.32.72 (offscreen), renderer Vulkan: failed: no usable Vulkan device (llvmpipe (LLVM 21.1.8, 256 bits): no dynamic rendering)
  ```

- **`gta_sa --diagnose`** prints a full report and exits (no game files needed): the environment variables that steer
  the drivers, which GL, EGL and Vulkan libraries this build can load, libglvnd's EGL vendor files and the Vulkan
  loader's driver (ICD) files with whether each one's library loads in this build (`wrong ELF class: ELFCLASS64` is a
  64-bit driver in the 32-bit build), Mesa's DRI drivers, the kernel's GPU driver and `/dev/dri`, a GL ES 2.0 context
  on each EGL display (default, X11, Wayland, surfaceless), SDL's video drivers with X11's GLX and EGL paths, and the
  Vulkan devices with what the renderer needs. Paste all of it into an issue.
- **A renderer that can't start says why and the game ends** (exit status 1); no other renderer is taken in its place
  (the user's choice, 2026-12-01). For Vulkan the reason is exact: no Vulkan driver of the build's architecture
  (`VK_ERROR_INCOMPATIBLE_DRIVER`, or SDL can't make a Vulkan window), a device below Vulkan 1.3 or without
  `VK_KHR_swapchain` or dynamic rendering (each device named with what it lacks), no queue
  that presents to the window, a surface, device, swapchain or pipeline that isn't made (with the `VkResult`'s name).
  It goes to stderr, to a message box and into the diagnostics line, as OpenGL's failures do. The next start's
  selection window keeps the renderer chosen and shows the reason under the lists (settings.ini's `RendererNote`), so
  the player picks OpenGL there, or installs the driver and tries again. A Vulkan error once the game runs still ends
  it, with the error's name.
- **OpenGL tries SDL's other GL paths** before it gives up: SDL's own first, then on X11 the other GL API (EGL for GLX,
  or GLX for EGL: each needs its own 32-bit vendor library from libglvnd, `libEGL_mesa.so.0` or `libGLX_mesa.so.0`),
  Wayland's or X11's driver when the other display is there, and a window with no depth and stencil (the back buffer
  has its own). Each context is checked before it's taken: GL ES must answer, and a framebuffer cleared to green must
  read back green (a vendor library with no driver behind it draws nothing). If none works, a message box lists each
  path and why it failed. A context that renders in software (Mesa's llvmpipe, which is what a 32-bit Mesa without its
  DRI drivers falls back to) works but is slow: the start says so, and so does the next selection window.

**The 32-bit drivers**, by distribution (the i386 build's; the x86-64 build needs none of them, below):

| distribution | OpenGL (Mesa: AMD, Intel, nouveau, llvmpipe) | Vulkan |
|---|---|---|
| Debian / Ubuntu (`sudo dpkg --add-architecture i386 && sudo apt update` first) | `libgl1-mesa-dri:i386 libegl-mesa0:i386 libegl1:i386 libgles2:i386` | `mesa-vulkan-drivers:i386 libvulkan1:i386` |
| Fedora | `mesa-dri-drivers.i686 mesa-libEGL.i686 libglvnd-gles.i686` | `mesa-vulkan-drivers.i686 vulkan-loader.i686` |
| Arch (`[multilib]` enabled) | `lib32-mesa lib32-libglvnd` | `lib32-vulkan-icd-loader` and `lib32-vulkan-radeon` (AMD), `lib32-vulkan-intel` (Intel) or `lib32-nvidia-utils` (NVIDIA) |
| NixOS | `hardware.graphics.enable = true;` and `hardware.graphics.enable32Bit = true;` (before 24.11: `hardware.opengl.driSupport32Bit`) | the same |

**NVIDIA's proprietary driver** has its 32-bit libraries in a package of their own, of exactly the 64-bit driver's
version: Ubuntu `libnvidia-gl-<version>:i386` (e.g. `libnvidia-gl-550:i386`), Debian `nvidia-driver-libs:i386` and
`nvidia-vulkan-icd:i386`, Fedora (RPM Fusion) `xorg-x11-drv-nvidia-libs.i686`, Arch `lib32-nvidia-utils`, NixOS
`hardware.graphics.enable32Bit`. Without them libglvnd finds no 32-bit vendor library (EGL: `EGL_BAD_DISPLAY` or
"Could not get EGL display"; GLX: no visual) and the Vulkan loader skips NVIDIA's 64-bit ICD.

**The x86-64 build avoids all of this**: it loads the 64-bit drivers every desktop already has
([x86-64](#x86-64): `-DGTASA_PORT_ARCH=x86_64`, with the 64-bit `-dev` packages).

Other things to try, each an environment variable for one start:

- `SDL_VIDEODRIVER=x11` or `SDL_VIDEODRIVER=wayland`: the other window system (SDL 3 under sdl2-compat prefers
  Wayland); `SDL_VIDEO_X11_FORCE_EGL=1` (or `0`): X11's GL through EGL (or GLX) first.
- `GTASA_RENDERER=gles2` or `vulkan`: the renderer chosen in the selection window first.
- Two GPUs: `DRI_PRIME=1` (Mesa), `__NV_PRIME_RENDER_OFFLOAD=1 __GLX_VENDOR_LIBRARY_NAME=nvidia` (NVIDIA's offload), or
  `GTASA_PORT_VULKAN_DEVICE=<n>` (the Vulkan device's number in `--diagnose`).
- `VK_LOADER_DEBUG=driver` (the Vulkan loader says which ICDs it tried and why it dropped each),
  `EGL_LOG_LEVEL=debug` (Mesa's EGL says what it tried).

For tests: `GTASA_PORT_VULKAN_TEST_MASK` takes a comma-separated list of what the Vulkan devices are taken not to have
(device extension names such as `VK_KHR_push_descriptor`, `dynamicRendering`, `vulkan1.3`, `present`, `devices`), to
start on a driver that lacks it; `GTASA_PORT_GL_ONE_PATH=1` tries only SDL's own GL path; `GTASA_PORT_NO_MESSAGE_BOX=1`
prints the message boxes' text without showing them (a virtual display that nobody answers). A broken system is
simulated with `VK_DRIVER_FILES=/nonexistent` (no ICD), `__EGL_VENDOR_LIBRARY_FILENAMES=/nonexistent` (EGL with no
driver) and `SDL_VIDEO_X11_FORCE_EGL=1` with it (X11's EGL fails, GLX is taken). The CI's render check runs
`--diagnose` after its check ([CI](#ci)).

### If the game crashes

A crash (SIGSEGV, SIGBUS, SIGILL, SIGFPE or SIGABRT) writes a report to `crash-<date>-<time>.txt` in the user folder
(`~/.local/share/gtasa-pc`; on macOS `~/Library/Application Support/gtasa-pc`) and to stderr, and stderr's last lines
say where the file is (#5619). Attach the file to a
[Crash report](https://github.com/Almamu/sa_modern/issues/new?template=crash_report.md) issue. The report has:

- the build (`git describe`: the tag, the commits since it and the commit) and the start's `diagnostics:` line (the
  architecture, SDL's video driver, the renderer and its driver or GPU);
- the signal, what its code says (`no memory at the address`, `an integer divided by zero`...) and the faulting address;
- the game's state: the hang report's line (game state, frame, game time, menu or loading), and in play the player's
  position, the time of day, whether a mission runs and the last one passed, the resolution and the frame rate;
- the crashing thread's backtrace from the instruction that crashed, and every other thread's as the
  [hang report](#if-the-game-hangs) has them, the game's functions named from `gta_sa.symbols.txt`;
- nothing personal: the home folder is written `~`, and no save is read.

How it's made, and its limits:

1. The crashing thread's handler (on an alternate stack, so a stack overflow on the **main** thread is reported too;
   another thread's overflow ends the game with no report) writes a **short report** first, with only what's safe in a
   signal's handler: preformatted text, `open()` and `write()`, no `malloc` or stdio. Its backtrace is raw: the game's
   frames as `gta_sa+<offset>`, the offset's function being the last line of `gta_sa.symbols.txt` at or below it
   (`awk '!/^#/ && strtonum("0x" $1) <= 0x<offset>' gta_sa.symbols.txt | tail -1`); the libraries' as bare
   addresses. The game's state is read after the file has the rest, so a state that faults loses only that line.
2. It then wakes the [hang watchdog's](#if-the-game-hangs) thread, which writes the **full report** above (it isn't
   the crashed thread, so it may use `malloc` and stdio) to `crash-*.txt.part` and renames it over the short one; it
   goes to stderr too. The crashing thread waits up to 20 s for it. If that thread can't (the crash was its own, it
   crashes in turn, a heap so broken that its `malloc` fails, or no answer in 20 s), the short report stays, and
   stderr gets it.
3. The game then ends as it did, with 128 + the signal's number (139 for SIGSEGV). A second thread that crashes
   meanwhile waits for the first report.

macOS has no hang watchdog yet: its report is the short one, its backtrace from `backtrace_symbols_fd` (each frame's
image and nearest exported symbol); the macOS build has no symbols file to name the rest.

**The next start says so, once.** Before the selection window (and before any window on macOS), a crash report newer
than the last one the player was told about opens a message box: where the report is (home folder as `~`), the Crash
report issue's address, and **Open folder** (`xdg-open`, macOS's `open`, on the user folder) and **OK** (Return and
Escape). settings.ini's `CrashReportShown` keeps the newest report's name that was shown; a report is new if its
name, the crash's local date and time, comes after it, and several new ones are said as the newest and a count. A start
with no box to show (the headless build, `GTASA_PORT_NO_MESSAGE_BOX`, `GTASA_HEADLESS_FRAMES`, `GTASA_PORT_TEST_PAD`)
prints the notice on stderr and records nothing, so it never waits and the next real start still says it.
`crash_notice_test` (ctest) checks the record, the names counted, a newer report said again, the opener and the test
runs.

To check it: `GTASA_PORT_CRASH_TEST=main` writes through a null pointer on the main thread once the game plays
(`GS_PLAYING_GAME`), and `GTASA_PORT_CRASH_TEST=worker` does on a thread of its own (named `CrashTest`); each report
names `CrashTestOnMainThread()` or `CrashTestWorker(void*)` as frame #0. `ctest` runs `crash_report_test`, which does
the same with the two files as they are (a crash on the main thread, on a worker, by `abort()`, one with no watchdog
for the short report, and a run that doesn't crash, which writes nothing).

### If the game hangs

A game that stops (the picture frozen, the desktop saying "gta_sa is not responding") reports where its threads are
(#4843). A **hang watchdog** thread watches the main thread's progress, a turn of its loop or a frame shown. When there
is none for `GTASA_PORT_HANG_SECONDS` seconds (10 by default; `0` turns the automatic report off), it writes one report
to stderr and to `hang-<date>-<time>.txt` in the user folder (`~/.local/share/gtasa-pc`). If the game goes on after
all, it says `the main thread went on after N s` (a long stall, not a hang). The time the main thread waits for the
user in a modal window (the start-up selection window, a message box such as the renderer's failure note) doesn't
count. The report has:

- the game's state, its frame and game time, and how long ago the main thread last made progress;
- for each thread: its name, its state and the CPU it used while the report was made (a thread that spins shows ~100%),
  the system call it's in (a futex wait on a mutex names the thread holding it), what it waits on in the port's own
  waits (the render queue's flush or finish and its sleep, the GPU's fence, the swapchain's image and the present, the
  CD stream, the Win32 layer's semaphores, critical sections and threads), and its backtrace with the game's functions
  named from `gta_sa.symbols.txt` ([Modding: the symbols file](#modding-the-symbols-file)). The drivers' and OpenAL's
  own threads may block signals, and then have no backtrace, only their system call.

`kill -QUIT <pid>` (or `kill -USR1 <pid>`) asks for the same report at any time, and the game goes on. Once the
game's `main` has returned, no report is made: `exit()` frees what a report reads (#4427, tsanC), so a hang in the
libraries' own teardown after that has none. If the game hangs:

1. Leave it hung. Don't close or kill it yet.
2. Wait 10 s for the automatic report, or run `kill -QUIT $(pidof gta_sa)`, and attach the `hang-*.txt` file from the
   user folder (or the end of stderr) to an issue, with the game's log if you ran it with `GTASA_PORT_TRACE=1
   GTASA_PORT_RATE=1`.
3. For more, attach a debugger before you kill it: `sudo gdb -p $(pidof gta_sa) -batch -ex "thread apply all bt"`
   (`sudo`, because most distributions' Yama `ptrace_scope` of 1 only lets a parent attach). A RelWithDebInfo build
   (`-DCMAKE_BUILD_TYPE=RelWithDebInfo` at the configure) has its line numbers.

## Where it stands (2026-11-30, phase 1: the platform layer, first link)

`port/linux/CMakeLists.txt` compiles every unit of `src/` except the platform units, which are replaced as a whole and
listed in `port/linux/platform-units.cmake`, and **links them into `gta_sa`**, an i386 ELF executable:

- `gtasa_game` and `gtasa_renderware`, from `src/`;
- `gtasa_thirdparty`: libjpeg 6b, zlib 1.1.3 and libpng 1.0.12 from `thirdparty/`, with the game's patches applied: the
  files the matching build compiles (`thirdparty/prepared/`'s copies for libjpeg and libpng, #4817), which
  `port/linux/tools/thirdparty.py` writes out with the port's `pngrwreal.h` at configure time;
- `gtasa_platform`, the port's own code: `port/linux/platform/` (phase 1) and `port/linux/stubs/` (phases 2-5).

Built with the headless window layer, it **runs on the game's files**: it starts, shows the start-up splashes, skips
the movies, loads the game's data (`GS_INIT_ONCE`: every .dat, .ide, .ipl, IMG directory, text, decision maker and audio
bank list, through the RenderWare core with a device that draws nothing), and runs the front end's frames, then quits
when `GTASA_HEADLESS_FRAMES` frames have passed. With `GTASA_PORT_PLAY` set it leaves the menu at once, as "start game"
does: it loads the level (`CGame::Initialise`: the map's IDEs and IPLs, the streaming, the script) and **runs the game's
own frames** (`GS_PLAYING_GAME`). Measured: 3,000 frames of the front end, and 3,000 frames into a new game, each exit 0.

**With SDL2** (#4448) it links against the nix shell's i686 SDL2 (sdl2-compat 2.32 over SDL3) and runs in a window:
measured on Xvfb (`port/linux/tools/xvfb-check.py`), the window opens, the event loop runs, the video modes come from
SDL2, the game reaches the front end (a blank window: the renderer is phase 2), keys reach the menu (Return on "Start
Game", "New Game" starts a game), and closing the window (Alt+F4 through a window manager, or SIGTERM, both SDL's quit
event) ends it with exit 0. Started from the menu, the game then crashed in its first population update
(`CPopulation::GeneratePedsAtAttractors`, #4569): glibc's `rand` goes past MSVC's 0x7fff, and
`CEntity::GetRandom2dEffect` picked past its candidates. The port has MSVC's `rand` now (#4578). `GTASA_PORT_PLAY`
seemed to start the game without the crash only because it left the menu without ending the menu's user pause: the
game's clock stood still behind a dark screen. It ends it now, as the menu does.

**With GL ES 2** (#4449) the SDL2 build draws: RWMBR's GL ES 2 driver from Android (`port/linux/renderer/`) is
RenderWare's device, on PC's RenderWare 3.6 core, and the front end shows as on PC (the splashes, the main menu with
its fonts and textures from PC's TXDs, the loading screen). Measured on Xvfb with Mesa's llvmpipe (GL ES 3.2): the
800x600 back buffer windowed, and scaled with its aspect into a 1280x1024 full-screen window; `GTASA_PORT_PLAY` loads
and runs into the game (state 9) and exits 0.

**The 3D world draws** (#4578): RenderWare's default world-sector and atomic pipelines, lights and Im3D are RWMBR's
OpenGL ones, so the map, the vehicles, the sky and the intro's cutscene draw in game. **Skinned models and matfx
draw** (#4450): the peds and CJ whole, with his arms and the skin the clothes builder blends. **PC's building,
day/night building and car pipelines** (#4451) are PC's code on RWMBR's node: the day/night colours blended on the
CPU, the env maps and the cars' specular light. See [The renderer](#the-renderer-portlinuxrenderer).

**Sound plays** (#4454): PC's audio device units are compiled as they are, on a DirectSound subset over OpenAL Soft
(`port/linux/audio/`). Rendered to a wave file on a `GTASA_PORT_PLAY` run, the intro's cutscenes (PROLOG1's and
PROLOG3's tracks) play with their speech and music, the stream alone at -17 to -40 dB RMS a second, and the
sound effects come in after them. See [Audio](#audio-portlinuxaudio).

`port/linux/tools/compile-report.py` compiles every unit with its own command, platform units included:

| compiler (`-m32`) | port units | platform units (to be replaced) | all of src/ | links |
|---|---|---|---|---|
| clang 21 | **428 of 428** | 3 of 43 | 431 of 471 | yes |
| gcc 16 | **422 of 426** (before #4451's StencilShadows.cpp) | 0 of 44 | 422 of 470 | not tried |

The four that gcc refuses come through `TaskSeekEntity.h`, whose templates name `CPedGroups` and `CTaskSimpleStandStill`
before any header declares them. cl 13 and clang's `-fdelayed-template-parsing` parse a template body at its
instantiation; gcc's `-Wno-template-body` isn't enough, because an erroneous template can't be instantiated. The
headers it would take to fix are count-fragile (EventHandler.cpp 4c2610, train.cpp 6f8170), so clang is the port's
compiler.

### What phase 1 changed in src/

Seven units, each a preprocessor guard on a DirectX SDK include, with the matching builds byte for byte the same (both
exes, the normal sha256, try-func, the non-matching link, LINK 7's check, the count windows):

- `Building.cpp`, `carctrl.cpp`, `conversations.cpp`, `gamelogic.cpp`: their DirectX headers are there only for where
  the matching build places the GUIDs, so they're left out under `PLATFORM_LINUX` (`conversations.cpp`'s `GUID_NULL`
  with them);
- `Core/Main.cpp` takes the port's `<d3d9.h>` stand-in for Terminate3D's gamma ramp (a real one since #4451:
  [Gamma](#gamma));
- `RwStuff/RwCam.cpp` reads nothing of its `d3d9.h`;
- RenderWare's `src/badevice.c` declares `_rwDeviceGetHandle` itself where it read the D3D9 driver's header.

Since then (phase 2): `Renderer/StencilShadows.cpp` (#4451) leaves out its d3d8.h GUIDs the same way, and under
`GTA_PORT` with gcc or clang takes the address of its inline `AreStencilShadowsEnabled`, so the compiler emits the
out-of-line copy that Shadows.cpp and specialfx.cpp call (cl's 70f9b0). Phase 3 (#4460): `Audio/AEUserRadioTrackManager.cpp`
leaves out its shell and Windows Media headers and its shortcut reader under `PLATFORM_LINUX`, declares
`CAudioFileWindowsMedia`'s members for the port's decoder there, and tests its tracks files' `FILE *` for NULL under
`GTA_PORT` ([User tracks](#user-tracks)); `Audio/AudioFileQT.h` gives `CAudioFileQT` the port decoder's pointer in
place of QuickTime's members.
`ModelInfo/ClumpModelInfo.cpp` (#4843) sets a skinned clump's blend frames' rotations back to the identity under
`GTA_PORT` after `RtAnimInterpolatorSetCurrentAnim`: that writes RenderWare's two key frame pointers at each
interpolated frame's start, which is `q`'s x and y in the animation blending's header-less frames. PC's low heap
addresses are tiny floats there; the i386 heap's (0x5d000000 and up, 1e18 to 1e24 as floats) made a new ped's first
hierarchy matrices NaN, `CPedIK::PointGunInDirection` reads a not yet drawn cop's spine matrix, and its torso, head and
hands went NaN.

Pad.cpp, ControllerConfig.cpp and Frontend_PC.cpp compile with no change: the port's `prerelease/dinput.h` declares
the DirectInput 8 subset PC's input code calls, which the platform layer implements ([Input](#input)), and its
`windows.h` declares the three user32 cursor calls the PC menu makes (`ClientToScreen`, `SetCursorPos`, `ShowCursor`).

### The platform layer (`port/linux/platform/`)

| file | in place of | what it does |
|---|---|---|
| `osw_linux.cpp` | `win/osw.cpp` | `main` and WinMain's state machine as it is (splashes, movies, front end, game, restart), the `ps*` functions, video modes and psSelectDevice, MainWndProc's focus, keys and mouse, `gtaTranslateShiftKey`, InitUserDirectories, CGamma, and osw.cpp's DirectInput code as it is (the mouse, `diPadInit`, `CapturePad`: [Input](#input)) and its movie player as it is (`CreateVideoPlayer`, `videoPlayerEvent` and the rest, the movie states, the pause on focus: [Movies](#movies-portlinuxmovie)). A crash prints the game state and a backtrace |
| `window_sdl2.cpp`, `window_null.cpp` | the Win32 window, DirectDraw's modes, the input devices | `platform.h`'s window layer: SDL2's window, events, keys (gtaTranslateKey's mapping), [video modes](#video-modes), cursor and relative mouse, the test pads; or headless |
| `pads_sdl2.cpp`, `pads.h` | the pads | SDL2's game controllers and joysticks in PC's DirectInput pad layout, their hot-plug events and rumble; the Windows exes compile it too (#5638) ([Input](#input)) |
| `dinput_port.cpp`, `dinput_pads.cpp` | DirectInput 8 | the mouse and pad devices osw.cpp's code creates, on the window layer's and `pads.h`'s; `dinput_pads.cpp`'s pads are the Windows exes' too ([Input](#input)) |
| `paths.cpp` | the install folder, "My Documents" | the [data and user folders](#folders) |
| `settings.cpp` | the registry | osw.cpp's registry values by name, in `sa.ini` ([docs/settings.md](settings.md), #5664; `settings.ini` before, now read only for the import) |
| `cdstream_linux.cpp` | `IOP/cdstream/eecdstream_osw.cpp` | the CD stream on one pthread reader with `pread`, PC's queue and channels; `CdStreamSync` waits on a condition, so it can't miss a read's end as PC's semaphore can (the loading-screen stall under wine) |
| `win32.cpp` | kernel32 | the Win32 subset (with `MultiByteToWideChar` for the movies' names): a thread procedure may be WINAPI or cdecl (`CAESmoothFadeThread::SmoothFadeProc` is cast to `LPTHREAD_START_ROUTINE`), `SuspendThread` stops a thread at its next `Sleep` (`CAEStreamThread::Pause`), a thread is a detached pthread whose stack goes when it ends, as Windows', whether or not its handle is closed (#4427: the user track scan never closes its thread's handle, and each scan kept 8 MB mapped), game paths are resolved without case for `fopen`, `chdir`, `mkdir` and `CreateFileA`, a component's trailing spaces and dots dropped as Win32 drops them, and a text-mode `fopen` drops CR LF's CR as MSVC's CRT does (the game's parsers test lines for `"\n"`); a file call given `INVALID_HANDLE_VALUE`, NULL, a closed handle or another kind of handle fails with `ERROR_INVALID_HANDLE` as Windows does (live handles are listed; #4758: `ReadTrackHeader` reads from a failed open), tested by `ctest --test-dir build/linux` (`tests/win32_handles.cpp`); `GTASA_PORT_TRACE` logs each failed `CreateFileA` |
| `hang_watchdog.cpp` | (Windows' "not responding" and a debugger) | the [hang watchdog](#if-the-game-hangs): a report of every thread's backtrace and wait when the main thread makes no progress for 10 s, or on SIGQUIT/SIGUSR1 (#4843) |
| `aliases.cpp` | `config/aliases/` (until #4873) | functions the matching build links to another's code: `CMessages::AddMessage`'s GxtChar overload (`CAEMP3BankLoader`'s constructor and destructor until #4819, `CPed::GetWantedLevel` until #5305) |

What stands for phases 2-5 (`port/linux/stubs/`), each behind the interface its phase replaces:

- `render_null.cpp`: without GL ES 2 (the headless build, or `-DGTASA_PORT_RENDERER=null`), `_rwDeviceGetHandle`'s
  RenderWare device that draws nothing (rasters with memory, native textures read past as named textures of their
  size, 32-bit, whose memory is made at their first lock, `RwCameraShowRaster` ends the frame there), with empty pipeline nodes and no lights. For both renderers: the video
  modes from the window layer, and the D3D9 driver's and plugins' entry points (anisot, native geometry; matfx and
  skin2 only without GL ES 2) and the game's D3D9 units (TexturePool; Pipes/MBR and `CClouds::RenderHorizon`, which
  PC keeps in CustomCarEnvMapPipeline.cpp, only without GL ES 2: `renderer/pipes/` has them, #4451), and
  `RwD3D9SetStencilClear` (RWMBR's stencil clear value with GL ES 2, nothing without);
- `audio_null.cpp`: only without OpenAL (`-DGTASA_PORT_AUDIO=null`, or no i386 OpenAL Soft 1.21 found; else see
  [Audio](#audio-portlinuxaudio)): `CAEAudioHardware` with 48 silent channels, so the audio engine's clients
  initialise as on PC. A track goes through the stream thread's states (ready, its play time, stopped) and each sound
  is a second long and doesn't loop, as the ambience's, the cutscenes' and the sound manager's waits and play times
  need (#4578: the game's first frames hung in `StopAmbienceTrack`, then divided by a 0 length);
- `usertracks_null.cpp`: only without FFmpeg (`-DGTASA_PORT_USERTRACKS=null`, or no i386 FFmpeg found; else see
  [User tracks](#user-tracks)): `CUserTracksStuff` with no tracks, for both audio devices;
- `movie_null.cpp`: only without FFmpeg or the GL ES 2 renderer (`-DGTASA_PORT_MOVIES=null`, the null renderer, the
  headless build; else see [Movies](#movies-portlinuxmovie)): DirectShow's `CoCreateInstance` makes no filter graph,
  so `CreateVideoPlayer` returns with no `mediaControl` and the movie states go past both movies;
- `vorbis_null.c`, only when pkg-config finds no i386 libvorbisfile: every Vorbis stream fails to open.

To try it:

```sh
nix-shell nix/linux-port-shell.nix             # NixOS: the i686 toolchain and libraries; elsewhere, Dependencies
cmake -S port/linux -B build/linux             # -DGTASA_PORT_WINDOW=headless for no SDL2
cmake --build build/linux -- -k
python3 port/linux/tools/compile-report.py build/linux
GTASA_HEADLESS_FRAMES=3000 GTASA_PORT_TRACE=1 build/linux/gta_sa --data <the game's folder>   # GTASA_PORT_PLAY=1: into a game
# (a shell whose PKG_CONFIG_PATH already lists x86-64 libraries, devenv's for one, can make pkg-config find a 64-bit
#  libGLESv2: enter with `env -u PKG_CONFIG_PATH nix-shell ...`)
# the SDL2 build on a virtual display: the window, the modes, the states it passed, how it ended (this shell builds
# the port too: it puts Xvfb and the X tools on PATH only, never their x86-64 libraries on the build's paths)
nix-shell nix/linux-port-shell.nix --arg withXvfb true \
  --run 'python3 port/linux/tools/xvfb-check.py build/linux/gta_sa <the game's folder> --windowed'
```

It needs a multilib compiler and the i686 libraries in [Dependencies](#dependencies). RenderWare's public headers are
`src/RenderWare/include`'s ([renderware-headers.md](renderware-headers.md); `GTASA_RW_INCLUDE` to take others). Phase 1 was measured without the nix shell: built with the x86-64 glibc headers and
linked by hand against the i686 runtimes already in the nix store, headless. Since #4448 the shell is the way: it
fetches the i686 clang, glibc and libraries from the nix binary cache, and `cmake` finds SDL2 and the rest through
pkg-config with no toolchain file. `xvfb-check.py` runs the game on Xvfb with `WAYLAND_DISPLAY` dropped and
`SDL_VIDEODRIVER=x11`, so it never opens a window on the desktop, with `ALSOFT_DRIVERS=null` (no sound on the
speakers) unless `--env` sets it, and inside a `bwrap` sandbox with a `/dev` of its own and an empty `/run/udev`, so the
game can't see or open the machine's keyboards, mice and pads (#4644; `--no-sandbox` for a test that needs a real
device; `bwrap` must be on `PATH`) and has no network (#4668). Xvfb itself runs outside the sandbox, always on an
explicit display from :200 up that has no lock file, no socket file and no abstract socket: never a lower number, never
`-displayfd`, and never inside a user namespace, where Xvfb can't tell a live lock's owner from a dead one and would take
over (and unlink the socket of) a desktop's display (#4668: one did, :0); `--wm <a window manager>` for full screen, which needs one to honour
`_NET_WM_STATE_FULLSCREEN`, `--keys` for input through XTEST, `--close wm` for Alt+F4.

### The renderer (`port/linux/renderer/`)

**GL loading (#5726):** `thirdparty/glad` contains a reproducibly generated GLAD 2.0.8 C loader, its license,
extension list and regeneration script. GL ES entry points come from the current SDL context, loaded once after
creation; Windows loads desktop GL through WGL with the same table. Core GL ES is no longer linked from
`libGLESv2`, and there are no per-call lazy GL stubs. Version and extension flags come from GLAD. The driver and
SDL's GL/EGL runtime libraries are still needed to create a context; GL/EGL development packages are not needed
to build this backend. The diagnostic probes retain their independent library/context checks.


Android's RWMBR driver (#4449), built when pkg-config finds SDL2 (`GTASA_PORT_RENDERER`: `auto`,
`gles2` or `null`):

- `renderer/RWMBR/SDK/driver/mbr`, `rq`, `rq/es2` and `gl2toes2` are copied from `../gtasa-android/src/RWMBR/SDK`
  (Android's tree at eab64cba3) with their relative layout, so their includes are Android's. The few headers of
  Android's OS layer they include (`OSWrapper/arch64define.h`, `OS_BASE/OS/*.h`, `OS_BASE/LIB/LIBArray.h`) are
  copied too, at the same relative place.
- **RWMBR's core headers are shims.** Each of `RWMBR/SDK/src/*.h`, `src/plcore/*.h` and `os/mbr/ostypes.h` is one
  line including `renderer/rwmbr_pc.h`, which is PC's `rwcore.h` and `rpworld.h` (the SDK's d3d9 ones, as the rest of
  the port uses) plus what RWMBR's core has that PC's doesn't: its ES 2 platform ids, its raster private flags (0 on
  PC, whose game never sets them and whose raster has an 8-bit `privateFlags`) and `RWERROR`. `src/texdb/batexdb.h`
  keeps only the string hash and `TDBArray`: PC has no texture database. `driver/common/palquant.h` maps to PC's public
  `RwPalQuant*`, and `Code/Core/fileMgr.h` to the game's `CFileMgr`.
- **The public headers stay the SDK's d3d9 ones** for this phase: the game reads D3D9's types from them
  (`RwIm2DVertex` is `RwD3D9Vertex`, the pipelines' instancing structures). What that costs the driver is in the copy,
  each marked `PC:`. The default 3D pipelines need no port set of `rpworld.h` (#4578, below).
- **What was changed in the copies** (each marked `PC:`): the device's mode and subsystem requests go to the port's
  window layer first (`bawines2.cpp`: `PortDeviceSystem` in render_null.cpp); `_rwOpenGLOpen` starts the GL context
  and the render queue, which Android's OS layer does before RenderWare opens; `_rwDeviceGetHandle` and
  `_rwDeviceRegisterPlugin` have C linkage for PC's C core; Im2D draws from a copy of the game's D3D9 vertices with red
  and blue swapped (a D3DCOLOR is blue first in memory); rasters follow D3D9's semantics (below); the texture
  database's detail textures and alpha formats are gone (`barstate.cpp`); the driver's memory macros pass RenderWare
  3.6's hint (`barwtyp.h`); `drvmodel.h` takes PC's vertex. #4580 lists the render states.
- **Rasters are D3D9's** (#4579, lx26; `PC:` in `baintogl.cpp`, `baconvgl.cpp`, `basprigl.cpp`, `texcreate.cpp`):
  - the formats and depths are `rwD3D9SetRasterFormat`'s: 8888 (A8R8G8B8) and 888 (X8R8G8B8, no alpha) 32 bits, 565,
    555, 1555 and 4444 16, LUM8 8, a palette's indices 8 (PAL4 is made PAL8) with 256 `RwRGBA` entries
    (`RwRasterLockPalette`). Android's took 8888 and 888 only, and tested 888 as a bit mask that 8888, 565, 4444 and
    LUM8 pass too (so 565 came out 24-bit). #4449/#4450 had made 888 32-bit for the car plates' 4 bytes a pixel;
  - a lock gives D3D9's layout: 8888 and 888 32-bit words, B, G, R, A in memory (Android's were R, G, B, A bytes and a
    packed 24-bit 888), the 16-bit formats D3D9's words (1555 and 4444 with alpha in the top bits), LUM8 a byte. The
    camera's lock turns GL's rows into the back buffer's X8R8G8B8. The unlock converts the locked level to RGBA 8888
    for the upload, every format alike (`OpenGLRasterPixelsToRGBA`), so GL never sees D3D9's layouts;
  - a lock is of one mip level at its size, and the unlock uploads that level (Android's returned level 0's pixels at
    level 0's size for any level and uploaded them as level 0). A texture keeps its level 0 (`rwRASTERMAINTAINCPU`, as
    D3D9's managed textures can be read back: the clothes builder reads the player's TXDs, `CCustomCarPlateMgr` keeps
    its charset locked): set aside while another level is locked, and a TXD's kept pixels are the file's own words,
    before the swap for the upload;
  - an automatic mipmap's levels are made after a write of level 0, from the converted level into buffers of their own.
    Android's loop made each level over the pixels it had just uploaded, which are the kept level 0 here: every later
    lock read the smallest mip as the texture (lx11's note);
  - `RwImageSetFromRaster`, `RwRasterSetFromImage`, `RwRGBAToPixel` and `RwPixelToRGBA` are d3d9convrt.c's
    (`_rwD3D9ImageGetFromRaster`, `_rwD3D9RasterSetFromImage` with its resample and alpha flag, `_rwD3D9RGBToPixel`,
    `_rwD3D9PixelToRGB`), and `RwRasterClear`'s value is such a pixel. Android's read and wrote its own layout (the
    gallery's `CopyCameraRasterScanlineToTexture` packs with `RwRGBAToPixel`, `CShadowCamera::ApplyAlphaMapToRaster`
    and `WriteRaster` go through images);
  - the formats PC's own TXDs use (every TXD under models/ and in the IMGs, 2026-12-01): DXT1 and DXT3 (31,238
    textures), A8R8G8B8 (291) and X8R8G8B8 (1,061), all D3D9's; D3D8 ones only in misc.txd, generic/wheels.txd (DXT1)
    and txd/outro.txd (PAL8), which PC's game doesn't load. The game's own rasters are 888 (the plates), 8888 (the
    roadsigns, the grain, the gallery, copies of TXD textures in the clothes builder and the car dirt) and camera
    textures. Every game-side lock reads and writes the bytes symmetrically (channel by channel, alpha in byte 3), so
    only RenderWare's conversions saw the layout.
- `renderer/glue/rwmbr_os.cpp` is what the driver calls outside itself: Android's `OS_*` (mutexes, semaphores and
  threads on pthreads; the screen), the texture database's hash, `GetMobileEffectSetting` (0: none of Android's
  quality effects), `AllowDistanceFog` (always, as PC), `eglGetProcAddress` (SDL's).
- **The context and the swap.** The window asks for GL ES 2.0 with 24-bit depth and 8-bit stencil (as Android's own
  Linux port does). The render queue draws on its own thread, as on Android (`OS_ThreadMakeCurrent` makes the context
  current there). RenderWare's close (`_rwOpenGLClose`, `PortRendererClose`) drains the queue and stops the thread;
  what RenderWare queues after that runs on the main thread, which takes the context, as the window layer deletes it
  right after `rsRWTERMINATE` (Android's OS layer kills the queue after `rsTERMINATE` and owns its EGL context beyond
  that). The thread used to be still deleting the shutdown's buffers in the deleted context: #4601's crash at the
  close, which looked like one a minute into play because the test runs closed the game then.
- **The back buffer** is the video mode's size, PC's D3D9 back buffer: a framebuffer of that size is what RWMBR's
  "back buffer" target binds. The swap scales it into the window with `glBlitFramebuffer` (GL ES 3.0, which Mesa and
  the desktop drivers give an ES 2.0 request), keeping its aspect with black bars, so a full-screen window's size
  never resizes the game's camera. A mode change resizes it at the next swap. Without ES 3.0 the game draws into the
  window's own framebuffer, unscaled.
- **The camera's copy into a texture is on the GPU** (#4645). `CPostEffects::Render` copies the camera into its front
  buffer every frame (`RwRasterRenderFast`), and Android's driver did it on the CPU (`OpenGLLockAndCopyRasters`): the
  camera read back with one `glReadPixels` a row, each between two flushes of the render queue (1,200 flushes a
  frame at 800x600), then the texture uploaded again. It held the game to 7-8 frames a second whatever the GPU (on an
  RX 5700 XT as on llvmpipe), and with the time step capped at 3 (60 ms) the world ran at under half its speed.
  `basprigl.cpp`'s `OpenGLCopyCameraToTexture` (`PC:`) queues the port's `rqTextureFromBackBuffer` instead, which
  blits the back buffer into the texture, rows flipped as the CPU copy made them, with its clip; D3D9's copy is the
  device's too. Without `glBlitFramebuffer` it falls back to the CPU copy.
- **PC's post effects** (#4453): `CPostEffects::Render` is PC's, compiled as it is: the colour filter (the time
  cycle's two PostFx colours added over the front buffer), the darkness filter, night and infrared vision with their
  grain, the rain's and the script's grain, the heat haze (the stencil test where its mask mode asks), the underwater
  ripple, the speed blur in a car (`SpeedFX`), CCTV, all Im2D passes over the front buffer. A camera texture's default
  format is D3D9's X8R8G8B8 (888 at 32 bits; Android's was 8888), and the copy goes into its render target's own
  texture (`GL_RGB`, `basprigl.cpp`, `PC D3D9:`): the front buffer samples with an alpha of 1, as D3D9's StretchRect
  into an X8R8G8B8 surface leaves it, and it doesn't turn on blending as a texture (`rasExt->alpha` 0), as
  `_rwD3D9RWSetRasterStage` decides. Before, the copy made an 8888 texture of its own, which took the back buffer's
  alpha (translucent pixels, foliage's edges): the colour filter (`rwBLENDSRCALPHA`, texture alpha times the
  colour's) added less there, and a pass with vertex alpha off blended where PC's draws opaque. The CPU copy without
  `glBlitFramebuffer` writes 255 into the X byte. PC's `Radiosity` draws its quads as two-vertex triangle strips, so
  nearly nothing (PC's own, unchanged; `pe_bRadiosity` is off in PC's `stream.ini`).
- **The render queue's thread sleeps until it has work** (#4654): Android's polled its queue with a 30 us sleep
  (`GraphicsThread`); the port's waits on a condition variable (`PortRenderQueueSleep` in `rwmbr_os.cpp`) that the
  main thread signals when it queues a command, flushes, finishes or kills the thread, only while the thread sleeps
  (one atomic read a command otherwise). The shutdown keeps #4634's order: flush, kill (with a wake), join.
- **The swap honours the flip's vsync flag** (#4654): PC's `psCameraShowRaster` passes `rwRASTERFLIPWAITVSYNC` with
  the frame limiter on (and on loading screens), and D3D9's `_rwD3D9RasterShowRaster` resets the device with
  `D3DPRESENT_INTERVAL_ONE` for it. The port's `_rwOpenGLRasterShowRaster` hands the flag to the swap, which sets
  `SDL_GL_SetSwapInterval` on the render queue's thread: adaptive (-1) where the driver has it, else 1; 0 without it.
  Under `GTA_FIXES` the flip in play always has it (below, "The flip never tears").
- **The frame limiter's wait sleeps** (#4654): osw.cpp's loop spins until `1000 / RsGlobal.maxFPS` ms have gone since
  the timer's last update; the port's (`osw_linux.cpp`) sleeps through all but the last millisecond of it.
- **The game's rate and the picture's are apart** since 2026-12-24: 30 steps of the game a second, and the menu's Frame
  Rate for the pictures ([frame-steps.md](frame-steps.md)). Where the points below say frame limit, that's the picture
  rate now; the rates measured before that date are of the game itself.
- **Where the frame rate's ceiling is PC's own** (#4654): `Idle` (53e920) waits until `MIN_FRAME_TIME` (14) ms have
  gone, counted with `CTimer::GetCurrentTimeInMilleseconds`, the time since the timer's last update, against the last
  frame's value of the same: unsigned, a frame shorter than the last one wraps and doesn't wait, the next waits to
  14 ms past its own start. With the limiter off, frames alternate between the frame's own work (about 1 ms on an RX
  5700 XT) and 14 ms: about 130 fps whatever the GPU, half of it spent spinning in `Idle`, and the `timestep 0.700`
  (14 ms) that `GTASA_PORT_RATE` often shows. With the limiter on it makes PC's "30 fps" (`RS_DEFAULT_MAX_FPS`) 25:
  frames of 33 and 47 ms. And `CTimer::UpdateVariables` (5618d0) adds each frame's milliseconds to
  `m_snTimeInMilliseconds` (and the unclipped one) as whole milliseconds, so the clock loses the fraction of each:
  4-5% slow at 130 fps, up to 1% at 25. Both are PC's, on Windows as here, and both are fixed under `GTA_FIXES`. The
  clocks (and the scripts' `TIMERA`/`TIMERB`) keep each frame's fraction for the next (#4937): 1000 ms of game clock a
  real second at every frame limit, where PC's gave 990 at 30 fps, 960 at 60, 979 at 140, 895 at 300 and 697
  uncapped (630 fps). The pacing (the ports' default, #4932, the user's choice on 2026-12-03): Display Setup's "Frame Limiter"
  picks a frame limit (25, 30, 60, 90, 120, 140, 300 fps or uncapped) (the entry shows the number, or `FEM_OFF`), and the main loop starts each frame 1000 /
  limit ms after the one before on `CLOCK_MONOTONIC` (a sleep, then a spin through the last millisecond or two);
  uncapped doesn't wait, nor does `Idle`. gta_sa.set keeps PC's on/off byte (on is 30, off any other limit), and the
  limit itself is settings.ini's `FrameLimit`. The limiter no longer turns vsync on by itself; the flip's vsync is
  chosen from the limit and the display's refresh rate (the next point). The alternation was what the user saw as the camera flickering and lagging:
  `CCam::Process_FollowPed_SA`'s camera trails the player by an amount that depends on the time step, so with time
  steps of 0.05 and 0.75 in turn it was 6 cm nearer and farther every frame. `-DGTASA_FIXES=OFF` gives PC's pacing
  back. `GTASA_PORT_FRAMELIMITER` sets the picture rate for a test (1: 30; 0: unlimited).
- **The flip never tears** (`GTA_FIXES`, 2026-12-05): #4932 asked for vsync only on the loading screens, so in play
  Vulkan presented IMMEDIATE and GL swapped with interval 0, and the picture tore (the user's report: RADV, RX 5700 XT;
  `MESA_VK_WSI_PRESENT_MODE=fifo` stopped it). PC's limiter had its vsync from the flip (`D3DPRESENT_INTERVAL_ONE`).
  Now `osw_linux.cpp`'s `PlayFlipFlags` (and osw.cpp's, for the Windows builds) always passes
  `rwRASTERFLIPWAITVSYNC` in play, and adds the port's `PORT_RASTERFLIPMAILBOX` (platform.h) when the frame limit is
  above the refresh rate of the window's display (`PortWindowRefreshRate`: SDL's current mode of that display, so a
  mode change or a move to another display counts from the next frame; 60 when it isn't known) or uncapped. Movie frames (`movie/dshow_ffmpeg.cpp`) wait for the refresh too.

  | frame limit | Vulkan | GL (Linux, Windows) | Metal | D3D9 (Windows) |
  | --- | --- | --- | --- | --- |
  | at or below the refresh | FIFO (FIFO_RELAXED where there) | interval -1 where there, else 1 | `displaySyncEnabled` | `D3DPRESENT_INTERVAL_ONE` |
  | above it, or uncapped | MAILBOX where there, else as above | as above: capped at the refresh | as above: capped at the refresh | as above: capped at the refresh |
  | loading screens | as at or below | as at or below | as at or below | as at or below |

  IMMEDIATE is never chosen in play, unless the player turns Vertical Sync off ([below](#allow-tearing)). #4932's
  timer pacing is unchanged and still sets each frame's start. With FIFO at a limit equal to the refresh, the two don't alternate
  short and long frames. Measured on RADV against an
  emulated 60 Hz FIFO display (Mesa's software WSI on Xvfb never blocks), 99.7% of the time steps at 60 were within
  0.5 ms of 16.67, as with no vsync. Pacing by the vsync alone (uncapped with FIFO) was worse: presents 0.6 and 33 ms
  apart in bursts (docs/journal/2026-12-05-1624-vsyncA-never-tear-in-game.md). GL has no mailbox,
  and neither does `CAMetalLayer` or RenderWare's D3D9 (no D3D9Ex flip model), so above the refresh they run at the
  refresh. Windows' GL takes `WGL_EXT_swap_control_tear`'s -1 where the driver lists it. `$GTASA_PORT_VSYNC=1` (both
  ports and the Windows builds; a test's) always waits for the refresh (FIFO, never MAILBOX), whatever the menu says;
  anything else is the menu's choice. Its old `0` is the menu's Vertical Sync Off now. `$GTASA_PORT_TRACE` prints `the flip in play,
  frame limit N, refresh N Hz: vsync` (or `vsync, mailbox`) when it changes, Vulkan's `present mode ...` with the
  driver's modes at each swapchain, GL's `swap interval N`, Metal's `displaySyncEnabled`. Without `GTA_FIXES` the flip
  is PC's.
- <a id="allow-tearing"></a>**Vertical Sync** (#5486, a player's request; the menu row the user's, 2026-12-10):
  Display Setup > Advanced's **Vertical Sync** row, in PC's Widescreen row's old place (#5554), On or Off. On, the
  default, is the choice above. Off lets the flip in play tear, for the least input latency: `PlayFlipFlags` passes no
  `rwRASTERFLIPWAITVSYNC` at any frame limit and refresh rate. That's Vulkan's IMMEDIATE (where the driver hasn't it,
  MAILBOX, then FIFO_RELAXED, then FIFO), GL's swap interval 0 (Linux, macOS and Windows), Metal's
  `displaySyncEnabled` NO and D3D9's `D3DPRESENT_INTERVAL_IMMEDIATE`. The row's label is the GXT key `FED_VSY`, in all
  five languages (sa_data_files' texts, shipped with the releases); a game folder with PC's own .gxt files shows no
  label for it.
  - **At once:** `PlayFlipFlags` reads the row at every flip, and every renderer follows the flip's flags at each
    present: Vulkan makes a new swapchain with the new present mode, GL sets its swap interval at the next swap,
    Metal sets `displaySyncEnabled`, RenderWare's D3D9 driver resets its device with the new interval (as it does
    where a loading screen ends). No restart, on any renderer.
  - **Saved** where #5524 kept it, beside the Frame Limiter's `FrameLimit`: settings.ini's `[GTA:San Andreas]`
    `AllowTearing` (the Windows builds' registry value, a string or a DWORD), `1` for Off, `0` (or anything but `1`, or
    no key) for On; a user folder (or registry) without the key gets `AllowTearing=0` written at the start. So an older
    `AllowTearing=1` reads as Off, and an older exe reads the menu's choice. gta_sa.set keeps PC's 2900 bytes: its
    ignored Widescreen byte stays as it is, since a PC-saved .set has 0 or 1 there by PC's meaning, not this row's.
  - Display Setup's Restore Defaults sets it On.

  Unchanged with it Off:
  - the frame limit, which #4932's timer still keeps (`WaitForFrameLimit`): uncapped is the way to the most frames;
  - the loading screens and the movies, which still wait for the refresh as PC's did. D3D9 resets its device where a
    loading screen ends, as PC's did with its frame limiter off, and Vulkan makes a new swapchain there.

  Whether it tears where it's seen is the window system's: a composited window (Xwayland, a desktop compositor, DWM
  with a window) may still show whole frames; a full-screen window the compositor passes through, or an exclusive
  one, tears. The trace says `the flip in play, frame limit N, refresh N Hz: no vsync (Vertical Sync off)` on Linux
  and macOS, `the flip in play, frame limit N: no vsync (Vertical Sync off)` on Windows (each when the flags change),
  and Vulkan's `present mode IMMEDIATE (the flip: no vsync; ...)`. With [Frame Pacing](#frame-pacing), a limit below
  the refresh is kept by the display where the driver has `VK_EXT_present_timing`.
- <a id="frame-pacing"></a>**Frame Pacing** (#5588, its first part; off by default, no menu row): settings.ini's
  `[GTA:San Andreas]` `FramePacing=1` (the Windows builds' registry value `FramePacing`, a string or a DWORD; a user
  folder or registry without it gets `FramePacing=0` written at the start; `$GTASA_PORT_FRAME_PACING=0` or `1`
  overrides it for a test). With vsync, a frame limit at or below the refresh presents in a queue (Vulkan's FIFO or
  FIFO_RELAXED): the game can run up to the swapchain's images ahead of the display, so what's shown is a few refreshes
  old, more so when the display is a little slower than the limit (59.94 Hz at 60, [above](#allow-tearing)'s table's
  "up to 3 frames"). With Frame Pacing on, where the Vulkan device has `VK_KHR_present_id` and `VK_KHR_present_wait`
  (RADV, NVIDIA's and others; not lavapipe), such a frame waits until the one before it is on screen:
  - the Vulkan backend gives each present an id (`RQVKDevice.cpp`'s `Present`) and, for a paced swap, waits on the
    render queue's thread with `vkWaitForPresentKHR` until it's shown (the swapchain stays that thread's alone);
  - `WaitForFrameLimit` (`osw_linux.cpp`, and `osw.cpp` for the Windows builds with RWMBR's renderers) waits for that
    before the next frame's work (`glue/rwmbr_os.cpp`'s `PortRendererWaitForPresent`), so the game reads its clock and
    the pad as the last frame is shown, one refresh before the next one is;
  - at a limit of the refresh the display is the clock and #4932's timer doesn't wait too (the two would drift past
    each other); below it, only a limit that is the refresh over a whole number (30 at 60 Hz, 72 at 144) is paced:
    the timer keeps the limit, and the wait starts each frame just after a refresh, unless the device also has
    `VK_EXT_present_timing` (next point). <a id="frame-pacing-limits"></a>Any other limit below the refresh (140 at
    144 or 165 Hz, 120 or 100 at 144, 25 or 45 at 60) isn't paced at all, as with the setting off (#5588's report,
    [measured below](#frame-pacing-high-refresh)): its frames never queue up (the game makes fewer than the display
    shows), so the wait gains nothing there, and it costs whole refreshes. Waiting for the last frame means the next
    one starts only once that one is on screen, and must then be drawn, presented and composited within one refresh;
    one that isn't is shown a refresh later, so a frame that takes most of a refresh drops the game to between the
    limit and half the refresh (72 to 87 fps at 140 on 144 Hz here). The rule is the glue's (`PacedLimit`, with the
    refresh `WaitForFrameLimit` passes: SDL's, Windows' `EnumDisplaySettings`; within 2% of a whole number);
  - <a id="frame-pacing-lag"></a>**a frame that can't make its refresh** (a paced limit): after each wait the glue
    (`KeepLag`) checks whether the frame was shown one refresh after its slot (one refresh after the last frame, or
    the limit's period below the refresh; one shown later still is the game's own hitch, which isn't counted). Four
    such frames within 64 mean this machine can't draw a
    frame within one refresh, as a high-refresh display easily asks (6.9 ms at 144 Hz, 6.1 at 165, and the compositor
    takes its part of that): the next frames then start once the frame before last is on screen (lag 1), with the last
    one queued, so one frame is drawn while the other waits for its refresh, as with the setting off. The Vulkan
    backend then waits for the swapchain's previous present instead of the one it just made. Each frame is still
    shown at most one refresh later than at lag 0, not after the swapchain's whole queue. Lag 0 is tried again after
    1024 paced frames (7 s at 144 Hz), the hold doubling to 16384 (about 2 minutes) each time it fails again within
    64 frames; a new limit or refresh starts at lag 0. A timed present (next point) keeps lag 0. The trace says
    `port: Frame Pacing: 4 of 9 frames missed their slot at 0 fps, 144 Hz: one frame queued for the next 1024` when
    it changes;
  - <a id="frame-pacing-present-timing"></a>**below the refresh, with `VK_EXT_present_timing`** (#5588's second
    part; RADV has it, revision 3): where the device has it with relative target times (with the extensions it needs,
    `VK_KHR_present_id2` and `VK_KHR_calibrated_timestamps`, and the instance's `VK_KHR_get_surface_capabilities2`)
    and the window's surface takes them, a paced swap whose frame limit is the refresh over a whole number (30 at
    60 Hz, 60 at 120) asks to be shown that many refreshes after the frame before
    (`VK_PRESENT_TIMING_INFO_PRESENT_AT_RELATIVE_TIME_BIT_EXT` with `..._NEAREST_REFRESH_CYCLE_BIT_EXT`): 2 at 30 on
    60 Hz, so frames land on every 2nd refresh of the display's own clock, and on a display a little off 60 Hz
    (59.94) the game runs at half its refresh rather than drifting past it.
    - The refresh is the swapchain's (`vkGetSwapchainTimingPropertiesEXT`); within 2% of a whole number is near
      enough (Xwayland's is RandR's, which can be a little off the compositor's). A limit that isn't a whole number
      of refreshes (25 or 45 at 60 Hz) can't be shown evenly on that display, and isn't paced (above).
    - The swapchain (FIFO, FIFO_RELAXED) is made with `VK_SWAPCHAIN_CREATE_PRESENT_TIMING_BIT_EXT` once a paced
      present has been seen on screen (it's made again then): Mesa 26.2's X11 swapchain made with it divides by its
      display's RandR refresh, which Xvfb gives as 0 (SIGFPE), and there no present wait comes back anyway.
    - The display then keeps the limit (`PortRendererWaitForPresent` gives 2), and #4932's timer only bounds it, 2%
      short of the limit's period: on a display that keeps its refresh it never holds a frame back, and on one that
      doesn't (a variable refresh, or a compositor that draws when asked, as this KWin did for the first seconds of
      play) the limit still holds. Mesa's X11 relative times count from the last frame's completion, pulled half a
      refresh early to land on the nearest one, so without a grid they'd show a frame every 1.5 refreshes (40 fps).
    - To keep the time from a frame's start to its showing short, the render queue's thread holds the next frame
      back, after the one before is shown, until its slot less half a refresh and the slowest of the last 16 frames'
      work (from a frame's start to its present call); a frame slower than that (a streaming hitch) shows a refresh
      later.
    - Without a refresh known, with a variable one the driver reports (VRR), or without the extension (in the driver,
      or in the Vulkan headers built against: Ubuntu 24.04's 1.3.275 is older), the swap is paced as in the last
      point. The trace says `renderer: Vulkan VK_EXT_present_timing (frame pacing below the
      refresh) enabled` (or `not there`) as the device opens.
  - a mailbox present (a limit above the refresh, uncapped) or Vertical Sync Off isn't paced: it already shows the
    newest frame. GL, Metal and D3D9 aren't paced either (the request's other parts).
  - A wait gives up after 100 ms; three in a row (a window system that never says, as Mesa's software path on Xvfb)
    turn pacing off until the next swapchain, with `renderer: Vulkan: no present wait came back in 100 ms, three in a
    row: frame pacing off until the next swapchain`. The trace says `renderer: Vulkan VK_KHR_present_wait (frame
    pacing) enabled` (or `not there`) as the device opens.
  - **Measured** (#5588's PR: the x86-64 port, RADV on an RX 9060 XT, on a private headless KWin with a rootful
    Xwayland, 60 Hz, which SDL reports as 59): frame times (frame start to frame start) and the time from a frame's
    start to its present being reported complete, the last 15 s of play in a new game:

    | case | `FramePacing=0` (today): frame time sd / p99, start to on screen | `FramePacing=1` |
    | --- | --- | --- |
    | limit 60, vsync (`GTASA_PORT_VSYNC=1`: FIFO_RELAXED) | 0.44 / 16.67 ms, 61.1 ms (p99 73.2) | 0.13 / 16.94 ms, 16.6 ms (p99 16.9) |
    | limit 30 (FIFO_RELAXED) | 0.00 / 33.33 ms, (the queue doesn't fill) | 0.00 / 33.34 ms, 16.7 ms (p99 17.1) |
    | uncapped, vsync only (`GTASA_PORT_VSYNC=1`: FIFO) | 0.45 / 17.91 ms, 97.6 ms (p99 98.2) | 0.11 / 17.08 ms, 16.6 ms (p99 17.0) |
    | uncapped (MAILBOX) | not paced | not paced |

    Where the game runs ahead of a FIFO display (a limit at the refresh, or vsync alone) the queue held 3.7 and 5.9
    refreshes of frames; paced, each frame is on screen one refresh after it starts. Not measured here: a real monitor
    (scanout, VRR), Windows' Vulkan and other drivers.
  - **Measured, below the refresh** (`VK_EXT_present_timing`'s PR, the same setup; the private KWin's virtual output
    at 60.00 Hz and, through a custom mode, 59.87 Hz, a display a little off 60; two runs a case, the last 40 s of a
    new game, its streaming hitches included). On Xwayland the driver offers relative times only, reports the
    request's dequeue (no first-pixel time), and takes its refresh from RandR (59.375 Hz here, whatever the output's
    mode). On-screen intervals at a limit of 30, counted in refreshes, and the mean time from a frame's start to its
    showing:

    | case | `FramePacing=1`, present_wait only (#5637) | with `VK_EXT_present_timing` |
    | --- | --- | --- |
    | 60.00 Hz: intervals not 2 refreshes (of the 1s) | 20 (12), 13 (8) of ~1183 | 7 (3), 6 (1) of ~1182 |
    | 59.87 Hz | 27 (17), 37 (22) | 4 (1), 6 (1) |
    | 59.87 Hz, the last 20 s only | 11 (7), 11 (7) of 584 | 0, 0 of 583 |
    | frame start to on screen, 60.00 / 59.87 Hz | 13.9-14.0 / 9.0-9.2 ms | 10.8-11.9 / 11.9-12.6 ms |

    With the timer, frames catch up after a hitch (a frame shown for 1 refresh), and on a display slower than 60 Hz
    they drift past its refresh (a 1 and a 3 together, 11 of them in 20 s at 59.87 Hz, in bursts while the timer's
    phase is near a refresh). Timed, each frame is shown 2 refreshes after the one before (29.9 fps at 59.87 Hz); what
    is left is the game's own hitches (the 3s and longer) and the frames next to them. `FramePacing=0` showed frames
    about 36 ms after they started at 30. At 45 (set by a scratch build; the menu doesn't offer it), which no 60 Hz
    display can show evenly, a first version that timed it too (1 and 2 refreshes in turn) gained nothing in evenness
    over the timer and ran at 45.3 fps (25 at 25.6), from Xwayland's refresh being a little off: so only whole numbers
    of refreshes are timed.
  - <a id="frame-pacing-high-refresh"></a>**Measured at a high refresh** (#5588's report: 140 on Wayland gave 104 fps
    on average, 72 for the 1% lows, with a jagged line; the x86-64 port, RADV on an RX 9060 XT, nix Mesa 26.2.4, a
    private headless KWin whose virtual output was set to 143.88 and 164.83 Hz with `kscreen-doctor
    output.1.addCustomMode.1920.1080.144000.full`, and its own rootless Xwayland; a new game at 1920x1080, the last
    15 s of 32). `+2 ms` is 2 ms more main-thread work a frame, a scratch hook standing in for a slower machine or a
    busier scene. fps on average / 1% low, from the present-to-present intervals (what MangoHud draws):

    | display, SDL driver | limit | work | `FramePacing=0` | `=1` before | `=1` now |
    | --- | --- | --- | --- | --- | --- |
    | 144 Hz, Wayland | 140 | +2 ms | 140 / 103 | 84 / 62 | 140 / 111 |
    | 144 Hz, Wayland | 120 | +2 ms | 120 / 92 | 74 / 59 | 120 / 102 |
    | 144 Hz, Wayland | 144 | +2 ms | 144 / 119 | 73 / 59 | 144 / 95 |
    | 144 Hz, Wayland | uncapped, vsync | +2 ms | 144 / 138 | 123 / 68 | 144 / 98 |
    | 144 Hz, X11 | 140 | +2 ms | 140 / 116 | 140 / 87 | 140 / 113 |
    | 165 Hz, Wayland | 140 | the game's | 140 / 114 | 128 / 79 | 140 / 111 |
    | 165 Hz, Wayland | 165 | +2 ms | 165 / 129 | 82 / 70 | 164 / 101 |
    | 165 Hz, Wayland | uncapped, vsync | the game's | 165 / 159 | 148 / 80 | 164 / 94 |
    | 165 Hz, X11 | 140 | +2 ms | 140 / 116 | 132 / 91 | 140 / 113 |

    Below the refresh, `=1` is now `=0`. At the refresh and uncapped it keeps the setting's point: a frame is on
    screen 1 refresh after it starts where it can be (6.9 ms at 144 Hz), or 2 at lag 1 (13.9 ms at 144 Hz, 12.1 at
    165), against 23-47 ms with `=0`; its 1% lows are lower than `=0`'s by the frames each change of lag costs (lag 0
    tried again, four late frames, after 1024 paced ones and then after doubling holds). At 60 Hz, a frame is on screen
    16.7 ms after it starts at a limit of 60 (`=0`: 52 ms), uncapped with vsync (`=0`: 115 ms) and at 30, as
    before. Not tested: a real monitor's scanout,
    VRR (KWin's virtual output says `Vrr: incapable`), Mesa 26.3's Wayland `VK_EXT_present_timing`, NVIDIA, Intel and
    Windows. Two notes on the setup: the rootful Xwayland of the measurements above (#5637, #5646) tells SDL 59 Hz
    whatever the output's mode, and SDL's Wayland driver on KWin is the one these numbers drop furthest on (the
    present is on screen at KWin's presentation feedback, later than Xwayland's), which is the reporter's likely one.
- `GTASA_PORT_RATE=1` prints, once a real second in play, the frame rate and how far the game's clock went
  (`CTimer::m_snTimeInMilliseconds`, clipped and unclipped) and the time step: a low frame rate and a slow clock look
  alike in play. Also the frames by length (under 2 ms, 2-14 ms, 14 ms or longer: `Idle`'s wait above) and the render
  queue's second (`rq:`): flushes and finishes, the main thread's wait on them, and the queue's thread's drawing, swap
  and idle time. `GTASA_PORT_FRAMELIMITER=0` or `1` sets the menu's frame limiter for a test run. Since #4681 it
  also prints each frame of 100 ms or longer (real time: the time step is 0 in the menu and clipped in play), with
  what the main thread waited on in it: the render queue (flushes, finishes) and the CD stream (`CdStreamSync`, and
  the reads asked for). And time with the window away is said as such (`rate: the window was away 4.5 s`), with the
  second it fell in started again: osw.cpp's loop draws nothing while the window hasn't the focus (WinMain's
  `Sleep(100)` a turn), and the game opens its menu when it's back (`CGame::InitAfterLostFocus`), so before #4681
  that time came out as a "second" of a few frames with the game clock stopped: the user's 7.6, 6.5, 1.6, 33 and
  2.2 fps lines. `GTASA_PORT_TRACE` prints the focus changes (`SDL2: focus lost`, `gained`).
- `GTASA_PORT_SCREENSHOT=<frame>:<file.ppm>` writes that frame's back buffer (counted in swaps) as a PPM, for checks
  on a virtual display; `<frame>,<frame>...:<file-%d.ppm>` writes several, the frame's number in each name. A test
  pad file's `screenshot <file.ppm>` line writes the next frame's (#4681), and `screenshots <n> <file-%d.ppm>` the next
  n, one after the other. A relative name is from the folder the game
  was started in, as a command's file is (#4427, roA: before, it was the data folder's, which a package's is
  read-only), taken once (the render thread writes them; the game's thread moves the current folder for its loads);
  so is `GTASA_PORT_VULKAN_SHADER_LOG`'s and `GTASA_PORT_SELECT_SHOT`'s. A frame that can't be written says so on
  stderr. With `GTASA_PORT_SCREENSHOT_WINDOW` set
  they're of the window instead, as it's shown: scaled, and through the [gamma ramp](#gamma). SDL's `offscreen`
  driver keeps the EGL surface of the size the window was made at, so on it the window is made at the desktop's size
  (1024x768, the largest mode) and then sized as asked: the whole window is read back in any mode (#4701).
- <a id="gamma"></a>**PC's gamma ramp** (#4451, lx28). PC's brightness slider is the D3D9 device's gamma ramp:
  `CGamma::setGamma` (osw.cpp, PC's code in `osw_linux.cpp`) fills each channel with `pow((i + 1) / 256, 1.2 - 0.7 *
  brightness / 512)` and calls `SetGammaRamp`, and `Terminate3D` (Main.cpp) puts the ramp it saved back. The adapter
  applies it to what it scans out, so every frame a PC player sees went through it: at the slider's default (256) the
  exponent is 0.85, which lifts the darks (64 shows as 80). `RwD3D9GetCurrentD3DDevice` gives the port's device
  (`render_null.cpp`, through the stand-in `<d3d9.h>`'s two ramp methods), and its ramp is applied as the swap puts
  the back buffer in the window (`rwmbr_os.cpp`): the back buffer is blitted into a texture, which is drawn to the
  window's rectangle through the ramp's 256-entry table, with the render queue's GL state put back after. The identity
  ramp keeps the plain blit. The back buffer itself is never changed, so the post effects' copies and
  `GTASA_PORT_SCREENSHOT`'s frames are as the game drew them, as D3D9's back buffer is. Not taken: D3D9 applies the
  ramp only in full-screen modes (`D3DCAPS2_FULLSCREENGAMMA`), and PC's game has no windowed mode; the port applies
  it to `GTASA_PORT_WINDOWED`'s window too. SDL's own window gamma (`SDL_SetWindowGammaRamp`) works on almost no
  desktop (X11 only with a DirectColor visual, never on Wayland) and would change the whole display's. The null
  renderer has no device, as an adapter without gamma caps: `CGamma::init` turns the ramp off. `GTASA_PORT_PLAY`'s
  menu exit sets the ramp as the menu's own exit does.
- <a id="antialiasing"></a>**PC's Antialiasing, and the port's 8x, 16x and FXAA** (#4941, aa1). PC's Display Setup >
  Advanced > Antialiasing is the D3D9 device's multisampling (`d3d9device.c`): a level is a sample count
  (`D3DMULTISAMPLE_2_SAMPLES` to `_16_`), 1 none; the menu (`Frontend_PC.cpp`) cycles 1 to the device's highest, at
  most 4 (`ANTIALIASING_MAX_LEVEL`), shown as the level less one ("1" to "3", 1 `FEM_OFF`); a level the device lacks
  steps down to one it has (`RwD3D9EngineSetMultiSamplingLevels`' loop), and `RwD3D9ChangeMultiSamplingLevels` resets
  the device with the new back buffer. gta_sa.set keeps the level. Until #4941 the port's `render_null.cpp` said 1, so
  the entry only showed "off". Now:
  - `render_null.cpp`'s `RwD3D9Engine*MultiSamplingLevels` and `RwD3D9ChangeMultiSamplingLevels` are PC's, on the
    sample counts the backend's back buffer can have (`rwmbr_os.cpp`'s `PortRendererSetSampleCounts`, set as the
    device opens): GL ES 3.0's `GL_MAX_SAMPLES` and `glGetInternalformativ` for RGBA8 and D24S8, Vulkan's
    `framebuffer*SampleCounts` and the formats' `sampleCounts`. Both are powers of two, so PC's level 3 (3 samples,
    which no D3D9 card of the time had either) steps down to 2 as on PC. The chosen count is taken at the next swap,
    where the back buffer is made again (as a mode change makes it), not by restarting the context or the window.
  - **GL ES 2** (`rwmbr_gl.cpp`): the back buffer's two renderbuffers are multisampled
    (`glRenderbufferStorageMultisample`) on the same framebuffer name RWMBR keeps; a single-sampled resolve framebuffer
    beside it is what reads it: `PortRendererBlitFromBackBuffer` (the camera's copy for `CPostEffects`, `rqTextureFromBackBuffer`),
    `rqReadPixels` (a camera raster's lock: the gallery's photos), the swap and its screenshots blit it resolved first,
    as D3D9's `StretchRect` from a multisampled back buffer resolves. A GL ES 2.0 context (no blit) keeps 1 sample.
  - **Vulkan** (`RQVKDevice.cpp`): with more than one sample the back buffer is drawn in a multisampled colour image
    and a multisampled depth/stencil, and the old single-sampled colour is its resolve (`vkCmdResolveImage`), made when
    something reads it (`vk::ResolveBack`: the camera's copy, `rqReadPixels`, the swap's pass); a frame without reads
    resolves once. The pipelines' `rasterizationSamples` is the back buffer's count for draws into it (1 for render
    targets), part of the pipeline's key, so a change makes new pipelines as they're used. Dynamic rendering has no
    render pass to make again.
  - **Port-only levels after PC's** (`GTA_PORT`, `Frontend_PC.cpp`'s `GetAntiAliasingLevels`): 8 and 16 samples, where
    the renderer has them, then FXAA follow PC's levels in the selector, shown as "8x", "16x" and "FXAA" (written as
    they are, with no GXT key: the same in every language; the menu's font shows them in capitals). PC's own entries
    stay as PC shows them (OFF, "1" to "3"): on lavapipe and llvmpipe (1, 4, 8) the entry cycles OFF, 1, 2, 3, 8x,
    FXAA, where "1" and "2" step down to none as PC's do on a card without 2 or 3 samples. The default (OFF) is
    unchanged. gta_sa.set keeps the level as PC's exe reads it: 8 or 16, which PC's exe takes as its card's highest,
    and FXAA as 1.
  - **FXAA** (port-only, off by default): since #5683 entries of the Graphics page's Anti Aliasing row, which cycles
    Off, FXAA, MSAA 2X, 4X, 8X and 4X + FXAA (multisampling entries above the device's highest level left out) and
    applies on Enter, writing sa.ini's `[Display] Antialiasing` and `FXAA`; the Graphics page's Restore Defaults is
    Off. Before #5683 it was the selector's last level (no multisampling, `Frontend.h`'s
    `ANTIALIASING_FXAA_LEVEL`, which `render_null.cpp` still takes as level 1).
    `GTASA_PORT_FXAA=1` or `0` overrides it for the renderer, not the menu. Lottes' FXAA in its compact form with FXAA
    3's contrast test (`glue/fxaa_glsl.h`), run in the swap's pass before PC's gamma ramp (GL: the ramp's program with
    FXAA first, the identity table when the ramp is off; Vulkan: the present pipeline's FXAA variant, in the Windows
    exe's SPIR-V table), so it is on the whole frame, HUD included, like a driver's FXAA; the back buffer and the post
    effects' copies never see it.
  - `GTASA_PORT_MSAA=<samples>` sets the count for a test, over the menu's; the trace prints the counts the backend
    has, each back buffer's (`renderer: back buffer 800x600, 4 samples`) and FXAA's state.
  - Measured (#4941, car-close at 800x600 with the scene hook, software rendering; the hook's frame rate, two runs
    at a time): lavapipe and llvmpipe both have 1, 4 and 8 samples (2 steps down to 1). Vulkan 40.4 fps off, 25.9
    at 4x, 20.4 at 8x, 40.9 with FXAA; GL ES 49.9 off, 25.4 at 4x, 23.9 at 8x, 44.7 with FXAA. The frames' means
    are unchanged (the colour filter), and the heat haze, radiosity and underwater scenes (back-buffer copies) match
    off within noise at 4x. PC's exe under wine (wined3d on llvmpipe) at level 4 is antialiased the same way. The
    journal entry (2026-12-04, aa1) has the crops and the menu's cycle.
- <a id="smooth-gradients"></a>**Smooth Gradients** (#5614; the user's choice, 2026-12-10, of the options #5614's
  measurements gave). Not PC's: Display Setup > Advanced's **Smooth Gradients** row (`FED_SMG`, sa_data_files' text in
  all five languages), after Resolution, **on by default** (the user's choice, 2026-12-10, after testing it); off is PC's picture, pixel for pixel. The
  banding it smooths is PC's own: the 8-bit back buffer, then `CPostEffects::ColourFilter`'s two additive passes of the
  front buffer's copy (a gain of 1.5 to 2.1 a channel, which leaves 40-60% of the levels empty), then the brightness
  ramp at 8 bits. On, on every renderer:
  - **16-bit unorm targets:** the back buffer, its multisampled colour and resolve, and the render targets the post
    effects copy the frame into and draw through (the camera textures) are 16 bits a channel: GL's `GL_RGBA16`
    (`EXT_texture_norm16` on GL ES 3.1, core in desktop GL 3.3: the Windows exe's context), Vulkan's
    `R16G16B16A16_UNORM`, Metal's `RGBA16Unorm`, D3D9's `D3DFMT_A16B16G16R16`. Unorm clamps at every write as PC's
    8-bit buffers do, so blending and the post effects keep PC's maths, at more precision. A "565" target's texture
    (GL_RGB, alpha 1) keeps its alpha of 1 through a swizzle.
  - **The swap:** the ports' swap pass (`glue/smooth_glsl.h`, in GLSL ES 1.00 for GL, GLSL 450 for Vulkan and Metal)
    reads PC's gamma ramp at its 16 bits (D3DGAMMARAMP's, `rwmbr_os.cpp`'s `PortRendererGetGammaRamp16`: a 256x2 RGBA8
    table of each entry's high and low bytes, which every device samples) between its entries, and adds triangular
    noise of up to one 8-bit level (two interleaved-gradient noises, the same for the three channels, so it doesn't
    tint) before the 8-bit output. The ramp's pass runs even when the ramp is the identity, for the dither. With FXAA,
    FXAA first, as before.
  - **D3D9** (`d3d9device.c`, `d3d9raster.c`): RenderWare's back buffer surface (`_RwD3D9RenderSurface`) is a 16-bit
    render target of the back buffer's size and multisampling while the row is on, so the camera's drawing and the
    `StretchRect`s into the camera textures (16-bit too) keep 16 bits; at the flip its texture is drawn into the real
    back buffer through a ps_2_0 dither (fxc's bytecode, the HLSL beside it), then presented. PC's brightness on D3D9 is
    the adapter's ramp, as it was, after it. A camera texture of PC's X8R8G8B8 (the post effects' front buffer copy)
    has no alpha on PC, so it samples as 1; its 16-bit stand-in has one, so its alpha is set to 1 after each copy or
    drawing into it (`_rwD3D9SmoothFillAlpha`), or the colour filter's `SRCALPHA` blend took the back buffer's alpha.
    A lock of a 16-bit surface (the camera raster's: screenshots, the gallery's photos) gives PC's 8-bit pixels,
    converted on the CPU, and an unlock's write is widened back. A device without blendable `A16B16G16R16` targets
    at the back buffer's multisampling, or with an X8R8G8B8 back buffer, keeps PC's 8-bit frame (the dither alone
    would change nothing there: D3D9's ramp is the adapter's).
  - **Fallback:** a GL context without 16-bit targets (GL ES below 3.1, no `GL_EXT_texture_norm16`, desktop GL
    below 3.3) or a Vulkan device without blendable, filterable `R16G16B16A16_UNORM` gets the swap's 16-bit ramp and
    dither alone (#5614's option A), said by the trace (`renderer: smooth gradients on: dither only, no 16-bit targets
    (no GL_EXT_texture_norm16)`) and the start-up diagnostics line (`; smooth gradients: dither only (...)`, or
    `16-bit targets and dither`). A GL ES 2.0 context (no `glBlitFramebuffer`, no swap pass) has neither.
  - **At once:** the renderers read the row at every flip (`bawines2.cpp`'s `_rwOpenGLRasterShowRaster`, D3D9's
    `_rwD3D9RasterShowRaster`) and take a change at that swap, as a new video mode is taken: GL makes the back buffer
    again and re-specifies the targets' textures (`ES2TargetsSetHighPrecision`), Vulkan and Metal make the back
    buffer and the targets' images again (`TargetsSetFormat`; the pipelines' key has the attachment's format, so new
    ones are made as they're used: a hitch at the switch on a cold pipeline cache), D3D9 resets the device as a new
    present interval does, which makes its 16-bit target and the camera textures again. No restart on any renderer.
  - **Saved** in settings.ini's `[GTA:San Andreas]` `SmoothGradients` (the Windows builds' registry value, a string
    or a DWORD): `0` off, anything else (or no key) on; a user folder (or registry) without it gets
    `SmoothGradients=1` written at the start. gta_sa.set keeps PC's 2900 bytes. Display Setup's Restore Defaults turns
    it on.
    `$GTASA_PORT_SMOOTH_GRADIENTS=0` or `1` overrides it for the renderers (a test's; the menu shows the saved one).
  - **Measured** (band2; #5614's scenes with the scene hook: the Linux port x86-64 on an RX 5700 XT at 800x600,
    headless; the Windows x86 exe on a GTX 1050 at 1920x1080; the window's image as shown, D3D9's front buffer). In
    smooth boxes, the share of 8-bit levels left empty between the box's 0.1st and 99.9th percentile ("gaps") and of
    neighbouring steps of 2 levels or more, row off and on:

    | box | Linux GL | Linux Vulkan | Windows GL | Windows Vulkan | Windows D3D9 |
    |---|---|---|---|---|---|
    | sunset sky, G gaps / steps >= 2 | 17% / 30% -> 0% / 0.3% | 17% / 29% -> 0% / 0.8% | 23% / 28% -> 0% / 0.3% | 23% / 28% -> 0% / 0.5% | 31% / 44% -> 0% / 0.2% |
    | night sky, R G B steps >= 2 | 59 41 41% -> 0.1-0.2% | 59 62 41% -> 0.2-0.3% | 43 59 45% -> 0.1-0.2% | 43 59 45% -> 0.1-0.2% | 52 79 39% -> 0.2-0.3% |
    | CJ's vest at 23:30, R G B gaps | 39 50 50% -> 0% | 44 50 55% -> 0% | 40 49 53% -> 0% | 40 48 53% -> 0% | 38 46 52% -> 0% |

    The look is otherwise unchanged: on against off, the frames' 8x8-block means differ by 0.24-0.57 of a level and
    the boxes' mean colour by 0.47 at most. Off is main: the main menu's window is identical to main's pixel for pixel,
    and the scenes' sky boxes have the same mean (the 8x8 differences of 0.10-0.24 are what moves between runs:
    trees, clouds, birds, CJ's idle). Frame rate (CJ at 23:30, off and on in turn, twice; the GPU
    was shared with other runs, so a few % is noise): Linux GL 311 and 276 fps off, 261 and 267 on; Linux Vulkan 270 and
    260 off, 283 and 267 on; the Windows exe's Vulkan on the GTX 1050 at 1920x1080 200-246 off, 173-237 on (the CJ
    scenes 9-13% slower); its GL and D3D9 stayed at the display's 120 Hz. With 4 samples (`GTASA_PORT_MSAA=4`) and the
    row on, GL and Vulkan draw the 16-bit back buffer multisampled and resolve it (CJ's vest at 23:30 0% gaps, as
    without).
  - Not done: a 10-bit output (#5614's option D: an `A2B10G10R10` swapchain, a 10-bit EGL config) for 10-bit
    displays, on top of the 16-bit targets.
- **The world's, the atomics' and Im3D's pipelines and the lights** (#4578) are Android's
  `RWMBR/SDK/world/pipe/p2/mbr` (`openglpipe`, `nodeOpenGLAtomicAllInOne`, `nodeOpenGLWorldSectorAllInOne`,
  `opengllights`) and `src/pipe/p2/mbr/nodeOpenGLSubmitNoLight`, copied with their layout (new shims: `world/ba*.h`,
  `src/pipe/p2/*.h`, `src/plcore/baresour.h`, `rwdbgerr.h`). PC's generic `world/pipe/p2/mbr/wrldpipe.c` and
  `src/pipe/p2/d3d9/im3dpipe.c` stay and build the same pipelines as Android's `wrldpipe.cpp`/`im3dpipe.cpp`: they ask
  for the D3D9 driver's nodes and lights by name, and `renderer/glue/rwmbr_pipes.cpp` answers those names with
  RWMBR's (`RxNodeDefinitionGetD3D9AtomicAllInOne` is `RxNodeDefinitionGetOpenGLAtomicAllInOne` ...,
  `_rpD3D9LightPluginAttach`/`_rwD3D9LightsOpen` are `opengllights.cpp`'s; `_rwD3D9Im3DRenderOpen` has no vertex
  buffer to make). Native (pre-instanced) geometry stays `render_null.cpp`'s: PC's files have none. What changed in
  the copies, each marked `PC:`: Im3D's vertices are PC's `RxObjSpace3DVertex` (`objVertex`, `u`/`v`, a D3DCOLOR sent
  with red and blue swapped); a mesh's indices are always its own (Android's index buffers and pre-instanced vertex
  buffers are native geometry's); PC's `RpLight` has no `isMainLight`, so lights take the emulator's lights from 0
  in turn; `rwRASTERSKIPRENDER` is 0; and the camera's begin update gives the shaders the camera's position, which
  Android's game sets in its `RenderScene` (without it the fog was measured from the world's origin).
- **skin2's and matfx's pipelines** (#4450) are Android's `RWMBR/SDK/plugin/skin2/mbr` (`skinmbr`, `x86matbl`) and
  `plugin/matfx/mbr` (`effectPipesMBR`), copied with their layout. PC's `rpskin.c`, `skind3d9plain.c` and `rpmatfx.c`
  stay and call the platform functions by their names (C linkage), on PC's structures: `plugin/skin2/skin.h` and
  `plugin/matfx/effectPipes.h` are shims to PC's (whose D3D9 platform structs have Android's fields under PC's names),
  `include/mbr/rpskin.h`, `plugin/hanim/rphanim.h` and `plugin/matfx/rpmatfx.h` to the SDK's. skind3d9plain.c makes
  the generic skin pipeline from `_rpSkinD3D9CreatePlainPipe`, which `rwmbr_pipes.cpp` answers with skinmbr's
  GPU-skinned atomic pipeline with the default render callback, as PC's plain pipe has (PC attaches no matfx skin
  pipeline). What changed in the copies (`PC:`): `_rpSkinInitialize` is PC's (the weights sorted, then the used bones;
  no platform `maxWeights`: the instancing reads `vertexMaps.maxWeights`), no native skin; matfx draws its environment
  maps at every setting (Android's only at a mobile effect setting), and not for a shinyness of 0 or a texture with no
  raster, as PC's `_rpMatFXD3D9AtomicMatFXEnvRender`. The map is PC's D3D9 stage 1 (#4615): the emulator's texture
  stage of PC's custom pipelines (`SHADERFLAG_PCENVMAP`, below) at D3D9's camera-space normal through
  `ApplyEnvMapTextureMatrix`'s transform (with the map's own frame: the inverse of its LTM times the camera's, `right`
  negated, then the half-scale matrix), added times the shinyness (`D3DTOP_MULTIPLYADD` with TFACTOR). Android's
  mixed it in at a reflection vector, and its frame went to a GL_TEXTURE matrix the ES 2 shaders don't read. The mesh
  is PC's `_rwD3D9AtomicMatFXRenderCallback`'s: a material alpha of 0 is drawn, no material colour unlit, unlit and
  not prelit drawn black with no texture or effect; `rpMATFXEFFECTDUALUVTRANSFORM` is the dual pass with the third
  pass's texture over the UV-transformed base (Android's fell to the default render). The rest of
  `effectPipesD3D9.c`'s forms (#4615, lx30) go through the same stage 1, combined by `emu_PCSetStageOp`
  (`EmuPCStageOp`, a uniform's branch in the shader: the shader flags are all taken): an opaque mesh's env map with
  alpha is `dwEnvMapPixelShader`'s sum (the map times its alpha times the coefficient), a translucent mesh's (vertex
  alpha, material alpha under 255, a base texture with alpha) is the base pass then the map blended over it at
  SRCALPHA/ONE with black fog; the dual pass is one pass on an atomic with a base texture for D3D9's single-pass
  blends (MODULATE, MODULATE2X, BLENDTEXTUREALPHA, MULTIPLYADD, alpha-replicated MODULATE), the second texture at the
  second coordinates (`VAT_TexCoord1`, added by matfx's atomic instance callback: the first set without a second)
  through the dual transform, else PC's second pass (with its fog colours and no alpha test for the modulating
  blends); the bump map is `dwBumpMapPixelShader`'s one pass with `CalculatePerturbedUVs`'s coordinates (the triangle
  arm: RWMBR's instance has no tangents) from the atomic's geometry. A bump map's env map is a blended pass of its own,
  as PC's is without `dwBumpEnvMapPixelShader` (a third texture the emulator doesn't have). Cars don't use matfx's pipeline, as on PC:
  `CCustomCarEnvMapPipeline::CustomPipeAtomicSetup` sets their pipeline to the car pipeline's (PC's own since #4451,
  below); with matfx's their DFFs' maps at a shinyness of 1 washed them out.
- **PC's custom pipelines** (#4451): `renderer/pipes/` has PC's `CustomBuildingPipeline.cpp`,
  `CustomBuildingDNPipeline.cpp` and `CustomCarEnvMapPipeline.cpp` (src/Game/Pipes/MBR's, the game's flags) with what
  was D3D9's going through `renderer/glue/custompipes.h` (`rwmbr_custompipes.cpp`), each such place marked
  `PC D3D9:`. Everything else is PC's: the plugins and their stream data (the night colours, the env map, atomic and
  specular data), the materials' passes, `nvc`'s day/night blend into the prelit colours on the CPU (Android mixes two
  colour tables in its shader instead), the second env map's movement (`CalculateEnvMapTransScale`), the specular
  light `CClouds::RenderHorizon` fills. CustomPipelinesCommon.cpp's four helpers were D3D9's only, so it has no
  counterpart. The glue makes the pipelines on RWMBR's atomic node, with an instance callback that writes the whole
  vertex on a reinstance (RWMBR's default one writes only what was locked, into a new buffer: Android never locks its
  buildings' colours, PC's `nvc` does) and gives the shader the second texture coordinates (`VAT_TexCoord1`) for the
  car pipeline; each mesh draws as the default render callback draws it. D3D9's texture stage 1 and the car's light 1
  are new emulator terms (`gl2toes2/ImplPCPipes.cpp`, `SHADERFLAG_PCENVMAP`, `PCENVMAP2`, `PCSPECULAR` in
  `RQES2ShaderBuilder.cpp`): the env map at D3D9's camera-space normal (view space with z the other way) or the second
  texture coordinates, through the texture transform's rows (projected for the car's first env map,
  `D3DTTFF_PROJECTED`), added times TFACTOR (`D3DTOP_MULTIPLYADD`: the shininess; the day/night pipeline's reads
  `D3DTA_DIFFUSE`, so there it's the vertex colour) or blended by TFACTOR's alpha (`D3DTOP_BLENDFACTORALPHA`, the
  car's second env map); D3D9's specular from one directional light with no local viewer (the material's specular
  times the light's, `N·H` to the material's power, added after the stages), plus that light's own ambient and
  diffuse. The shader source buffer is twice Android's for the longer shaders.
- **PC's stencil shadows** (#4451): `src/Game/Renderer/StencilShadows.cpp` is compiled as it is (the vehicles' and
  shadow-meshed objects' volumes, z-fail counted in two culled passes, then a darkening rectangle where the count
  isn't 0). RWMBR's `barstate.cpp` sets and reads RenderWare's stencil states (`PC:`; Android's refused them) and
  queues them as the render queue's own stencil commands (`rqEnableStencil`, `rqStencilFunc`, `rqStencilOp`,
  `rqStencilWriteMask`, `PC:`, #4633; their GL calls in `rq/es2/RQES2State.cpp`): D3D9's compare functions are the
  depth test's `RQDepthFunc`, its stencil operations `RQStencilOp` (INCR/DECR wrap, the SAT ones clamp). The camera
  clear clears the stencil with the depth, as D3D9's does. Peds' shadows are `CRealTimeShadow`'s,
  not stencil ones, on PC too.
- **Camera textures are D3D9's way up** (#4636). A `rwRASTERTYPECAMERATEXTURE` raster is one of RWMBR's render
  targets (an `RQRenderTarget`, a framebuffer with a texture); GL's framebuffers start at the bottom row where D3D9's
  start at the top, and PC's game samples every such raster with D3D9's texture coordinates. Im2D already drew into
  one upside down (Android's `baim2dgl.cpp`), so its 2D passes kept D3D9's rows, but the 3D view didn't:
  `CShadowCamera`'s ped came out with its feet at the bottom, so the real-time shadow's distance fade
  (`MakeGradientRaster`, 128 at the top to 64) faded the wrong end and the projection (`CastShadowEntityXYZ`'s
  `invShdMatrix`) laid the shadow down head first from the ped's feet. `_rwOpenGLCameraBeginUpdate` now turns the 3D
  view the same way into a camera texture and sets the front faces' winding to clockwise until the update ends
  (`PC:`, `baintogl.cpp`): the shadow starts at the feet and fades away from them, as PC's code means. The other
  rasters were checked and needed nothing: the post effects' front-buffer copy (`CPostEffects`, a camera texture
  filled by `RwRasterRenderFast` from the camera raster) reads the back buffer top row first (the camera raster's
  lock reads GL's rows from the top) and uploads it as a texture, which is D3D9's order; textures from TXDs and
  images are uploaded top row first too; the screenshots and the swap's blit keep GL's order to the window; the
  stencil shadows' darkening rectangle samples nothing. `CMirrors`' buffer (1024x512 or 512x256, a 3D view of the
  mirrored scene) takes the same turn as the shadow camera, but no mirror was in view in the checked frames. Peds'
  real-time shadows need the effects quality at high (the player) or very high (every ped), as on PC; at low and
  medium PC draws the `shad_ped` blob instead (not checked here).
- **D3D9's pixel centres** (#4744). D3D9 puts a pixel's centre at whole screen coordinates, GL (and Vulkan) half way
  between them, and PC's RenderWare passes Im2D's screen coordinates to D3D9 as they are. PC's game counts on it:
  `CShadowCamera`'s resample and blur passes give their quads D3D9's half texel (`TEXELOFFSET`, 0.5; Android's is 0),
  so on D3D9 each pass samples between texels (a 2x2 box) and the four blur passes soften CJ's real-time shadow.
  Drawn at GL's centres, each pass sampled a texel centre instead: no blur, and the image moved a texel up and left
  each blur pass (half a texel in the resample), 5 of the 64 texels on each axis in all, about 20 cm in the shadow
  camera's view (`side-by-side.py`'s shadow scenes: a sharp shadow off its place by 10-15 pixels at 800x600). Im2D's
  projection (`baim2dgl.cpp`) now draws a vertex half a pixel right and down, where D3D9 put it, and the 3D view
  (`_rwOpenGLCameraBeginUpdate`) is moved the same half pixel in clip space, so a camera texture holds what PC's
  held where PC's had it. Every 2D and 3D draw moves by that half pixel, as on D3D9.
- **D3D9's 2D depth** (#4931, lgt1). An Im2D vertex's screen z is D3D9's depth buffer value (0 at the near plane, 1
  at the far one: the device's `zBufferNear` and `zBufferFar`), and PC's game computes it as such: `CSprite`'s
  `ZBufferVal` is D3D9's depth of the sprite's distance, for the coronas, the point lights' fog and every other sprite
  drawn with the depth test on. RWMBR passed it on as GL's clip-space z, which runs from -1 to 1, so a sprite landed in
  the depth buffer at (z + 1) / 2, about twice its distance, and hid behind nearer surfaces: a bollard's glow cut off
  by a straight line across the pavement in front of it, or gone, and street lamps' coronas lost behind their own heads
  under an overpass, as the camera turned (the user's report, 2026-12-03, the parking booth at 1729, -1008). Im2D's
  projection now takes z to 2z - 1 (a millionth inside, off the near clip plane), so it reaches the depth buffer as
  itself, as glFrustum's 3D depths do. Android's own `GetZVal` gives GL's z instead; PC's code is kept. RQMatrix's
  `Scale3D` multiplies from the left where `Translate3D` (and GL's glScale) multiply from the right: on the identity,
  the scale has to come first.
- **D3D9 doesn't clip 2D vertices in z** (#4938, hud1). D3D9 draws pretransformed vertices (`D3DFVF_XYZRHW`, every
  Im2D primitive) whatever their screen z, where GL clips each primitive at its clip space's -w and w, so Im2D holds a
  vertex's screen z to the depth range, 0 to 1. `CHud::DrawWeaponIcon` draws a weapon's icon through `CSprite` at a
  distance of 1, whose screen z goes below 0 once the camera's near clip is further than that:
  `CCamera::ImproveNearClip` takes it to 2 for a ped on the jet pack or a parachute more than 10 m above the ground,
  up to 5 in a plane or helicopter, and the camera's collision moves it too. The icon went away there (the user's
  report, 2026-12-03); with the icon's near clip forced to 2 the Windows build draws it on real D3D9 (the laptop's HD
  630) and under wine.
- **D3D9's lighting, material colour, blending, alpha test and fog** (#4602, #4580, #4625, lx22), each place marked
  `PC:`/`PC D3D9:`:
  - the shaders light as D3D9's fixed function does with the `D3DMATERIAL9` that `RwD3D9SetSurfaceProperties` sets
    (`opengllights.cpp`'s `_rwOpenGLLightsSetMaterialProperties` is its copy): emissive plus ambient (each the
    material's or, prelit, the vertex colour: `D3DMCS_COLOR1` as emissive, or as ambient against `D3DRS_AMBIENT` of the
    material colour under `rxGEOMETRY_MODULATE`, `SHADERFLAG_COLORMATERIALAMBIENT`), plus each directional light's
    diffuse times the material's, saturated, with the material's diffuse alpha. Android's added the vertex colour ×1.5,
    multiplied the ambient by the material's diffuse, kept the vertex alpha and brightened `GL_LIGHT_MODEL_AMBIENT`
    ×1.5;
  - up to 7 directional lights (`SHADERFLAG_DIRLIGHTS` is a count; PC's game has pDirect and six extras), where
    Android's took three, the third behind its mobile effect setting; no back light, no mobile specular on env-mapped
    or skinned meshes (×0.125 for skin); a light keeps D3D9's index (`D3D9LIGHTGETINDEX`), so the car pipeline's
    specular light replaces RenderWare's light 1 for its mesh and leaves it off after, as `RwD3D9SetLight(1, ...)`
    and `RwD3D9EnableLight(1, FALSE)` do;
  - the default render callback's mesh is `D3D9pipe.c`'s (`openglpipe.cpp`'s `_rxOpenGLRenderMeshPC`, which PC's
    custom pipelines use too, without the material colour): unlit and prelit, a non-white material colour modulates
    the mesh (`D3DTA_TFACTOR`, `SHADERFLAG_PCMATERIALCOLOR`); unlit and not prelit, black with the texture's alpha and
    vertex alpha off; a material alpha of 0 is drawn (Android's skipped it);
  - blending from the raster's alpha as D3D9 keeps it (`rasExt->alpha`: the TXD's flag, or the format a raster was
    created with), not "any format but 888"; the alpha test is on while blending is and its function isn't
    `ALWAYS`, at `rwRENDERSTATEALPHATESTFUNCTIONREF` (GREATER and GREATEREQUAL), with depth writes on or off, where
    Android's discarded below a fixed 0.2;
  - fog is D3D9's linear table fog over the depth (`gl_Position.w`), from the camera's fog plane to its far plane,
    set when the fog type is set, in the colour the fog colour state has now, to full fog. Android's measured the
    distance, clamped at 0.90 and took the colour when fog was switched on, before the game set it: the frame's fog
    was the sky colour `DefinedState` left. What PC asks for (#4580, lx33): `d3d9rendst.c` sets
    `D3DRS_FOGTABLEMODE` (`D3DFOG_LINEAR`, `D3DRS_FOGVERTEXMODE` none) when the device has both
    `D3DPRASTERCAPS_FOGTABLE` and `D3DPRASTERCAPS_WFOG`, else vertex fog; `D3DRS_RANGEFOGENABLE` is never set;
    `FOGSTART`/`FOGEND` are the camera's fog and far planes. `d3d9device.c`'s projection has a fourth column of
    (0, 0, 1, 0), so D3D9 takes eye-relative depth (w, the eye-space z) for that table fog, per pixel ("Pixel Fog
    (Direct3D 9)": w-based when WFOG is set and the projection's fourth column isn't (0, 0, 0, 1)). The game's own
    pipelines are fixed-function; RW's generated vertex shaders (skin, matfx) write `oFog`, which table fog ignores.
    Vertex fog, the fallback, would be the same eye-space z without range. The port's factor is clamped per pixel,
    as table fog is (the vertex shader hands on the unclamped ratio, which is linear in eye z and so exact when
    interpolated); clamped per vertex, a triangle reaching nearer than the fog plane was fogged across its width.
    wined3d (11.0) does the same: its fixed-function GLSL passes `abs(ec_pos.z)` for table fog with a perspective
    projection, a shader's `gl_Position.w`, and clamps per fragment. In the side-by-side scenes (#4464) the table fog
    matches; FOGGY_SF's remaining difference was the moving fog (`CClouds::MovingFogRender`'s 350 sprites placed
    at random round the camera, each run's own), not the fog state;
  - `GetMobileEffectSetting` (0) now gates only the back light (off, as PC); `DirectionalLightColourFromDay` is only
    read with camera-based normals, which PC never sets.
- **Left to the pipelines' siblings**: for matfx (#4615), the bump and env map pixel shader (`dwBumpEnvMapPixelShader`
  and its modulated forms: three textures), the dual pass's one-pass forms without a base texture but the modulating
  one, and world sectors' one-pass forms (no second coordinates in their instance; PC's world has no matfx sectors).
  Point and spot lights go through the same light indices but
  no shader draws them (PC's game lights atomics with directionals only).
- **Shaders built before play** (#4427, pipeA): a shader flag set was built at the first draw that asked for it, and on
  a cold start (no driver cache yet) that was in play: GL's compile and link took frames of 23-33 ms on radeonsi, and
  Vulkan's SPIR-V and pipelines up to 100 ms on RADV, where a kind of scene was first met. Android kept the sets in
  `scache.txt` and built them at its start (`ProcessShaderCache`); the port keeps its own list, the cache folder's
  `shader-flags.txt` (`PortCacheDirectory()`, never the data folder; `gl2toes2/ImplShaderCache.cpp`, a line added when
  a set is first built) plus the sets a play-through met, compiled in (`ImplShaderDefaults.h`), and
  `PortRendererOpen` builds every one of them as the renderer opens (`emu_ShaderListPrebuild`: put in the shader
  closet, nothing selected or drawn). The build runs on the render queue's thread while the game's thread loads: the
  114 compiled-in sets took 204 ms on GL and 144 ms on Vulkan (SPIR-V) with every cache cold, 42 and 23 ms warm
  (radeonsi and RADV, RX 5700). The Metal backend compiles every set in the background itself (#5171) and is left out.
  `$GTASA_PORT_SHADER_PREBUILD=0` turns the list and the build off. A damaged or huge list costs no more than a missing
  one (fuzzA's fuzzing, #4427): each line carries a check of its set, a line that fails it or names a bit no PC draw
  sets (a detail texture, the water shader, the 2D gamma boost) is dropped, the list holds at most 1,200 sets
  (`scache.txt`'s cap), and a list with dropped lines is written again without them.
- **GL's program binaries** (#4427, pipeA; `rq/es2/RQES2Shader.cpp`): with GL ES 3.0's `glGetProgramBinary` (or
  `GL_OES_get_program_binary`) and at least one binary format, each linked program's binary is kept in the cache
  folder's `gl/<driver>/<key>.bin`, and a later start loads it with `glProgramBinary` instead of compiling. The folder
  is named by a hash of `GL_VENDOR`, `GL_RENDERER`, `GL_VERSION` and the binary formats, so a new driver starts a new
  one; the key hashes the program's two sources and the attributes' bindings, so a change to the shaders gives new
  files. A binary the driver refuses is deleted and the program compiled. `$GTASA_PORT_GL_CACHE=0` turns it off. On
  radeonsi it saves about what Mesa's own shader cache does (the start's 114 sets: 204 ms from source with both caches
  cold, 42 ms from the binaries with Mesa's cache cold, 43 ms from Mesa's cache without the binaries); it's for a
  driver whose own cache is missing, off or evicted.

### Vulkan

A Vulkan backend for RWMBR's render queue (#4687, part of the renderer options #4682), linked beside `rq/es2` when CMake
finds the Vulkan loader, and chosen in the selection window at start-up (#4685/#4686, below;
`GTASA_RENDERER=vulkan` for a test). It executes the same commands
(`rq/RQCommands.inl`) on the queue's thread, in `port/linux/renderer/RWMBR/SDK/rq/vulkan/`, the port's own code (not
Android's):

```sh
nix-shell nix/linux-port-shell.nix --run 'cmake -S port/linux -B build/linux -DGTASA_PORT_VULKAN=on && cmake --build build/linux'
```

- **Device** (`RQVKDevice.cpp`): Vulkan 1.3 (dynamic rendering, extended dynamic state) with `VK_KHR_push_descriptor`
  (without it, or on Arm's driver, the librw build takes descriptor sets, a pool of them a frame),
  on SDL2's Vulkan surface (`PortWindowCreateVulkanSurface`; the window is made with `SDL_WINDOW_VULKAN`). Two frames in
  flight, each a command buffer, a fence and a ring of host-visible buffers for the frame's data (client-side vertices
  and indices, uniform blocks, uploads), and an upload command buffer submitted before the frame's own (below).
  `$GTASA_PORT_VULKAN_DEVICE` picks a device by its number. Every step of the start is checked: a failure says why,
  in a message box too, and the game ends ([Troubleshooting](#troubleshooting), #4745).
- **Memory** (`RQVKMemory.cpp`, #4716): a few large `VkDeviceMemory` blocks (64 MiB, or an eighth of a smaller heap) per
  memory type, kept apart for buffers and images, each handed out by a first-fit free list; a request of half a block
  or more gets a block of its own. A grove scene needs 2 allocations where it took 2,800 (real GPUs cap them at
  `maxMemoryAllocationCount`, often 4,096). An empty block is freed when its pool has another empty one.
- **Uploads** (#4716): static vertex and index buffers are device-local, filled from the frame's ring by the upload
  command buffer, which runs before the frame's commands (each update makes a new buffer, so a draw recorded before it
  still reads the old one, as on GL); on a device whose memory is the host's (an integrated GPU, lavapipe) they're
  written in place. `$GTASA_PORT_VULKAN_STAGING=1` or `0` forces one or the other. A texture's mips go through the upload
  commands too unless the frame's commands already used its image (then they're copied in place, as before), so
  streaming no longer ends the rendering for each mip.
- **Barriers** (#4716): each is from the stages and accesses that wrote to those that read (a render target drawn to
  then sampled, a clear then drawn to, the back buffer before the swap's pass and its copies), and a layout change's
  from what its old layout is for to what its new one is; drawing to a target that was sampled waits for those reads.
  No full `ALL_COMMANDS` memory barrier is left.
- **Caches on disk** (`RQVKCache.cpp`, #4717), in `PortCacheDirectory()`'s `vulkan/` (`$XDG_CACHE_HOME/gtasa-pc`, else
  `~/.cache/gtasa-pc`; the user folder's `cache/` when `$GTASA_USER_DIR` is set, so a test run keeps its own): each
  shader's SPIR-V (`spirv/<hash>.spv`, keyed by its GLSL source and stage; a second start compiles nothing), and the
  `VkPipelineCache` (`pipelines-<vendor>-<device>-<pipelineCacheUUID>.bin`, loaded if its header is the device's,
  saved at most every 300 frames when pipelines were made). Files are written under a temporary name and renamed.
  `$GTASA_PORT_VULKAN_CACHE=0` turns both off. Since #5663 the SPIR-V cache holds only what shaderc compiled for a
  source the precompiled table lacks ([Shaders](#vulkan), below), so it's empty on a build whose shaders are the
  table's. (shaderc's first compile in a process takes 70 ms more than the others, as glslang builds its built-in
  symbol tables: #4427 hitchA paid it at start-up on a thread of its own, `WarmShaderCompiler`, removed with #5663, as no
  start that hasn't changed the shaders compiles anything.)
- **Pipelines made before play** (#4427, pipeA; `RQVKState.cpp`, `RQVKCache.cpp`): each pipeline a draw makes is noted
  in the cache folder's `vulkan/pipelines.txt`, a line in words that hold between starts and devices (its shader's
  flags and modules' SPIR-V keys, the topology, depth, sample count, blend, colour mask and vertex layout); the ones a
  play-through made are compiled in (`RQVKPipelineDefaults.h`). When a shader is built (`rqBuildShader`, which the
  shader list's build runs for every set as the renderer opens, [above](#the-renderer-portlinuxrenderer)), the list's
  pipelines of that shader (a builder's set by its flags, a custom shader by its modules' keys) are made by a thread of
  their own, into the same `VkPipelineCache`, and the render queue's thread takes them into its map at a draw that
  misses and at each swap. A draw that comes before its pipeline is ready makes it as before (the thread's copy is then
  destroyed unused). Entries of another sample count's back buffer are left out. So a cold start (the first one, or the
  first after a driver update changes the `pipelineCacheUUID`) makes its pipelines while the game loads, not in play.
  A damaged or huge list costs no more than a missing one (fuzzA's fuzzing, #4427): each line carries a check of
  itself, a line that fails it or holds a value `EntryText` can't write (a topology, sample count, blend factor, mask,
  vertex format or stride the draws never give) is dropped and the file written again without it, the list holds at
  most 4,096, and an entry is made only for a shader that reads exactly its attributes, in formats the device reads
  from a vertex buffer.
- **Measurement**: `$GTASA_PORT_VULKAN_STATS` prints a line a frame (`vkstats:`): the frame's time on the render
  queue's thread, the live and total `VkDeviceMemory` allocations, shaderc's compiles, SPIR-V cache loads and modules
  from the precompiled table (`table`), and the
  pipelines made, with the time in each.
- **Row order is GL's.** Nothing is flipped as it's drawn: the vertex shaders keep GL's clip space (only the depth is
  mapped from -w..w to 0..w), so every image's first row is the bottom one, as in a GL framebuffer; viewports and
  scissors take GL's numbers, GL's counter-clockwise front faces are Vulkan's clockwise ones, the camera textures'
  rows are as on GL (#4646), and `rqReadPixels` and the screenshots read GL's layout. Only the swap's pass turns the
  back buffer the right way up.
- **Back buffer and swap:** as `glue/rwmbr_gl.cpp`'s, an image at the video mode (RGBA8, D24S8 or D32S8), drawn to the
  swapchain image scaled with its aspect kept, always through PC's gamma ramp table (the identity's when it's the
  identity; `glue/rwmbr_os.cpp` keeps the table for both backends). FIFO with the flip's vsync (FIFO_RELAXED where
  there is one), MAILBOX where there is one when the flip also has `PORT_RASTERFLIPMAILBOX` (a frame limit above the
  refresh, `GTA_FIXES`), IMMEDIATE or MAILBOX without vsync. Each present has an id where the device has
  `VK_KHR_present_id` and `VK_KHR_present_wait`, and with [Frame Pacing](#frame-pacing) a FIFO present is waited for
  until it's shown. The camera's copy (`rqTextureFromBackBuffer`, #4650) is a blit.
- **Shaders** (`RQVKShader.cpp`): `RQES2ShaderBuilder.cpp` writes the same GLSL ES for the same flags; it's turned into
  GLSL 4.50 (the uniforms of both stages one std140 block, the samplers Diffuse/EnvMap at units 0/1, the attributes at
  `glBindAttribLocation`'s VAT_ locations, the varyings matched by name, precision qualifiers dropped), whose SPIR-V
  is looked up in a precompiled table. Each source is made once; shaders of the same flags share their modules and
  pipelines. A constant of another type than its uniform's is dropped, as `glUniform*` drops it. The translation is
  `RQVKGLSL.cpp`'s, which includes nothing of Vulkan, so `tools/vkspirv.py` builds it for the host and compiles the
  SPIR-V at build time for every flag set the port can ask for (`vkspirv.py`'s `reachable()`, derived from what sets
  each flag, #4728: 2,288 sets, 2,857 modules, packed into 0.75 MiB), the post effects' and the swap's pass's:
  `port/windows/renderer/vk_spirv_table.cpp`, committed, and checked by verify.yml's `spirv` job. The Windows exes
  have used it since #4724 (they have no shaderc); the Linux builds since #5663, so that the release needs no shaderc.
  Its library is `libshaderc.so.1` on Debian and Ubuntu but `libshaderc_shared.so.1` upstream and on Fedora, Arch and
  openSUSE, and the release, linked on Ubuntu against the first, didn't start where only the second is. On Linux a
  source the table lacks (a flag set outside the model, or a build whose shader code was changed without
  `vkspirv.py`) comes from the [cache on disk](#vulkan) or is compiled by shaderc, loaded at that moment with `dlopen`
  (`libshaderc_shared.so.1`, then `libshaderc.so.1`; the log says which, or that there's none and the shader's draws
  are skipped), never linked: shaderc isn't needed to build or to run. The flag sets come from `gl2toes2`
  (`EmuShader::AssignShader`), the same code above every backend and on every platform, so Linux asks for the sets
  Windows does: 20 of `side-by-side.py`'s scenes (#5663) on RADV with an empty cache built 114-120 sets each (121 in
  all), every one in the table (`vkspirv.py --check`), with 0 compiles, shaderc never loaded and 196-206 modules from
  the table; Ubuntu 24.04's release build played 150 s on lavapipe in Fedora 44 and Arch containers likewise.
  `$GTASA_PORT_VULKAN_SHADER_LOG=<file>` appends every shader flag set built to the file, for `vkspirv.py --check`
  (and `--merge`, into `port/windows/renderer/vulkan-shaders.txt`, for a set outside the model).
- **State** (`RQVKState.cpp`): pipelines are made on first use and cached, keyed by the shader's modules, the vertex
  layout (each attribute its own binding; a disabled one the shader reads gets GL's current value through a binding of
  stride 0, `VAT_Color`'s `glVertexAttrib4fv` colour), the topology, the blend and whether the target has depth; depth,
  stencil, culling, winding, depth bias, viewport and scissor are dynamic state. `rqTargetClear` is glClear's: inside
  the scissor, depth only while depth writes are on.
- **Textures** (`RQVKTexture.cpp`): 8888 as it is, 888 widened, 565/5551/4444 as Vulkan's packed formats of the same
  bit order (widened where the device doesn't sample them), L8 and LA88 through a swizzle, DXT1/1A/3/5 as BC1 RGB, BC1
  RGBA, BC2 and BC3 (decompressed by `DXTTextureSwizzler` where BC isn't sampled). Samplers are GL's texture parameters
  (wrap, `MM_*` mip filter, anisotropy 2 or 4). Render targets keep their colour in `GENERAL`, sampled there, with a
  barrier before a texture drawn into is sampled.
- **Glue:** `glue/rwmbr_os.cpp` is what both backends share (OS layer, start-up, the back buffer's size, screenshots'
  frames, the gamma table, vsync); `glue/rwmbr_gl.cpp` is GL's context, back buffer and swap; Vulkan's are in
  `RQVKDevice.cpp`. `RQCaps` and `RQMaxBones` are `rq/RenderQueue.cpp`'s, set by each backend's `rqInit`.
- **Test tools** (#4718): `$GTASA_PORT_RENDER_CHECK` with `$GTASA_RENDERER=vulkan` is
  `platform/render_check_vulkan.cpp`'s: the window's instance, the device the backend would take, a swapchain and one
  frame cleared and presented (on SDL's offscreen driver, a headless surface); `$GTASA_PORT_SCREENSHOT_WINDOW`'s frames
  are the swapchain image as presented, copied out before the present. CI's nix builds run it on lavapipe
  ([CI](#ci)).
- **On a real GPU** (#4719; AMD RX 5700 XT on Mesa's RADV, i386 and x86-64, SDL's offscreen driver with `/dev/dri`
  in the sandbox and `VK_DRIVER_FILES` at the shell's `radeon_icd`): the menus, the scenes, play, mode changes in play
  (`mode <n>` on the test pad) and the selection window's pick (`GTASA_PORT_SELECT=ok`, `GTASA_RENDERER=vulkan`) all
  draw as GL's do. RADV is a discrete GPU, so static buffers take the device-local path (the trace says which);
  forcing them in place changes nothing measurable (111 against 112 fps). Two `VkDeviceMemory` blocks, three after the
  scene, five after mode changes. The caches: a cold start makes 50 shaderc compiles (160 ms) and 41 pipelines
  (143 ms), most of them in the world's first frame, which takes 153 ms (33 compiles, 36 ms; 27 pipelines, 101 ms);
  a warm one makes 0 compiles (48 SPIR-V modules loaded) and 37 pipelines in 1.1 ms from the `VkPipelineCache`, and
  that frame takes 15.6 ms. Mesa's own cache alone gives 2.6 ms for the pipelines but doesn't save shaderc's compiles. Frame rate with the limiter off: Vulkan 112 / GL 114 fps in grove-noon, 120 / 121
  on the skyline: PC's `Idle` timing caps both, as above; the queue's thread works longer a frame on Vulkan (2.1 ms
  against 1.2) and the main thread waits about 0.7 ms a frame more for it at the swap, with no effect on the rate.
- **Side by side on the real GPU** (#4719, 2026-12-02): all 28 scenes (the fx-* and underwater ones too) on RADV
  and radeonsi, i386 and x86-64, against each other and wine's D3D9: the two architectures give the same pictures on
  each renderer (|A-B| 0.0-1.5: peds, fence dots, the neon's blink phase), and Vulkan is no further from D3D9 than
  GL. Two x86-64-only faults were found and fixed on the way (a pad's stick held down, UV animation's parametric
  frames: [x86-64](#x86-64)); the journal has the table and a free play (cutscene, photo, driving, save, cross-loads).
- **Not yet** (#4687's sub-issues): NVIDIA and Intel GPUs; macOS (MoltenVK, on hold; Metal is the plan, #4680): its portability subset has no
  triangle fans, which `rqDraw` uses for `RDM_TriFan` and `RDM_Quads` (`RQVKBuffer.cpp`'s topology), so those must
  become lists there; and `VK_EXT_vertex_input_dynamic_state` to cut the pipelines' vertex-layout variants.

Testing runs on Mesa's lavapipe (software Vulkan; the nix shell points `VK_DRIVER_FILES` at it). The validation
layers are not a dependency (not approved). GL against Vulkan, each built with the scene hook (`side-by-side.py linux`
on each, then `compare`): see the journal (2026-12-01, rv1).

**A GPU driver, and Xvfb** (#4848's runs, 2026-12-05). Two things the nix-built exe needs that lavapipe hides:

- **The shell's own driver.** The nix exe can't load the distribution's 32-bit RADV: the nix glibc's loader doesn't
  search `/usr/lib`, so the driver's own libraries aren't found (`VK_LOADER_DEBUG=driver`: "libLLVM.so.23.1: cannot
  open shared object file", then "Failed loading library associated with ICD JSON /usr/lib/libvulkan_radeon.so").
  Point `VK_DRIVER_FILES` at the same Mesa's ICD for the GPU, which sits in the lavapipe ICD's folder:
  `VK_DRIVER_FILES=${VK_DRIVER_FILES%/*}/radeon_icd.i686.json` in the shell (`intel_icd`, `nouveau_icd` likewise;
  `.x86_64.json` in the `--arg x64 true` one). The shell keeps lavapipe as its default, the tests' driver.
- **`MESA_VK_WSI_DEBUG=sw` on Xvfb.** Xvfb has no DRI3, and a GPU driver presents through DRI3, so RADV reports no
  surface it can draw to (the render check: "no Vulkan 1.3 device that draws to the window";
  RADV's device is dropped). `MESA_VK_WSI_DEBUG=sw` makes Mesa present through X11's software path (each frame
  copied into the window through the X protocol, PutImage or MIT-SHM), which Xvfb has. lavapipe always presents that
  way, so it needs nothing. On a real X server or Wayland, leave it unset.

```sh
# in nix-shell nix/linux-port-shell.nix --arg withXvfb true, on a display from :200 up that you started yourself
DISPLAY=:<n> SDL_VIDEODRIVER=x11 GTASA_RENDERER=vulkan GTASA_PORT_RENDER_CHECK=1 \
  VK_DRIVER_FILES=${VK_DRIVER_FILES%/*}/radeon_icd.i686.json MESA_VK_WSI_DEBUG=sw build/linux/gta_sa
```

`xvfb-check.py` takes both as `--env NAME=VALUE`. Its bwrap sandbox makes a `/dev` of its own, which has no
`/dev/dri`, so a run on the GPU needs `--no-sandbox` there.

### Renderer options: the backends and the selection window (#4682)

The render queue's backend is chosen at start-up (#4685): RWMBR's queue (`rq/`) runs one backend's commands,
factories (`RQTexture::Create` ...) and glue (the context on the window, the swap). A backend is written as if it were
the only one, under the same names: GL ES 2's is `rq/es2` plus `glue/rwmbr_gl.cpp` (split from `rwmbr_os.cpp`, whose
OS layer, back-buffer size, vsync and gamma table every backend shares), and Vulkan's will be `rq/vulkan` (#4687).
CMake compiles each backend's units as a set (`GTASA_RQ_BACKENDS`) with the set's prefix (`RQ_BACKEND_PREFIX`:
`gles2_`, `vk_`) and `rq/RQBackendNames.h` included first, which makes the names every backend defines (the commands,
the table's entries, the glue's) the set's own in the source: `gles2_RQ_Command_rqDrawIndexed`,
`RQTexture::gles2_Create` (the static members among the entries are written `RQ_BACKEND_MEMBER(Create)`). The sets
link side by side with nothing renamed after compiling (until 2026-12-08, ide1, `tools/prefix-backend.py` renamed
every symbol a set defined with objcopy; Windows did the same in its COFF objects), and the same sources build the
Windows exes' backends (ide/vs2025's `rq_gles2` and `rq_vulkan`). A name a new backend shares with another and
that the header lacks stops the link as a duplicate. Each set compiles `rq/RQBackendTable.cpp`, which fills an
`RQBackend` (`rq/RQBackend.h`) with the set's own functions; the common code calls them through `rq/RQBackend.cpp`'s
dispatchers, and `RenderQueue`'s constructor copies the selected set's commands. `RQCaps` and `RQMaxBones` are shared
(`RenderQueue.cpp`). A backend that draws on a Vulkan surface says so
(`RQ_BACKEND_VULKAN_WINDOW`), and the window is made for it (`PortWindowUseVulkan`, `SDL_WINDOW_VULKAN`). Vulkan's set
is linked when CMake finds the Vulkan loader (`GTASA_PORT_VULKAN`: auto, on, off); without it Vulkan is
listed greyed, "(not in this build)". (`-DGTASA_PORT_RQ_TEST_BACKEND`, GL ES 2's set linked a second time as
"gles2test", went with the object renaming: the source prefixes only the names backends share.)

The selection window (#4686) is PC's device selection dialog (osw.cpp's `DialogFunc` on resource 104, which PC shows
only with more than one adapter), shown on every start of the non-matching builds, with the renderer as a third
choice: OpenGL and Vulkan on Linux (no D3D9). `platform/select_dialog_sdl2.cpp` draws it with SDL2 in software (an
SDL renderer on a streaming texture, the font GNU Unifont's 8x16 ASCII glyphs, `platform/dialog_font.h`), before the
game's window, which is made for the renderer chosen: on X11, Wayland and the offscreen driver alike. The display
(SDL's), the mode (the window layer's list, labelled as PC's `Resolutions` labels them) and the renderer; OK, or
EXIT, Escape or the close button, which end the game as PC's EXIT does. `osw_linux.cpp`'s `PortSelectDevice` fills
it from the saved choices: `sa.ini`'s `[Display]` `Renderer` and `Display` (where osw.cpp keeps its registry values,
#5664), and the menu's resolution (`sa.ini`'s `Resolution`), which the chosen mode is saved as. The headless build has
no window and takes the saved choices. For tests: `GTASA_PORT_SELECT=ok|exit|skip` (draw once and take that button,
or no window), `GTASA_PORT_SELECT_SHOT=<file.ppm>` (the window's pixels), `GTASA_PORT_SELECT_OPEN=0|1|2` (that list
open for the picture) and `GTASA_RENDERER=gles2|vulkan` (selected first); `ok-skip` and `ok-ask` are `ok` with the
"Don't ask again" box checked or cleared first, and `show` shows the window though that box is set. **Don't ask again**
(the user's request, 2026-12-15): a check box under the lists, `sa.ini`'s `[Display] SkipDeviceWindow`, also the
Other page's Start-up Window row (Show or Skip). With it, `PortSelectDevice` takes the saved choices without the
window, as `GTASA_PORT_SELECT=skip` does, unless its `DeviceWindowReason` finds one to show it (said on stderr, and
as the window's note when it has none): the last start's renderer never finished starting (`RendererStarting`, below),
a new crash report (`PortCrashNotice`, #5619), the saved display, mode or renderer isn't there (or the renderer didn't
start: `RendererNote`'s "didn't start"), or Shift or a pad's Back is held at the start. Shift is read from the X server
(`XQueryKeymap`, from the libX11 SDL loaded), which sees it whatever window has the focus; SDL's Wayland driver can't
read a key before the game has a focused window, so there only the pad's Back works. The box stays checked in the
window it brings back, so OK keeps skipping. Under the lists it shows what the last
start's renderer said (settings.ini's `RendererNote`, #4745): "Vulkan didn't start: \<reason\>" (the renderer stays
chosen), or that OpenGL ran in software. A start that ended while its renderer was starting (from OK to the renderer
running: a crash in the driver, a kill) leaves settings.ini's `RendererStarting` naming it, and the next window says
"Vulkan stopped the game while starting (a crash in its driver?)", with Vulkan still chosen.

**The flow across starts, the same in the clang Windows exe** (#4686, rv16). osw.cpp's dialog (NONMATCHING) keeps
its choices in the registry beside PC's values, as the port keeps them in settings.ini: `Renderer`, `Adapter` (the
port's `Display`), and the mode as the menu's resolution (gta_sa.set). A renderer that fails is said and kept, as on
Linux (the user's ruling, 2026-12-01: no other renderer is taken in its place): a message box with the reason
(RWMBR's `PortRendererFailure`, through the dispatcher's `PortRenderSetFailure`), then `RendererNote` in the registry
and a hidden note under the dialog's lists (control 1007) shown at the next start, growing the dialog by it. Before
this, the exe switched the saved renderer to D3D9 and said so, and only for a failure in RwEngineOpen: a failure in
RwEngineSetVideoMode or RwEngineStart said nothing. `RendererStarting` is the registry's too: written from WinMain
until the dialog opens and again from OK until RwEngineStart has returned, so a game ended in the dialog isn't taken
for a crash. Two differences stay: the exe chooses its renderer before RenderWare starts, so a different choice in
the dialog restarts the process (the mode chosen carried over, the dialog not shown again), where the port makes its
window after the dialog; and only the port's note says that OpenGL ran in software. The dialog's first list in the
exe names RWMBR's subsystem by its API ("OpenGL", "Vulkan"; it said "OpenGL" under Vulkan). Checked under wine
(the clang exe, lavapipe/llvmpipe) and in the port (Xvfb, bwrap), five starts each in one prefix / user folder:
a first start (D3D9 or OpenGL, 800x600x32 offered), 1024x768 and Vulkan chosen with the keys and run; the next start
offering both again; Vulkan with no driver (`VK_DRIVER_FILES` to a missing file): the message, the note, Vulkan still
chosen at the next start; OpenGL chosen from there, run, the note gone; and a start ended while its renderer started
(the port killed by SIGKILL the moment settings.ini named it; the exe's registry value set by hand), whose next
dialog said so.

**On real Windows, against D3D9** (#4689, rv17, 2026-12-03). The clang exe (`modern.py --link --opt` at 85081fafd,
with `scene-hook.patch`) on the user's laptop: the GTX 1050 (`gta_sa.exe`) and the HD 630 (another name), each
renderer chosen by `GTASA_SCENE_RENDERER`, in full screen from a fresh user folder (800x600 at the start). D3D9 here
is PC's own renderer in the same exe, so the three renderers draw the same scene from the same build. The game's
frame (`RwGrabScreen`: D3D9's front buffer, RWMBR's back buffer, both before the gamma ramp) is compared with
D3D9's (8x8-block means of the whole frame / the worst 4x3 region):

| scene, mode | GL, GTX 1050 | Vulkan, GTX 1050 | GL, HD 630 | Vulkan, HD 630 |
|---|---|---|---|---|
| grove-noon, 800x600 at the start | 0.7 / 1.2 | 0.5 / 1.0 | 0.6 / 1.1 | 0.6 / 1.0 |
| grove-noon, changed in play to 1920x1080, then 1024x768 | 0.5 / 1.2 | 0.7 / 1.5 | 0.5 / 1.2 | 0.6 / 1.4 |
| grove-noon, then 1280x1024 | 0.7 / 1.3 | 0.7 / 1.6 | 0.5 / 1.1 | 0.4 / 1.0 |
| grove-noon, then 800x600 | 0.7 / 1.2 | 0.6 / 1.1 | 0.7 / 1.5 | 0.6 / 1.2 |
| grove-noon, then 1920x1080 again | 0.6 / 1.7 | 0.6 / 1.8 | 0.7 / 1.7 | 0.6 / 1.3 |

Every other scene, from the same start: the whole frame's 8x8 difference at 800x600 / after a change in play to
1920x1080 (the menu at its start mode only; a blank cell wasn't run):

| scene | GL, GTX 1050 | Vulkan, GTX 1050 | GL, HD 630 | Vulkan, HD 630 |
|---|---|---|---|---|
| menu | 0.0 | 0.0 | 0.0 | 0.0 |
| grove-evening | 0.5 / 0.4 | 0.5 / 0.4 | 0.5 / 1.1 | 0.5 / 0.4 |
| grove-night | 0.5 / 0.8 | 0.9 / 0.8 | 0.9 / 0.5 | 0.5 / 0.4 |
| grove-fog (moving fog off) | | | 0.5 / 0.4 | 0.5 / 0.9 |
| car-close | 0.4 / 0.4 | 0.4 / 0.6 | 0.4 / 0.6 | 0.4 / 0.6 |
| skyline | 0.2 / 0.5 | 0.2 / 0.3 | 0.2 / 0.5 | 0.2 / 0.3 |
| shadow-noon | 0.7 / 0.4 | 0.7 / 0.4 | 0.3 / 0.8 | 0.3 / 0.8 |
| grove-hud | 0.7 / 0.5 | 0.5 / 0.4 | 0.6 / 0.5 | 0.5 / 0.5 |
| copcar-envmap | 0.6 / 0.7 | 0.4 / 0.5 | 0.6 / 0.9 | 0.4 / 0.6 |
| casino-envmap | 1.0 / 6.4 (a police helicopter in the GL run) | 0.2 / 0.2 | 0.0 / 0.2 | 0.0 / 0.0 |
| flamingo-envmap | 0.1 / 0.1 | 0.1 / 0.4 | | |
| restaurant-dual | 0.3 / 1.0 | 0.4 / 1.0 | 0.3 / 1.0 | 0.7 / 1.1 |
| fourdragons-env | 0.2 / 0.0 | 0.2 / 0.1 | | |
| underwater | 0.9 / 3.1 | 0.7 / 2.8 | 1.6 / 3.5 | 0.7 / 3.0 |
| fx-night | 2.4 / 2.4 | 2.5 / 2.5 | 2.5 / 2.5 | 2.5 / 2.5 |
| fx-infrared | 2.6 / 2.7 | 2.5 / 2.5 | | |
| fx-heathaze | 0.8 / 0.7 | 0.7 / 0.7 | 0.7 / 0.8 | 0.8 / 0.7 |
| fx-speed | 0.5 / 0.5 | 0.5 / 0.4 | | |
| fx-darkness | 0.2 / 0.2 | 0.2 / 0.2 | | |
| fx-grain | 2.7 / 2.6 | 2.7 / 2.7 | | |
| fx-water | 1.0 / 2.7 | 1.2 / 2.7 | | |
| fx-radiosity | 0.7 / 0.5 | 0.7 / 0.6 | | |
| fx-cctv | 0.3 / 0.4 | 0.3 / 0.4 | | |
| fx-fog | 0.5 / 1.3 | 0.6 / 0.8 | | |

What's left over 1 isn't the renderer. Every such difference has the same size in GL and Vulkan, and the difference
pictures show what it is:
- the grain (fx-night, fx-infrared, fx-grain): it reseeds from the clock, so it's noise; regions agree to 3.3 or less;
- the sea's moving surface and its ripple (underwater, fx-water), which move with the clock: more of the surface's
  detail shows at 1920x1080;
- CJ's pose and place (restaurant at 1920x1080: the worst region, 5.7, is CJ at the frame's edge);
- a police helicopter with a rappelling officer that came into casino-envmap's GL run on the GTX 1050 only.

- **The user's report** (Vulkan on the HD 630: a darker frame with only a rectangle lit, changing with the resolution
  setting, part of it stretched) **doesn't happen on current main.** That was #4780 (the post effects' front buffer
  left at the old mode's size), fixed by #4784. At every change, with all three renderers on both GPUs, the camera has
  the new mode's size (`mode 2 1280x1024 camera 1280x1024`), the display's mode changes (1920x1080 is the desktop's:
  its borderless window), Vulkan's swapchain is remade at the mode's size, and the frame is evenly filtered, with no
  lit rectangle, dark band or stretch.
- **No renderer differs from D3D9** in any of the 25 scenes or at any mode, on either GPU. Over the whole frame the
  difference is 0.0-0.9, which is edges, the peds and the car settling. Everything agrees: five resolutions in play;
  the lighting at noon, evening and night and in fog; the env maps (car, casino, Flamingo); matfx's dual pass
  (restaurant, Four Dragons); underwater; the HUD and menu; the real-time shadows; and every post effect.
- **Screen capture** (GDI's, of the panel's frame): GL and Vulkan are a uniform 11.7 levels brighter than D3D9 in every
  mode on both GPUs. This is PC's gamma ramp at the default brightness, which RWMBR applies at the swap (#4700). D3D9
  sets it as the display's hardware ramp, which capture doesn't see: D3D9's capture equals its front buffer (0.3), and
  through the ramp it equals Vulkan's capture (0.7). Whether the panel shows D3D9's ramp on Windows 11 can only be told
  by eye (the menu's brightness slider in full screen with each renderer), as before.
- **Frame rates** (the hook's last 100 settling frames, limiter off, 800x600): grove-noon on the GTX 1050 D3D9 112,
  Vulkan 96, GL 84; on the HD 630 D3D9 98, Vulkan 100, GL 88. Over every scene, against D3D9, on the GTX 1050
  Vulkan runs at 0.88-1.18x and GL at 0.82-1.02x; on the HD 630 Vulkan at 0.83-1.05x and GL at 0.81-1.09x. GL is the
  slowest of the three in most scenes. The interiors and underwater, which are lighter scenes, run at 110-140 for
  all three.
- **The mode list** follows D3D9's on both GPUs (#4767): 1920x1080x32 is index 22 for each renderer. In one HD 630 run,
  Windows also listed R5G6B5 modes first (1920x1080x32 at index 44), and in the next runs it didn't, with D3D9 or
  Vulkan. Both renderers build their list from the same enumeration, so a saved index means the same mode in both
  in each start. The variation comes from Windows, not from a renderer.
- **A crash that isn't the renderer's**: one HD 630 start (grove-hud, Vulkan) crashed in WinMain before its window
  opened. It started while the previous run's game was still exiting. PC's `isAlreadyRunning` (osw.cpp) found the
  previous instance's event but not its window, and then read `PSGLOBAL(m_field0)` while `RsGlobal.ps` was still NULL
  (PC has the same bug). The harness now waits for the previous game to exit, and the re-run matches (0.5 / 0.5).

### Audio (`port/linux/audio/`)

PC's five audio device units, `AEAudioHardwarePC`, `AEAudioChannel`, `AEStaticChannel_PC`, `AEStreamingChannel` and
`AESmoothFadeThread`, are compiled **as they are**: `include/prerelease/dsound.h` declares the DirectSound 8 interfaces
they call, and `audio/dsound_openal.cpp` implements them on OpenAL Soft (built when pkg-config finds an i386 `openal`
1.21 or later; `GTASA_PORT_AUDIO`: `auto`, `openal` or `null`). So everything above the device is PC's: the 48 software
channels with their 30/28 ms smooth fades (`GetCaps` reports no free hardware 3D buffers, so `Initialise` takes PC's
software path), the banks' sample rates through `CAEStaticChannel::SetAudioData` and its copies of a sound's loop, the
48000 Hz stereo stream on its two 0x60000-byte slots, and `CAEStreamingChannel`'s play times, which the cutscenes and
the radio follow. PC's bank and track loaders and its Vorbis decoder are generic code and read PC's data unchanged.

- **In the background** (the window without the focus or minimised) the audio stops as on PC: `WM_ACTIVATE`'s
  `PauseAllSounds` (the port's focus event, osw_linux.cpp) sets every channel's frequency to 0, and the stream thread
  pauses the stream and services nothing while `IsForeground` is false (`CAEStreamThread::MainLoop`). The main loop
  draws nothing and sleeps 100 ms a turn (WinMain's `Sleep(100)`), so the game uses next to no CPU. Quitting in the
  background used to hang: `CAudioEngine::Shutdown` waited for an ambience track (an interior's, a club's) to stop,
  which only the stream thread does, so a game closed from a task bar, killed from a terminal or ended with the
  session spun on one core for ever. It only asks the track to stop there now (#4427, lifeA; PC's code has the same
  wait). The game's clocks leave out the time away as well (`CTimer::StartWindowAway` and `EndWindowAway`, beside
  `PauseAllSounds` and `ResumeAllSounds`): the first frame back used to hold all of it in its non-clipped step, which
  a cutscene's clock and camera go by, so after 10 s away a cutscene was 10 s ahead of its paused track (#4427, focA;
  PC skipped the cutscene in that frame instead, since its `isForegroundWindow` was false until a frame had played;
  the Windows builds now return `ForegroundApp` there as the ports do, and carry on with it). A return during a
  cutscene doesn't ask for the pause menu any more: the request waited for the cutscene's end and hid the subtitles
  (`CHud::Draw`) all that time (#4427, focB).
- **A secondary buffer is an OpenAL source** playing a callback buffer (`AL_SOFT_callback_buffer`) that reads the
  buffer's memory at its play cursor. `Lock` hands out that memory, `GetCurrentPosition` and `SetCurrentPosition` are
  the cursor, `Play` with `DSBPLAY_LOOPING` wraps it, and `Stop` pauses the source, as DirectSound's keeps its place.
  The streaming channel refills the slot behind the cursor exactly as on PC.
- **Android's mapping, PC's numbers.** Android's `OALSource` is what stands where PC has an `IDirectSoundBuffer`
  (`AESmoothFadeThread.h`), and Android's `OALManagement` makes one source per sound and its decibels a gain. Its
  channel classes are PC's rewritten for its own data (MP3 banks, a 22050 Hz mono stream), so they're not taken: the
  port keeps PC's and gives them OpenAL underneath. Volumes in hundredths of a decibel are `10^(mB/2000)`
  (`DSBVOLUME_MIN` silent), the frequency is the source's pitch over the buffer's own rate, the device mixes at the
  primary buffer's 48000 Hz with the listener's gain at 1 (items 40-41), the device's own speakers (stereo, or the
  surround layout below) and no HRTF (item 45).
  The listener is at the origin facing +y with -z up (`InitialisePrimaryBuffer`) and the roll-off is 0 (the game
  rolls sounds off itself). Every buffer goes to the speakers as it is (`AL_DIRECT_CHANNELS_SOFT`): a 2D buffer (the
  stream, the silence) unchanged, and a 3D one panned by the port with DirectSound's software-3D law from its
  position and the listener's (#4771, [Real Windows results](#real-windows-results-4735)), not by OpenAL Soft.
- **Surround speakers and headphones** (#4427, surA). On PC, DirectSound's default 3D algorithm, which the game's
  software 3D buffers use, "pans the sound among the available directional speakers" when Windows' speaker setup is a
  surround one (DSBUFFERDESC's `DS3DALG_DEFAULT`), and is plain left/right panning on stereo speakers or headphones.
  Until surA the port always asked OpenAL Soft for stereo (`ALC_STEREO_BASIC_SOFT`), so on quad, 5.1 or 7.1 speakers a
  sound behind the player was heard ahead of him: OpenAL Soft writes stereo into the front pair of a wider output
  (WASAPI, CoreAudio, read in its 1.24.3 source), and PulseAudio copies it to every speaker on its side (measured on a
  5.1 null sink: ahead and behind -7.8 dB in all five speakers, the centre at -10.8 dB for a sound at the side). Now
  `Device::Open` asks for the device's own layout (`ALC_OUTPUT_MODE_SOFT` `ALC_ANY_SOFT`: the sink's channel map, or
  OpenAL Soft's `channels` setting) and keeps it if it's quad, 5.1, 6.1 or 7.1; anything else is stereo as before.
  On a surround layout a mono buffer reaches OpenAL Soft in the device's channels (`AL_FORMAT_51CHN32` and so on, on
  direct channels): a 3D buffer panned among the speakers by `SurroundGains`, a 2D one (and the stereo streams) in the
  front pair at unity, and nothing in the LFE. `SurroundGains` is the stereo law between the two speakers either side
  of the sound, at OpenAL Soft's speaker angles (5.1: 0, ±30, ±110; 7.1: 0, ±30, ±90, ±150; quad ±45, ±135): on a
  stereo pair at ±90° it's `PanGains` exactly (within 0.004 dB at 200,000 positions), the power is the same -4.8 dB,
  and what the law takes off the pan above, below and within 2.5 m is spread over every directional speaker, as the
  stereo law gives it to both channels. DirectSound's own surround law hasn't been measured (dslevels.exe on a Windows
  with 5.1 speakers would). `GetSpeakerConfig` reports the layout (`DSSPEAKER_5POINT1` and so on); PC stores it and uses
  nothing of it. `GTASA_PORT_SURROUND=0`, or `channels = stereo` in OpenAL Soft's alsoft.conf, keeps stereo.
  - Measured with `dslevels` on the port's `dsound_openal.cpp` (OpenAL Soft 1.24.3, a private PulseAudio's null sinks,
    each made the default sink, its monitor recorded), levels in dB against the source per speaker:

    | case | 5.1 before (FL FR FC SL SR) | 5.1 now | 7.1 now (FL FR FC BL BR SL SR) | quad now (FL FR BL BR) |
    |---|---|---|---|---|
    | 2D mono buffer | 0.0 in all five | 0.0 0.0 | 0.0 0.0 | 0.0 0.0 |
    | 3D ahead, 10 m | -7.8 in all five | FC -4.8 | FC -4.8 | -7.8 -7.8 |
    | 3D 90° right, 10 m | FR -4.8, FC -10.8, SR -4.8 | FR -10.7, SR -6.1 | SR -4.8 | FR -7.8, BR -7.8 |
    | 3D 45° right, 10 m | FL -10.1 FR -6.3 FC -8.0 SL -10.1 SR -6.3 | FR -5.8, SR -11.9 | FR -6.1, SR -10.8 | FR -4.8 |
    | 3D behind, 10 m | -7.8 in all five | SL -7.8, SR -7.8 | BL -7.8, BR -7.8 | BL -7.8, BR -7.8 |
    | 3D above, 10 m | -7.8 in all five | -11.8 in all five | -13.3 in all seven | -10.8 in all four |
    | 3D 90° right, 1 m | | FL -14.0 FR -11.3 FC -14.0 SL -14.0 SR -8.6 | SR -8.0, the rest -15.5 | -13.1 -9.4 -13.1 -9.4 |

    The LFE is silent in every case, before and after. Stereo, a headphone sink (`device.form_factor=headphones`)
    and a mono sink give the same 29 cases as before to 0.1 dB (the stereo output and win1's Windows column above;
    on mono PulseAudio averages the two channels, so a sound at 90° is at -10.8 dB, in phase). The game itself, on
    5.1 and 7.1 sinks, opens a 6- and 8-channel stream and keeps the intro's stereo stream in the front pair.
  - **HRTF stays off, as on PC.** The port asks for `ALC_HRTF_SOFT` false and a basic-stereo output mode, and
    OpenAL Soft takes the application's attributes over its own settings: on a headphone output, where it would turn
    HRTF on by itself (`stereo-mode = headphones`, as a headphone port or form factor sets it), and with
    `stereo-encoding = hrtf` in its config, the port's context has HRTF off (`ALC_HRTF_STATUS_SOFT` 0), where a
    context without those attributes gets HRTF. PC's software 3D has no HRTF either (`DS3DALG_NO_VIRTUALIZATION`),
    and the port's sounds reach OpenAL Soft already panned on direct channels, which HRTF wouldn't place anyway.
- **EAX on EFX** (#4455): a 3D buffer's `IKsPropertySet` takes the EAX 4.0 properties PC sets, so `InitialiseEAX`
  leaves `m_nDA8` at 1 as on a card with EAX, and `UpdateReverbEnvironment`'s zone and interior reverbs
  (`CAEAudioEnvironment::GetReverbEnvironmentAndDepth`) are heard. FXSlot0 is one EFX auxiliary slot holding an EAX
  reverb effect: `EAXREVERB_ENVIRONMENT` loads the environment's preset into it (OpenAL Soft's `efx-presets.h`:
  Creative's 26 EAX environments in EFX's units, in eax.h's order), which, as in EAX, sets every reverb parameter,
  and `EAXREVERB_ROOM` (the zone's depth × 100) is its gain in mB. A 3D buffer sends to the slot at EAX's default Room
  of 0, and `UpdateEnvironmentWithSoundType`'s `EAXSOURCE_ROOM` (0, or -10000 for unpausable front-end sounds) is
  that send's gain; a 2D buffer (the stream) has no EAX, as PC's `LOCSOFTWARE` stream has none. OpenAL Soft's own
  EAX emulation (`EAXSet`, the `ALSOFT_EAX` build option) is built for Windows only, so the nix package has none and
  the port maps the few properties itself. On PC the reverb was heard only with an EAX card (the hardware 3D path);
  the port gives it on the software path's 48 channels, as such a card would. `GTASA_PORT_EAX=0` plays as a card
  without EAX: no `IKsPropertySet`, `m_nDA8` 2, no reverb.
- **EAX's levels and width** (#4923, snd2). The send carries the dry path's -4.8 dB and takes back the +3 dB that a
  stereo source's two channels add in phase in OpenAL Soft's reverb input, so a Room is the reverb's level against the
  sound's own direct path, as in EAX (until #4923 the reverb was 7.8 dB too loud for a sound ahead, 5.9 dB at 90°).
  OpenAL Soft's tails come out decorrelated (L/R correlation 0.5) and a voice's tail swings by up to ±10 dB between
  speakers in 5 ms blocks, which between syllables and footsteps is heard as the sound hopping from side to side (the
  user's A/B: gone with `GTASA_PORT_EAX=0`). Both tails' pans (`AL_EAXREVERB_REFLECTIONS_PAN`, `LATE_REVERB_PAN`, zero
  in every EAX preset) are focused 0.7 towards the front, which on the port's stereo output brings the channels
  together (correlation 0.98): no 5 ms block of a tail is more than 3 dB off the middle, and the presets' levels,
  delays and decays are unchanged. `GTASA_PORT_EAX_FOCUS` (0 to 1) sets the focus; 0 is EAX's full width. The game's
  presets have no echo or modulation depth (only UNDERWATER modulates), so neither causes it, and the per-frame
  positions don't either: a still source's tail swings as much as one jittered 20 cm a frame.
- **Not EAX outdoors, the Doppler shift** (#4923, snd3). The user still heard peds' voices sound wrong outdoors after
  #4928. EAX can't be it there: PC sets FXSlot0's Room to -10000 mB (`AE_ENVIRONMENT_NOREVERB`, depth -100) wherever
  no audio zone is active on the main map, the only other EAX calls are each sound's source Room (0, or -10000 for
  unpausable front-end sounds), and PC sets no obstruction, occlusion or direct filter. A run's per-frame trace of
  every DirectSound and EAX call at Grove Street, with CJ walking a loop and looking round, gave Room -10000
  throughout, and the same calls replayed through `dsound_openal.cpp` with EAX on and off differ no more than two EAX-off
  replays do (`eaxtail.py` with Room -10000: identical, tail silent). What the trace showed instead is PC's own
  frame-rate dependence (GTA_FIXES, now always built): with the frame limiter off, `SetFrequency` on a speech
  line jumped by a median 18 cents (90th percentile 82, up to 2 semitones) from one frame to the next, back and forth
  on 30% of frames, as `CAESound`'s Doppler speed came from the integer milliseconds between frames 0-2 ms apart.
  Fixed, the steps are 0.6 cents (90th percentile 3.6) with no back-and-forth; at 30 fps they were under 4 cents
  before. The camera in those runs moved smoothly (no back-and-forth steps in 14000 frames at 160 fps).
- **The radio's bass EQ** (#4631): `SetFX` takes DirectSound's ParamEq effects on a `DSBCAPS_CTRLFX` buffer (the
  stream's, while it isn't playing, as DirectSound requires) and `GetObjectInPath` hands out each band's
  `IDirectSoundFXParamEq`. Each band starts at the DMO's defaults (8000 Hz, 12 semitones, 0 dB: flat) and
  `SetAllParameters` refuses values outside the DMO's ranges and keeps the band, as `InitialiseEQ`'s zeroed
  `BASS_EQ_NORMAL` bands are refused on PC. The bands are peaking biquads (the audio EQ cookbook's, bandwidth in
  octaves) run on the samples as the source reads them, as DirectSound runs its effect DMOs on a buffer's data. Not
  EFX: its equalizer's lowest peaking band starts at 200 Hz and its effects are sends beside the dry path, while
  `aBassEqParams` wants 80 and 180 Hz bands on the dry path.
- **No output at the start** (#4427, devA): with no output device at all (a headless box, a sound server with no
  sinks) `alcOpenDevice` fails. Until devA that failed `EAXDirectSoundCreate8`, so `CAEAudioHardware::Initialise`
  failed, as it does on PC without DirectSound, `CAudioEngine::Initialise` returned before making the event volumes,
  and WinMain went on (`InitialiseCoreDataAfterRW`'s result isn't read): the game crashed at the menu's first sound
  (`CAEFrontendAudioEntity::AddAudioEvent` from `SwitchMenuOnAndOff`, SIGSEGV in game state 7), on PC as on the ports.
  Now the game's device opens without an output: its buffers keep their memory and play silently on the watcher's
  clock (as a lost device's do, below), EAX takes its properties (the reverb, each source's Room) and keeps them, and
  once a second the watcher tries the default output again. When one appears, it opens it with the same attributes,
  gives every buffer its source (volume, pitch and EAX send as set), plays those that are playing and loads the reverb.
  Measured with no sink at the start, one loaded 40 s in: the game loads fpsF's save and plays at 30 fps in silence,
  the radio's track running on, and 0.3 s after the sink (the watcher tries once a second) 23 buffers get their
  sources and the sound plays. The movies' own device still fails without an output, and they play on the monotonic
  clock (below). `ALSOFT_DRIVERS=null` runs the game silently with a device, as before.
- **A lost device** (#4427, devA): when the output goes away mid-game (a USB or Bluetooth headset unplugged, HDMI
  off, the sound server's last sink removed), OpenAL Soft disconnects the device (`ALC_CONNECTED` false) and stops
  every source. Until devA the port stayed so: silent until the game was restarted, even once the output was back,
  and the stream's track stood still (the radio, the cutscene's and the ambience's play times froze; the streaming
  channel sat in `STREAM_STATUS_STARTING`). No hang, no crash, no CPU spin: the game ran on at 30 fps. Now
  `Device::Watch`, a thread of the device's, checks `ALC_CONNECTED` every 20 ms; while the device is lost it plays
  each buffer silently (its callback run on the clock at its rate and pitch, the output dropped, so cursors, loops,
  the ends of sounds and the stream's refills and play times go on as heard), and `GetStatus` reports a buffer
  played and not stopped as playing, as DirectSound's software buffers do. Once a second it reopens the device on the
  default output (`alcReopenDeviceSOFT`, OpenAL Soft 1.22 or later; `alcResetDeviceSOFT`, which tries to reconnect
  since 1.20, before that), then plays the buffers that are playing again, and the silent clock runs until the new
  output's mixer starts (`ALC_DEVICE_CLOCK_SOFT` moves: about 1.5 s on a fresh PulseAudio null sink). Measured on the
  x86-64 port with OpenAL Soft 1.24.3 on a private PulseAudio of null sinks, fpsF's save, `pactl` removing every
  sink for 10 to 20 s and loading one back: in a car with the radio, mid-cutscene (SWEET1's), with the safehouse's
  ambience and in the menu, the device is reopened within a second of the sink, and the sound plays again from where
  the track would have been once the output starts (1.7 to 1.9 s on a fresh null sink).
  With another sink left, or the default sink changed, PulseAudio moves the stream itself and the device is never
  lost (the same before and after). PC has no such case: its software DirectSound buffers have no lost state
  (`CAEAudioChannel::Lost` waits out `DSERR_BUFFERLOST`, a lost hardware buffer).
- **The default output changing** (#4427, devA): a headset plugged in makes it the default output. On Linux the sound
  server moves the game's stream to it (PulseAudio does, OpenAL Soft opening the default without
  `PA_STREAM_DONT_MOVE`; measured: the stream follows `pactl set-default-sink` both ways, without a gap). On Windows,
  PC's DirectSound follows it (Windows 7's automatic stream routing), but OpenAL Soft's WASAPI backend stays on the
  device it opened: its `OnDefaultDeviceChanged` only notes the new default and sends an event. Its CoreAudio backend
  (macOS) does the same: it binds a HAL output unit to the default's device id at open. So the game's device listens
  for `ALC_SOFT_system_events`' default-device change (OpenAL Soft 1.24) and the watcher reopens it on the new default
  output (`alcReopenDeviceSOFT`; the sources play on, the silent clock covering the new output's start). On by default
  on Windows and macOS; `GTASA_PORT_AUDIO_FOLLOW=1` turns it on elsewhere, `0` off. On Linux it costs
  a gap the server's own move doesn't: measured with it on, the stream followed `set-default-sink` each time, the
  second time with 1.9 s of silence while the null sink started (the track ran on).
- **Levels, measured** on the wave writer (#4631): a 2D buffer at 0 mB plays at unity (white noise at -17.0 dB RMS
  comes out at -16.8 dB). A 3D buffer at 0 mB in front of the listener comes out 5 dB lower in each channel, 90° to
  one side -0.8 dB in the near channel and -15.3 dB in the far one, behind -8 dB (OpenAL Soft's basic stereo
  panning), and `+x` (the camera's right in the game's camera-relative positions) is the right channel. That was
  3.3 dB louder ahead and 4.9 dB at the side than Windows' DirectSound, and panned harder (measured on real Windows,
  [Real Windows results](#real-windows-results-4735)). **Since #4771 the port pans 3D buffers itself with
  DirectSound's software-3D law**, fitted to 28 cases measured on Windows: -4.8 dB constant power, -7.8 dB in each
  channel ahead and behind, one channel only at 90°, narrower within 2.5 m. A mono 2D buffer plays at unity in each
  channel, as on Windows. OpenAL Soft's panning and its listener aren't used.

### User tracks

PC's user track player, `AEUserRadioTrackManager.cpp`, is compiled **as it is** when pkg-config finds FFmpeg
(libavformat, libavcodec, libswresample: the system's, `GTASA_PORT_USERTRACKS`: `auto`, `ffmpeg` or `null`, #4460):
the menu's "Scan user tracks" and the automatic scan at start (`m_PrefsAutoMediaScan`) run its `writeUtraxThread` over
`User Tracks/` in the [user folder](#folders), writing `sa-ufiles.dat` (the paths) and `sa-utrax.dat` (each track's
place in it and type) there as on PC; the MP3 player's play modes (radio, random, sequential), the last track, the
7-second minimum and `CreateDecoder`'s choice of decoder by extension are PC's. `.ogg` and `.wav` go to PC's
`AEVorbisDecoder` and `AEWaveDecoder` (16-bit stereo WAV only, as on PC). What PC hands to Windows,
`audio/usertracks_ffmpeg.cpp` does on FFmpeg, behind the same classes and functions:

- `CAudioFileQT` (QuickTime on PC: `.mp3`, `.aac`, `.m4a`, `.mov`) opens the file by its path, as QuickTime's
  `NewMovieFromFile` does, and gives 16-bit stereo at 44100 Hz, PC's sound converter output;
- `CAudioFileWindowsMedia` (`AEWMADecoder.cpp`'s, wmvcore on PC: `.wma`, `.wmv`) reads the track through its
  `CAEDataStream`, as wmvcore's sync reader reads the stream it's given, and gives 16-bit stereo at the track's own
  rate. PC refused a track that wmvcore didn't give as stereo; FFmpeg's resampler plays a mono one as stereo;
- `loadQuickTime` and `loadWmvcore` say whether FFmpeg is there ([loaded at run time](#ffmpeg-at-run-time), #5663),
  so InitializeUtrax offers both, and `.mp3` stays QuickTime's; without it PC's own code leaves `.mp3`, `.aac`,
  `.m4a`, `.mov`, `.wma` and `.wmv` out of the scan, as on a PC without QuickTime or Windows Media, and `.ogg` and
  `.wav` still play.

The port's Win32 subset gained what the scan calls: `FindFirstFileA`/`FindNextFileA`/`FindClose` (a folder's entries
matching the mask without case, sorted by name without case as NTFS lists a folder, so the tracks are numbered as on
Windows; readdir's order is the file system's own), `GetFileAttributesA` (folder or file), `TerminateThread`
(`CancelScan`'s, which nothing calls: a pthread cancel) and `CoUninitialize`. Windows' shortcuts (`.lnk`, the shell's
`IShellLinkA`) have no Linux form: `RetrievePathFromShortcutFile` finds nothing under `PLATFORM_LINUX`, and a symbolic
link in `User Tracks/` stands for one (stat follows it, so it's scanned as the file or folder it points to). FLAC and
other extensions PC's table (`audioFileTypes`) doesn't list are left out of the scan, as on PC.

One fix in PC's code for the ports (`GTA_PORT`): `readSaUtraxDat` and `GetTrackPath` test the `FILE *` CFileMgr
gives as an `s_native` for `<= 0`/`< 0`. On 32-bit Linux a FILE from the stream thread's malloc arena is above 2 GB, so
the test took it for a failure and every track failed to open; the ports test it for NULL. Since #4849 the ports'
CFileMgr hands out every file as its `FILE *` shifted right one bit (FileMgr.cpp's `FILE_HANDLE`/`HANDLE_FILE`), always a
positive number, so PC's `<= 0` and `> 0` tests on CFileMgr handles hold everywhere (the NULL tests here still do). The
same test in `CDecisionMakerTypesFileLoader::LoadDecisionMaker` had left every decision maker empty whenever the game's
FILEs came from above 2 GB: the player's group ignored the leader getting into a car and stood at his door.

Seen on PC's own code paths, not the decoders' (they happen with PC's WAV and Vorbis decoders too), and left for
follow-ups: a track at another sample rate than the one before it (a 22050 Hz one after 44100) goes silent, as
`CAEStreamingChannel::Service`'s switch `Stop(false)`s the buffer through a smooth fade that stops it again after the
switch's `Play` (#4696); and starting the MP3 player can stall with its first track prepared and never played (the radio
starts the stream from the last frame's status, `RADIO_WAITING_TO_PLAY`, before the stream thread has taken the new
track; #4697).

To hear nothing and check the sound, render it to a file with OpenAL Soft's wave writer, which runs in real time:

```sh
printf '[general]\ndrivers=wave\n[wave]\nfile=/tmp/gta.wav\n' > /tmp/alsoft.conf
python3 port/linux/tools/xvfb-check.py build/linux/gta_sa <the game's folder> --windowed --seconds 80 \
  --env ALSOFT_CONF=/tmp/alsoft.conf --env ALSOFT_DRIVERS=wave --env GTASA_PORT_PLAY=1
```

### Input

PC's input code runs as it is: the keys come from the window's messages, and the mouse and pads from DirectInput 8,
which `platform/dinput_port.cpp` implements on the window layer (#4461), its pads through `dinput_pads.cpp` on
`pads_sdl2.cpp`'s SDL game controllers. The Windows exes read their pads through the same two files since #5638 (their
window, keys and mouse stay Win32's and DirectInput's): what's said below of the pads holds there too. So the bindings, `gta_sa.set`, the mouse's
sensitivity and inversion, the pad's axes and its default buttons, and the menu's "Redefine controls" are PC's.

- **Keys:** SDL's key events go to `RsKeyboardEventHandler` as MainWndProc's `WM_KEYDOWN`/`WM_KEYUP` send them,
  translated as `gtaTranslateKey` translates Windows' virtual keys (the shift keys through `gtaTranslateShiftKey`).
  SDL's text input is off: the game reads keys, never `WM_CHAR`, and an input method mustn't take them.
  A key's code is its unshifted character in the layout, as `MapVirtualKeyA` gives it to PC (a letter in capitals):
  AZERTY's Z key is `Z` and its number row `& é " ' ( - è _ ç à`, which PC's French defaults bind (`é`, the 2 key, to
  the sub-missions). SDL 3's default gives that row as digits, so the port asks it (`SDL_KEYCODE_OPTIONS`) for only
  its other default, Latin letters on a non-Latin layout; classic SDL 2 gives digits there. A number-row key whose
  character is past Latin-1 (Czech's, Lithuanian's) is its digit, where it would have no code at all (#4427).
- **Mouse:** osw.cpp's `DInput_InitMouseDevice`, `DInput8_GetMouseState` and `DIReleaseMouse` are kept in
  `osw_linux.cpp` as they are; `CPad::UpdateMouse` reads `DIMOUSESTATE2`'s movement, wheel (120 a notch) and five
  buttons from SDL's relative motion. The wheel turns as the device does, positive away from the player, as
  DirectInput's count: SDL's wheel under the system's "natural" scrolling (macOS's default, a Wayland compositor's
  setting), which comes reversed and marked `SDL_MOUSEWHEEL_FLIPPED`, is turned back (#4427). The cooperative level is PC's: leaving the menu for the game in a full-screen
  mode makes the mouse exclusive (`CMenuManager`'s `DInput_InitMouseDevice(true)`), which the port turns into SDL's
  relative mode while the device is acquired (no cursor, kept in the window, so the camera turns without end, on
  Wayland through its pointer-constraints); opening the menu makes it non-exclusive again, and the cursor is free.
  The port's play holds the mouse that way too, in a window or full screen (`PortWindowHoldMouse`, #5357): PC keeps
  the cursor in by re-centring it each frame (`Idle`'s `RsMouseSetPos`), which a window can't count on under Wayland
  (no client warps there; SDL 3 only turns the warps into relative mode itself when two come within 30 ms, which the
  30 fps limit's frames don't, and not again after a focus change). The menu, and the window losing the focus, free
  it; while it's held the game's warps only say where the cursor goes when it's freed.
  Every count reaches the game, at every frame rate (#5525, measured: XTest counts on X11, a virtual pointer's on
  Wayland's locked pointer through sdl2-compat over SDL 3, 30 fps to uncapped). `SDL_GetRelativeMouseState` sums a
  frame's motion, and sdl2-compat's integer mouse mode keeps fractions of a count (a touchpad's, 0.25 or 0.3 an
  event) until they make a whole one, so nothing is lost or rounded away. Each count turns the camera by PC's fixed
  step, the same at every frame rate: 2.5 × FOV / 80 × the menu's Mouse Sensitivity across (0.0055 rad, 0.31°, on
  foot at PC's default 0.0025), 1.6 times that up and down. A slow hand gives a count every few frames, and each shows
  as one step of that size (15 pixels on a 4K screen). So the default is now a quarter of PC's, 0.000625 (0.078° a
  count, 3.75 pixels at 4K; #5525), for settings made fresh: a gta_sa.set keeps its own speed, PC's default included,
  until the slider is moved or the controls screen's defaults are restored. The menu's slider has 16 places 2^(1/3)
  apart (#5525: PC's went down in 15 equal steps to an eighth of its default), from 0.02° a count up to PC's highest,
  0.63°: the default is place 6, PC's default place 12 (six places up). Three places down halve the step, and with
  the mouse's DPI doubled to match, the turn per inch is the same in steps half as large.
  The system cursor is hidden over the window, as `WM_SETCURSOR` hides it (the menu draws its own). In a full-screen
  window the menu's mouse position is mapped from the window to the mode's size, through the rectangle the renderer
  scales the game to (`WM_MOUSEMOVE`'s position is the mode's on PC), and `SetCursorPos` back.
- **Pads:** osw.cpp's `diPadInit`, `initPads`, `diPadEnum`, `diPadSetRanges` and `CapturePad` are kept as they are:
  DirectInput's enumeration gives SDL's pads (two at most, as PC takes), with their ranges (-2000 to 2000), POV,
  `DIPROP_VIDPID` and capabilities, `InitDefaultControlConfigJoyPad` binds the defaults, and `CapturePad` feeds
  `m_NewJoyState` and the sticks each frame. DirectInput names its properties by small integers cast to a GUID
  reference (`MAKEDIPROP(4)` is `DIPROP_RANGE`); the stand-in `dinput.h` makes them objects of their own instead,
  since clang took the device's `&property != &DIPROP_RANGE` against a reference to address 4 as always true on
  x86-64 and arm64 ([x86-64](#x86-64), #4719). A pad SDL knows as a **game controller** is given as the pad PC's
  defaults and menus are written for, a PlayStation 2 pad on a USB adapter (`UpdateJoyInConfigMenus_ButtonDown` names its
  buttons): button 1 the east face button (circle), 2 south (cross), 3 west (square), 4 north (triangle), 5 and 6 the
  left and right triggers (L2, R2, held past 0.3), 7 and 8 the shoulders (L1, R1), 9 back (select), 10 and 11 the
  stick clicks (L3, R3), 12 start, 13-16 the d-pad's up, right, down and left; the left stick is X and Y, the right
  stick Z and Rz, the pair `CapturePad` takes for the right stick (an Xbox pad through Windows' own DirectInput has its
  right stick on Rx and Ry, which PC's code ignores). Any other joystick is given as SDL has it: axes in order, its
  buttons, its first hat as the POV.
- **Start opens the pause menu** (#5547, the Linux and macOS ports): PC opens and closes the menu only on the
  keyboard's Escape; `CMenuManager::SwitchMenuOnAndOff` takes pad 0's JOY12 (Start) just pressed as Escape too, unless
  the player bound an action to JOY12 in the controls menu. On Windows only while the pads are SDL's (#5638): with
  PC's DirectInput pads (no `SDL2.dll`) the numbers are the driver's and JOY12 is seldom Start (R3 on a DualShock 4,
  a DualSense and most PlayStation 2 USB adapters; an Xbox pad has no JOY12), so Escape alone, as on PC (#5571). Nor for a joystick SDL has no game controller mapping for (a wheel, a
  flight or arcade stick, given with SDL's own button numbers, where JOY12 is just its twelfth button): the port's
  DirectInput gives a game controller the gamepad type (`DI8DEVTYPE_GAMEPAD`) and any other joystick a joystick's, and
  only a gamepad's Start opens the menu (#4427, rev4).
- **Only game controllers** (#4644): DirectInput's `EnumDevices(DI8DEVCLASS_GAMECTRL)` gives PC game controllers
  only, but SDL lists every device with joystick-like controls, including a keyboard's or mouse's HID "System
  Control"/"Consumer Control" interface (a ZSA ErgoDox EZ's, 3297:4976, became pad 0 and its state skipped the
  movies). The port offers a joystick only if SDL has a game controller mapping for it (`SDL_IsGameController`) or knows
  it as a game device (`SDL_JoystickGetDeviceType`: gamepad, wheel, arcade or flight stick, throttle, dance pad,
  guitar, drum kit); one of unknown type with no mapping is skipped, with a `SDL2: skipped joystick` line on stderr
  saying why. A real joystick SDL knows neither way is skipped too: a mapping for it makes it a game controller.
- **A pad SDL doesn't know, or knows wrong** (#5547): each pad's line on stderr at the start and after each hot-plug
  gives its name, vendor and product ids, SDL type, GUID and SDL's mapping (`SDL2: pad 0: <name> (<vid:pid>, type
  gamecontroller, GUID 0300...), a game controller, mapping <GUID>,<name>,a:b0,...,start:b6,...`), or says it has
  none (`a joystick with no game controller mapping`, its buttons passed as SDL numbers them); a skipped joystick's
  line has its GUID too. A player's own mappings go in `gamecontrollerdb.txt` in the user folder, one line per pad in
  SDL's format (`<GUID>,<name>,a:b0,b:b1,...,start:b6,platform:Linux,`, as SDL's community database and its mapping
  tools write them), read at the first enumeration (`SDL2: game controller mappings read from ...`): a line for a
  GUID SDL has no mapping for makes that pad a game controller, and one for a GUID SDL knows replaces SDL's (a
  Bluetooth pad whose Start comes as SDL's Back). SDL's own `$SDL_GAMECONTROLLERCONFIG` and
  `$SDL_GAMECONTROLLERCONFIG_FILE` work as SDL documents them, and win over the file. Checked with the test pads:
  an `unknown` joystick, skipped with its GUID, became pad 0, a game controller, through a line in the file; the test
  pad with a mapping (in `$SDL_GAMECONTROLLERCONFIG`) that puts Start on SDL's Back gave the game JOY9 for its Start
  button, and a line in the file with `start:b5` made its button 5 the game's JOY12.
- **Hot-plug** (#4641, the port's, and the Windows exes' since #5638: PC finds its pads once, in WinMain): when SDL
  reports a pad unplugged or a game controller plugged in, `src/Game/win/PadDevices.cpp`'s `ReenumeratePads` releases PC's two pad devices and runs `diPadInit` again
  (which gives a new pad 0 `InitDefaultControlConfigJoyPad`'s defaults), then puts back the joypad bindings saved in
  `gta_sa.set` as WinMain's `ControlsManager.LoadSettings` reads them: only the `JOY_STICK` column (the keys and mouse
  stay as they are), and only if the file has at least one joypad binding (one saved while no pad was ever plugged in
  has none, and the defaults stay). The held buttons are cleared. `pads:` lines on stderr say what was done.
- **Rumble** (#5638, every platform): PC's `CPad::StartShake` (a gun's recoil, a crash, an explosion, the lightning,
  a script's `SHAKE_PAD`) sets `ShakeDur` (milliseconds) and `ShakeFreq` (0-255, its strength), as the PlayStation 2's
  did, and nothing on PC plays them. `PadDevices.cpp`'s `ProcessPadShake`, once a frame after `CapturePad(0)`, starts
  the pad's motors (`SDL_GameControllerRumble`, both at `ShakeFreq` × 257) for a new shake's duration and counts
  `ShakeDur` down in real time, so a shake that comes while one plays compares with what's left of it; the motors stop
  when it's over and while the menu is open. CPad 0 shakes the first pad, CPad 1 the second. PC's own
  switch, `m_PrefsUseVibration`, gates every `StartShake`: PC sets it on in `CMenuManager`'s constructor, with no menu
  row and no place in `gta_sa.set`. Controller Setup's **Vibration** row (the user's choice, 2026-12-11; PC's own text
  `FEC_VIB`, left from the PlayStation 2's menu) sets it, on by default, kept as Vertical Sync is in settings.ini (the
  Windows registry) as `Vibration` (`0` off; written as `1` when missing); Restore Defaults turns it on, and turning it
  off stops a shake that plays. Each pad's first shake and its first failure are logged without `$GTASA_PORT_TRACE`
  (`SDL2: pad 0 rumble 32896/32896 for 240 ms: done`, or `failed, <SDL's error>`, or `(SDL says the pad has no
  rumble)`), so a pad that doesn't shake can be told apart from a game that didn't ask. `$GTASA_PORT_TRACE` logs each call
  (`SDL2: pad 0 rumble 32896/32896 for 240 ms`).
  **A pad that doesn't shake:** some Xbox One and Series pads accept rumble under the kernel's `xpad` driver and don't
  move. The user's Xbox One pad (045e:02d1, USB) is one: `fftest /dev/input/eventN` uploaded and played its strong and
  weak rumble with no error, and nothing was felt, while the game's log said `done`. The `xone` driver (on NixOS
  `hardware.xone.enable = true;`) or a Bluetooth connection usually fixes it. `fftest` (linuxconsoletools) checks a pad
  outside the game.
- **The pad's own button glyphs in the prompts** (#5634, every platform; not PC's). PC names a pad's button in a key
  token (`~k~~VEHICLE_ENTER_EXIT~`) as `JOY4`, and with its default control method (mouse and keys) names the
  keyboard's key even while a pad plays. Now, while a game controller is the device last used, the token is the pad's
  own button, drawn inline as a glyph. This covers the help box, mission texts, menus, and Controller Setup's joypad
  column (always, while the first pad is a game controller). A key, a mouse button or the mouse moved brings PC's
  names back.
  - **The family** is `SDL_GameControllerGetType`'s (`pads.h`'s `PortPadFamily`):
    - Xbox 360; Xbox One and Series;
    - PlayStation 3, 4 and 5;
    - Switch Pro and a Joy-Con pair; one Joy-Con held sideways;
    - generic, for any other game controller. Luna, Stadia and Shield count as generic: their face buttons are drawn
      by place.
    A joystick SDL has no mapping for keeps PC's names.
  - **The button** is a joypad binding's DirectInput number, taken back through the PlayStation 2 adapter layout to
    SDL's button (`PortPadButtonOf`). On a Nintendo pad it's the button whose label is A, B, X or Y, by
    `SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS`.
  - **Moves the sticks make** (`GO_LEFT`, `VEHICLE_STEER_UP`, the turret, the first-person look) have no joypad
    binding on PC, so they're drawn as the left or right stick pushed that way.
  - **Drawing.** `src/Game/Renderer/PadGlyphs.cpp` makes each token a one-byte glyph token, `~` + `0x80`+glyph + `~`.
    `CFont` draws it in the box PC gives its PS2 button symbols, square on the screen (wider by Widescreen's 2D
    scale, #5554). `GetStringWidth` counts its width, so lines wrap and boxes fit; PC's own tokens still measure as
    nothing.
  - **The art.** It's `assets/models/padbtns.txd`: one 512 x 256 texture per family, mipmapped, drawn by
    `tools/pad-glyphs.py` from shapes and a stroke font of its own. The releases put it in every archive's `models/`.
    Without it, the log says so and PC's names stay.
  - **Testing.** `$GTASA_PORT_TEST_PAD`'s virtual pad is SDL's VIRTUAL type, which is generic. With sdl2-compat 2.32
    (SDL 3), a virtual pad stays VIRTUAL whatever vendor and product it's given, so the other families can't be faked
    through SDL there.
- **The window's events while PC has no message loop** (#4742): PC services its window's messages only in WinMain's
  loop and a few `MessageLoop` calls; its title fades (`GS_START_UP`'s two titles, about 1,100 frames, 10-20 s at
  vsync; gone since #5539, and the title around the first load now reads its messages), the start's other fades and
  the loading screens draw with none. A Wayland compositor pings its clients
  (`xdg_wm_base.ping`; Hyprland and GNOME every few seconds) and calls one that doesn't answer for a few seconds not
  responding, as did the user's Hyprland after the selection window. The port reads the window system's events
  (`SDL_PumpEvents`, `PortWindowKeepAlive`) from the main thread when none were read for 100 ms, at each present
  (`psCameraShowRaster`) and every 100 ms of a wait on the render queue's thread (`OS_SemaphoreWait` in
  `renderer/glue/rwmbr_os.cpp`: a swap that blocks, the backend's pipelines). That only queues them: `MessageLoop`
  hands them to the game as before, as Windows' messages wait for `PeekMessage`. `$GTASA_PORT_TRACE` prints each gap
  of 200 ms or more between two pumps (`SDL2: no event pump for ...`) and the longest at the end.
- **The clang Windows exe's waits on the render queue answer the window** (#4763): RWMBR's queue thread presents
  (`SwapBuffers`, the Vulkan swapchain) to osw.cpp's window, which the main thread owns, while the main thread waits
  for it (`RenderQueue::Flush`/`Finish`, the thread's end). A driver whose present sends the window a message and
  waits for the answer would deadlock a plain `WaitForSingleObject`, so the Win32 `OS_SemaphoreWait` and
  `OS_ThreadWait` in `renderer/glue/rwmbr_os.cpp` wait with `MsgWaitForMultipleObjects(QS_SENDMESSAGE)` and dispatch
  only sent messages (`PeekMessage(PM_QS_SENDMESSAGE)`); posted input stays for `MessageLoop`. Under wine a test
  `SendMessage(window, WM_NULL)` in the swap hung the old form at the first loading screen
  (`CLoadingScreen::DisplayPCScreen` -> `RwCameraShowRaster` -> `RenderQueue::Finish`) and plays with this one. The
  suspected cause of OpenGL's hang after "Start Game" on the user's GTX 1050 and Vulkan's start on the HD 630 (#4762's
  real Windows runs), which wine's drivers don't show.
- **Testing without devices:** `$GTASA_PORT_TEST_PAD=<file or FIFO>` attaches an SDL virtual game controller (SDL's
  button and axis order) and enumerates only virtual pads; lines read from the file each frame drive it:
  `axis <n> <-32768..32767>`, `button <n> <0|1>`; `key <SDL key name> <0|1>` presses or releases a key (spaces in
  the name as underscores), for runs with no X server to send keys through, such as SDL's offscreen driver on a GPU
  (#4681); `mode <n>` changes to the game's video mode `n` in play, as the menu's resolution does (#4719);
  `detach` unplugs it and `attach` plugs it in again; `mouse <x> <y>` moves the pointer, `wheel <n>` turns the wheel n
  notches and `click <0|1>` holds or lets go of the left button, and `savemenu` opens the Save page in play as a save
  point does (#5738, the save list's tests); `attach <type>`
  plugs in another virtual joystick of an SDL type (`unknown`, `gamecontroller`, `wheel`, `arcadestick`,
  `flightstick`, `dancepad`, `guitar`, `drumkit`, `arcadepad`, `throttle`) with 19 buttons, an axis and a hat, as the
  keyboard interface above has, and `$GTASA_PORT_TEST_PAD_EXTRA=unknown,...` attaches such joysticks at start;
  `$GTASA_PORT_TEST_PAD_FAMILY` (`xbox360`, `xboxone`, `ps3`, `ps4`, `ps5`, `switch`, `joycon`) takes the test pads
  for that family of pad, which SDL never gives a virtual one, so the prompts show its glyphs (#5680). The
  test pads get SDL's background joystick events (`SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS`): SDL drops a pad's
  presses while no window of the game's has keyboard focus (as PC's `DISCL_FOREGROUND` pads read nothing in the
  background, which players keep), and a test often has no focus, on a locked Mac screen or a display with no window
  manager (#4666). Tests run the game in a `bwrap` sandbox with its own `/dev` (no `/dev/input`, no hidraw) and no udev database, so a test
  never sees or opens a real device (`xvfb-check.py` does by default).

### Movies (`port/linux/movie/`)

osw.cpp's movie player runs as it is in `osw_linux.cpp` (#4462): `CreateVideoPlayer` builds a DirectShow filter graph
for `movies\Logo.mpg`, then `movies\GTAtitles.mpg` (`GTAtitlesGER.mpg` for French and German), WinMain's
`GS_LOGO_MPEG` and `GS_INTRO_MPEG` skip on a pad button, a left click, Return, space, Alt or Tab as PC's do (and, since
#5539, on any key or mouse button: `CPad::StartUpSkipJustDown`), `videoPlayerEvent` moves on at the graph's
`EC_COMPLETE`, and MainWndProc's `WM_ACTIVATEAPP` pauses a movie while the window is away.

<a id="skip-intro"></a>**The start-up logos are gone, and the start-up screens skip** (#5539, a player's request
and Almamu's ruling; every platform): PC's start showed two legal screens before the movies, loadscs.txd's EAX and
Nvidia titles (301 frames each, about 5 s at 60 Hz, with no skip). This build has no EAX or Nvidia code, so they're
gone: `GS_START_UP` goes straight to the movies. The movies and the title's hold after the first load skip on any key,
mouse button or pad button. settings.ini's `[GTA:San Andreas]` `SkipIntro=1` (the Windows builds' registry value
`SkipIntro`, a string or a DWORD) skips them all: `GS_START_UP` goes straight to `GS_INIT_ONCE`, the first load. No
key, `0` or anything but `1` shows them, and a user folder (or registry) without the key gets `SkipIntro=0` written at
the start. Since #5683 (the user's choice, 2026-12-14) it's sa.ini's `[Game] SkipIntro`, **on by default** (a sa.ini
without it gets `1`; a `0` already there stays), and Display > Other's Skip Intro row. The loads and the first start's display choice are unchanged.

`include/prerelease/dshow.h` declares the DirectShow subset that code calls (`IGraphBuilder::RenderFile`,
`IMediaControl`, `IMediaEventEx`, `IVideoWindow`), and `movie/dshow_ffmpeg.cpp` implements it on FFmpeg
(libavformat, libavcodec, libswscale, libswresample: the system's, `GTASA_PORT_MOVIES`):

- `CoCreateInstance(CLSID_FilterGraph)` gives one object with the graph's interfaces; `RenderFile` opens the file and
  the MPEG-1 video and MP2 sound decoders, as DirectShow's graph builds a splitter, decoders and renderers.
- What DirectShow does on its own threads is done by `PortDirectShowPump`, which the message loop calls each turn:
  - **sound:** DirectShow's sound renderer plays through DirectSound, so this one does too, on the port's
    (`audio/dsound_openal.cpp`, which now has `DirectSoundCreate8`): a two-second 16-bit stereo buffer at the movie's
    44100 Hz, looping, refilled behind its play cursor. It has its own device, closed with the graph, before
    `CAEAudioHardware::Initialise` opens the game's in `GS_INIT_ONCE`;
  - **the clock:** the sound buffer's play cursor, as DirectShow's sound renderer is its graph's clock, so the frames
    follow the sound; without sound (the null audio build, no OpenAL device) the monotonic clock;
  - **video:** a frame whose time has come is drawn in the owner window, stretched over it as DirectShow's video
    window is stretched over the client area (`videoPlayerShow`): a 32-bit texture raster and an Im2D quad on the
    game's camera (`Scene.camera`), then `RwCameraShowRaster`, through RWMBR as the loading screens are. Frames that
    are late are dropped;
  - **the end:** once the last frame and the movie's sound have played, `EC_COMPLETE` is queued and the pump returns
    the notify window's message (`WM_USER + 13`), which the message loop gives to `videoPlayerEvent` as MainWndProc
    does.
- The port's one change to osw.cpp's code: a movie whose graph couldn't be made (no file, no decoder, the null
  build) is skipped (`!mediaControl` in the skip test), where PC waits for a key; and `WM_ACTIVATEAPP`'s movie case
  doesn't ask a graph that isn't there.
- As on PC, a key still held when the second movie starts skips it too (`NewState.CheckForInput()`); the frame loop
  waits 2 ms when no frame is due rather than spinning.

<a id="ffmpeg-at-run-time"></a>**FFmpeg at run time** (#5663, `platform/ffmpeg_runtime.h`): on Linux the movies and
the user tracks' decoders `dlopen` FFmpeg's libraries at their first use, never link them, so a system without FFmpeg,
or with another major version of it, still starts the game: the release, built on Ubuntu 24.04 against FFmpeg 6, had
`libavformat.so.60` and four more as NEEDED and didn't start on Debian 13 (FFmpeg 7), Fedora 44 (8), Arch or openSUSE
Tumbleweed (9). Only the major version the build's headers are for is loaded (`libavutil.so.<LIBAVUTIL_VERSION_MAJOR>`,
`libswresample`, `libswscale`, `libavcodec`, `libavformat` likewise), each at least the headers' version, as FFmpeg's
structures change between majors; then every function the two units call, each a macro for its pointer in
`portFFmpeg`, so the units' calls read as FFmpeg's own. Anything missing leaves FFmpeg off for the run, said once in
the log (`FFmpeg: no libavutil.so.58 (...): the movies are skipped and the user tracks' MP3, AAC and WMA files left
out`): `CoCreateInstance` then makes no graph, as `stubs/movie_null.cpp`'s, and the movies are skipped as in the null
build. The headers are still needed to build; a nix build finds the shell's FFmpeg through the binary's RUNPATH (the
build's library folders outside `/usr/lib` and `/lib`, CMake's `RUNTIME_LIBRARY_DIRS`). macOS and the Windows exes
link FFmpeg as before (`PortFFmpegLoad` is always true there).

### Folders

`platform/paths.cpp` (phase 6):

- **The data folder**, the Windows game's install folder (the one with `models/gta3.img` and `data/gta.dat`), is the
  first of `--data <folder>` (or `--data=<folder>`) on the command line, `$GTASA_DATA`, and the working directory.
  `main` changes to it before anything else, as the game works relative to it: `CFileMgr::Initialise` takes the
  working directory as its root. A folder without those two files stops the game with a message naming the three
  ways. The command line's other arguments go to the game as on Windows. The option and the variable are the port's:
  the Windows game is started in its install folder by its shortcut.
- **The user folder** is `$GTASA_USER_DIR`, else `$XDG_DATA_HOME/gtasa-pc` (the XDG base directory spec: a relative
  `$XDG_DATA_HOME` is ignored), else `~/.local/share/gtasa-pc` (`$HOME`, else the password database's). It's made if
  missing, and holds everything the Windows game writes in "My Documents\GTA San Andreas User Files": the saves
  (`GTASAsf1.b` ...), `sa.ini` (every setting, [docs/settings.md](settings.md); `gta_sa.set` and `settings.ini`
  before #5664), `Gallery/`, `User Tracks/`, `stats.html` and `replay.rep`. Every file the game writes is there,
  [and nowhere else](#packaging-the-data-folder-can-be-read-only) (the writers: `C_PcSave`, `CGenericGameStorage`,
  `CMenuManager::SaveSettings` and `SaveStatsToFile`, the gallery's JPEG, `CReplay::SaveReplayToHD`, all after
  `CFileMgr::SetDirMyDocuments`). The others, `heap.txt`, `views.txt`, `CColAccel`'s and `CModelInfoAccelerator`'s
  caches, are debug or Android code PC never reaches.
- **UTF-8 names.** The ports' paths are UTF-8 bytes, passed through as they are. The Windows exes have the same since
  #4427 (pathA): their manifest (`src/Game/win/gta_sa.manifest`) makes the process's ANSI code page UTF-8, which the A
  file functions, the registry's A calls and the CRT's `fopen` then read; PC used the system's code page, and a user
  name or folder with letters outside it came back as '?'.
- **A save is written whole or not at all** (#4427, lifeA): `CGenericGameStorage::GenericSave` writes `GTASAsfN.b.tmp`
  beside the slot's file and puts it in its place only once it's whole (`MoveFileExA` with `MOVEFILE_WRITE_THROUGH`:
  win32.cpp's is an `fsync` and a `rename`). PC wrote over the slot's file, so a save cut short (the game killed with
  SIGKILL or SIGHUP, which SDL doesn't turn into a quit, a crash, the power gone, a full disk) left a short file the menu
  shows as corrupted, and the old save was lost. A `.tmp` left by such a save is overwritten by the next one. SIGTERM,
  SIGINT and the window's close button never cut a save: SDL turns them into its quit event, which the main loop
  reads after the frame, and a save is written within one frame.
- **The X server gone** (#4427, edgeA): when the connection to the X server breaks (the server killed or crashed, the
  session's end, XWayland stopped), Xlib calls its I/O error handler, whose default (SDL leaves it) calls `exit(1)`:
  the game's static destructors then ran mid-play without `CGame::Shutdown`. window_sdl2.cpp's `XServerGone` replaces
  it on SDL's X11 driver: it prints `port: the X server's connection (:N) is gone: the game ends here (exit 1)` and
  ends the process with `_exit(1)`, no destructors. It runs in SDL's event pump on the main thread, between frames, so
  it doesn't cut a save, and a save is renamed into place only once whole anyway. On SDL's Wayland driver a lost
  compositor is SDL's quit event, the normal quit.
- **An empty save is corrupted** (#4427, pathA): a slot's file with nothing in it (what PC's exe leaves when it saves to a
  full disk: it empties the slot's file first) is listed as corrupted and isn't loaded. PC's `CheckDataNotCorrupt`
  compared the checksum with whatever its fresh work buffer held when no buffer was read, and zeroed memory passed: the
  menu listed the empty file as a save, and loading it started a new game. `PopulateSlotInfo` took a short file's
  mission name and date from the uninitialised stack.
- **Long paths.** The game keeps these folders in fixed buffers: `CFileMgr`'s root and current folder with a folder
  name appended, and a save's full name (`CGenericGameStorage::ms_LoadFileName`). A folder whose path is longer than
  64 bytes is given to the game as `/proc/self/fd/<n>` of the folder held open, which the kernel resolves to the folder
  itself: `getcwd` (the compat header's) does it for the data folder, `InitUserDirectories` for the user folder.
  PC's buffers were 128 and 100 bytes, filled with `strcpy`, `strcat` and `sprintf`; since #4427 (pathA) they're
  `MAX_PATH` long and filled with bounded copies, for the Windows exes, which give the game the user's documents folder
  as it is (a save's name passed 100 bytes from a user folder of 89, and every load ran over the names after it).
- **Without case.** Every path the game and RenderWare open goes through `ResolvePath` (win32.cpp): `fopen` (the
  game's, `CFileMgr`'s, RenderWare's file system and so its image readers and streams, libpng's), `chdir`, `mkdir`,
  `CreateFileA` (the audio's banks and streams), `DeleteFileA` (a save's deletion), `MoveFileExA` (a save put in its
  place) and the CD stream's IMG archives (cdstream_linux.cpp). The IMG archives' entries are already looked up
  without case (`CDirectory::FindItem`'s
  `_stricmp`). Nothing else in the generic units opens a file; the Windows-only ways
  (`FindFirstFile`, `_findfirst`, `GetFileAttributes`) are in platform units.
- **The user's own names** (#4427, pathA). `ResolvePath` takes a component that's on disk as it's spelled as it is,
  before Win32's rules (a name's trailing spaces and dots dropped) and the match without case, which are for the
  game's names: a user or data folder named `Games.` or `Saves ` was cut to a name that isn't there, and `Saves` beside
  `saves` was whichever came first in the listing, so new saves, photos and the user tracks' files failed or went to
  the other folder. A user or data folder with a backslash in its path is given to the game as `/proc/self/fd/<n>`, as
  a long one is (the game joins names with backslashes, each one a separator to `ResolvePath`), and `--data` and
  `$GTASA_DATA` are tried as given before `ResolvePath`. Non-ASCII names (UTF-8: accents, Cyrillic, CJK, emoji),
  spaces, quotes and `%` in the user folder, the data folder and the user tracks' names need nothing: the bytes go
  through as they are.
- **Matches kept** (#4427, hitchA). A path whose case differs from the disk's is matched one folder at a time, each a
  directory listing, and the game asks for some of them over and over: with the frame limit off or above 30,
  `FrameLimitInUse`'s `IsBeatInfoPresent` reads the playing stream's track header twice a frame
  (`AUDIO\STREAMS\AMBIENCE` and the like, on disk `audio/streams/`: six listings a frame, 57 us), and `CFileMgr::SetDir`
  goes into `DATA`, `TEXT` or `data\decision\allowed` for each load. `ResolvePath` keeps what each such path (a
  relative one with the current folder) was found as, and gives it again after one `access()`; a file that's gone is
  matched again, and a path that wasn't found isn't kept. A path that's on disk as spelled returns before the cache, and
  a kept match follows the walk's rule for the user's own names (above: a component on disk as spelled first): it's
  dropped once a component the game spelled otherwise appears as spelled (`Saves` made beside `saves`).

### Settings: `sa.ini` (#5664)

Since #5664 every setting is in `sa.ini` in the user folder, on Linux, macOS and Windows alike:
[docs/settings.md](settings.md) lists its keys. The menu's settings and the controls were PC's `gta_sa.set`, and the
port's own settings were `settings.ini`'s `[GTA:San Andreas]` (the Windows exes: the registry); the first start with no
`sa.ini` imports both, and neither is read or written after that. Where this page names a setting by its old place,
it's now `sa.ini`'s key:

| old (`settings.ini` / the registry) | `sa.ini` |
|---|---|
| `Renderer`, `Display` (Windows: `Adapter`), `VideoMode` | `[Display]` `Renderer`, `Display`, `Resolution` |
| `FrameLimit` (with gta_sa.set's Frame Limiter byte) | `[Display]` `FrameRate` (the pictures' rate: `25` and `30` become `60`) |
| `AllowTearing` | `[Display]` `VerticalSync`, its opposite (`AllowTearing=1` is `VerticalSync=0`) |
| `FramePacing`, `FXAA`, `SmoothGradients` | `[Display]`, the same names |
| `MouseSmoothing`, `Vibration` | `[Controls]`, the same names |
| `SkipIntro`, `DiscordPresence` | `[Game]`, the same names |
| `RendererNote`, `RendererStarting`, `CrashReportShown` | `[Port]`, the same names |
| any other | `[Port]`, its name |

The code still names them as osw.cpp's registry values (`ReadRegistryValue("AllowTearing", ...)`, the port's
`PortSettingsGet*`): `UserSettings.cpp` maps each name to its key. `gta_sa.set`'s menu settings are
`CMenuManager::SaveSettings`'s and `LoadSettings`'s keys, its bindings `[Bindings]`' lines.

### Packaging: the data folder can be read-only

A distribution's package puts the game's files under `/usr/share`, and Flatpak, Snap and AppImage mount them
read-only; so is Program Files on Windows for a game run without administrator rights (Windows redirects such writes
to the VirtualStore only for a 32-bit exe whose manifest gives no execution level, as PC's had none; never for the x64
exe). The ports never write into the data folder or the folder they were started in (#4427, roA), and the Windows exes
only when nothing else can be written (below). Every file the game, the port and the renderers write, with where it goes:

| file | who writes it | folder |
|---|---|---|
| `GTASAsfN.b` (and `.b.tmp` while it's written) | `C_PcSave`, `CGenericGameStorage` | the user folder, by its full path |
| `stats.html`, `replay.rep`, `Gallery/galleryN.jpg` | `SaveStatsToFile`, `CReplay::SaveReplayToHD` (F2), the camera's photo | the user folder, made the current one by `CFileMgr::SetDirMyDocuments` |
| `sa.ini` (and `sa.ini.new` while it's written) | `CMenuManager::SaveSettings` and the registry's values (`UserSettings.cpp`, #5664) | the user folder, by its full path |
| `sa-ufiles.dat`, `sa-utrax.dat` | the user-tracks scan (`writeUtraxThread`); a cancelled scan deletes them | the user folder, by their full paths (the deletion through `SetDirMyDocuments`) |
| `data-folder`, `hang-*.txt`, `crash-*.txt` | the port (the remembered data folder, the hang watchdog's report, the crash report) | the user folder |
| `vulkan/spirv/*.spv`, `vulkan/pipelines-*.bin`, `vulkan/missing-shaders.txt` | the Vulkan renderer's caches | the cache folder (`$XDG_CACHE_HOME/gtasa-pc`, or the user folder's `cache/` with `$GTASA_USER_DIR`) |
| Mesa's shader cache | the GL and Vulkan drivers | the driver's own (`$XDG_CACHE_HOME/mesa_shader_cache`) |

GL ES 2's `scache.txt` is only read (from the data folder, if it's there), as on Android. `heap.txt`, `views.txt`,
`models/cinfo.bin` and `CModelInfoAccelerator`'s file are written by debug or Android code PC never reaches. The test
variables' files (`GTASA_PORT_SCREENSHOT`, `GTASA_PORT_VULKAN_SHADER_LOG`, `GTASA_PORT_SELECT_SHOT`) are where they're
named.

**When the user folder can't be used** (its parent isn't writable, `$GTASA_USER_DIR` names a drive that isn't mounted, a
read-only home), the start says so once on stderr: `gta_sa: the user folder <folder> can't be used (<reason>): saves,
settings and photos won't be kept.` The game runs, and its writes fail: a save says it failed, as PC's does, and the
settings, stats, replay and photo are not kept (the Stats screen's S says so, FET_STF's "failed to save stats", since
#4427's statsA: PC said "stats saved" whatever happened). PC's `CFileMgr::SetDirMyDocuments` didn't say when its
`chdir` to the user folder failed: the current folder stayed the game's, and `gta_sa.set`, `stats.html`, `replay.rep` and the photo
were written there by their bare names, into the data folder (a writable one got them, as #4427's pathA saw in a real
install; a read-only one failed them), and a cancelled scan deleted the data folder's `sa-ufiles.dat` and
`sa-utrax.dat`. Now `SetDirMyDocuments` returns whether the user folder is the current one, and those writers write
nothing when it isn't. Checked with a symlink shadow of the game's files whose folders were made read-only (and the
install itself bind-mounted read-only, `bwrap --ro-bind`), under `strace -f`: boot, a save's load, a save, the
settings, the stats, a photo, a user-tracks scan with tracks, a replay, Vulkan's caches. With a usable user folder
nothing was opened for writing outside it and the cache folder; with one under a read-only parent, nothing was
written anywhere (before: `gta_sa.set`, `stats.html` and `replay.rep` were written into a writable data folder, and
failed with `EACCES` in a read-only one).

**On Windows** (#4427, wdatA), `InitUserDirectories` (osw.cpp) chooses the user folder once, at start: the first of
the registry's documents folder ("Shell Folders\Personal", PC's), the shell's (`SHGetFolderPathA(CSIDL_PERSONAL)`,
when the registry has none or another), `%LOCALAPPDATA%` (`CSIDL_LOCAL_APPDATA`), and the game's `data` folder (PC's
fallback, by its full name), in which "GTA San Andreas User Files" (`data` itself for the last) can be made and a file
written (`gta_sa.wtest`, made and deleted at once). PC took the registry's, or `data` when it had none or (since
#5507) one too long: a game in Program Files can't write `data` without administrator rights (no VirtualStore for the
x64 exe, nor for an exe whose manifest gives an execution level, as `link`'s and Visual Studio's asInvoker do), so
every save and the settings failed, silently since #5518. When none can be written, a message box at start lists the
folders, and the writers fail as above. Checked with a MinGW probe of the function's own text under Wine 11.0 (a
private prefix, the game folder a read-only "Program Files" one): the registry's documents folder is still taken
when it works; a missing, too long or stale value takes the shell's; read-only documents take `%LOCALAPPDATA%`.

### Languages

PC 1.0's US exe offers **English and Spanish** in Options > Language (`aScreens`'s language screen has those two
entries), and its files have only `american.gxt` and `spanish.gxt`. The code handles all five languages
(`ProcessPCMenuOptions`'s `MENUOPT_LANGUAGE_*`, `CText::Load`'s file names, `InitialiseChangedLanguageSettings`), but
only a `gta_sa.set` written by another copy can pick French, German or Italian there. `InitialiseLanguage` (osw.cpp)
takes Spanish for a Spanish user and English for everyone else; a French or German system (`OS_Language`, the system
language) gets `movies\GTAtitlesGER.mpg` for the title movie.

The ports (`GTA_PORT`, Frontend_PC.cpp's `InitialiseLanguages`) offer **every language whose GXT is in `text/`**:
copy `french.gxt`, `german.gxt` and `italian.gxt` from a European copy into the game's `text/` and they appear in the
language screen, in PC's order, under PC's English entry and above Back. The locale (`LC_ALL`, `LC_MESSAGES`, `LANG`:
`fr`, `de`, `it`, `es`; the user's language on Windows) picks its language when its file is there, else English.
`gta_sa.set`'s saved language wins, as on PC. The German and French rules are PC's: French text sets
`CLocalisation::SetFrenchGame` (as PC's menu does), German text plays the normal game, since PC's German game is
chosen by `m_SystemLanguage`, which this exe never sets.

The **keyboard's language** is another setting: PC takes it from the keyboard layout's language (`GetKeyboardLayout`,
`m_PrefsKeyboardLanguage`), and it picks the default bindings (`InitDefaultControlConfiguration`: Z, Q, S, D to walk
on a French layout, Z and Y swapped on a German one) and two key names. SDL names no
layout, so the ports read it from the characters at four of a US keyboard's places (`PortWindowKeyboardLayout`): A at
Q is French (AZERTY: French, Belgian), Z at Y is German with ß beside 0 (German, Austrian) or Swiss German (' there, ö
at the semicolon), and Swiss French with é at the semicolon; ñ at the semicolon is Spanish, ò Italian, anything else
English, as PC's other languages are. Canadian French looks like US English there, where Windows calls it French. The
headless build, with no keyboard, takes the locale's (#4427). On SDL's Wayland driver the keymap arrives as an event, so the
layout is read after one pump of the events (#4427, rev3).

Two of PC's own bugs are fixed under `GTA_FIXES`, in every build with it (the 32-bit Windows release too):
- `CText::Load` doesn't check that the language's file opened: a `gta_sa.set` saved in French, German or Italian
  crashes the US release's files at start (the first read of a null `FILE`). It loads English then.
- The title movie: `GTAtitlesGER.mpg` on a French or German system whether it's there or not (PC's graph fails, a
  black screen until a key; the port skipped the movie). `GTAtitles.mpg` then.

### <a id="discord-rich-presence"></a>Discord Rich Presence

**The player's Discord profile shows what they're doing** (#5599; the owner's choices, 2026-12-10), on Linux, macOS and
the Windows exes alike (`port/linux/platform/discord_presence.cpp`, which the Windows project builds too):

- **Details:** the mission's name, as the game shows it when the mission starts and in the game's language ("Big
  Smoke"), "On a mission" until then (In the Beginning shows no title), else "Free roam"; "In the main menu" before a
  game runs and "Paused" in the pause menu.
- **State:** the HUD's zone name and the city or county around it, both from the GXT in the game's language
  ("Ganton, Los Santos"; an interior's is its outside place's). The elapsed time counts from the game's start.
- **Image:** the Discord application's `logo` asset, once one is uploaded there (the application is the project's
  "GTA San Andreas Modern", ID `1580542412986519562`); without it Discord shows the presence with no picture of ours.
- **The switch:** on by default. Display Setup > Advanced's **Discord Presence** row (the last, `FED_DRP` in
  sa_data_files, all five languages) turns it off and on at once, and settings.ini's `[GTA:San Andreas]`
  `DiscordPresence` (the Windows exes: the registry's, a string or a DWORD) keeps it: `1` on, `0` off; a user folder
  without it gets `DiscordPresence=1` written at the start, so it's there to find. Display Setup's Restore Defaults
  sets it on. Off clears the activity and closes the connection.

**How.** Discord's local IPC, a client of our own (no library): the socket `discord-ipc-0` to `-9` in
`$XDG_RUNTIME_DIR` (else `$TMPDIR`, `$TMP`, `$TEMP`, `/tmp`) and its `app/com.discordapp.Discord/` (Flatpak) and
`snap.discord/` folders on Linux, `$TMPDIR` on macOS, the named pipe `\\.\pipe\discord-ipc-N` on Windows. A frame is
an opcode and a length (32-bit little-endian) and JSON: the handshake (opcode 0, `{"v":1,"client_id":...}`), Discord's
READY, then `SET_ACTIVITY` commands (opcode 1); pings (3) get their pong (4), a close (2) ends it.

- **Never in the game's way.** The game's thread only gathers the strings once a second (`DiscordPresenceProcess`,
  from `AppEventHandler`'s idle events) into a buffer under a lock. A thread of its own connects, tries again every
  20 s while Discord isn't running (silently), and sends the activity only when it changed, at most once every 15 s
  (Discord allows 5 updates in 20 s): a change in between waits, and only the latest state goes. The game's end
  (`rsTERMINATE`) clears the activity, waiting half a second at most.
- **Hooks in src/:** `AppEventHandler` (Main.cpp) calls it at each idle event and at the end; script.cpp's
  `PRINT_BIG` passes a big message in the mission title's style (`BIG_MESSAGE_TITLE`) on, the first one on a mission
  being its name (main.scm's triggers set the mission flag, then print the title, then launch the mission); the menu
  row is Frontend.cpp's and Frontend_PC.cpp's, like Vertical Sync's.
- `GTASA_PORT_TRACE` prints `port: discord: ...` lines: the socket it connected to, each command sent, the end.

### Video modes

PC offers only full-screen (exclusive) modes, from its D3D9 adapter, and starts in 800x600x32 (`psSelectDevice`). The
SDL2 window layer lists the display's modes and, as Wayland and Xvfb list only the desktop's, the sizes a Windows
desktop offers (640x480, 800x600, 1024x768 ... ) up to the desktop's, by width then height as the adapter does. Each
is full screen: the window covers the desktop (`SDL_WINDOW_FULLSCREEN_DESKTOP`, no mode change) and the renderer is
to scale the game's back buffer to it, so a full-screen window's size changes don't resize the game's camera.
`$GTASA_PORT_WINDOWED` keeps it a window of the mode's size instead (for development; PC has no windowed mode).
Setting a mode (`RwEngineSetVideoMode`, the menu's `RwD3D9ChangeVideoMode`) goes to `PortWindowSetVideoMode`.
The menu's change (`CSettings__SetCurrentVideoMode`) then resizes the camera to the mode's size (`rsCAMERASIZE`)
before the post effects size their front buffer from it, as PC's `SetWindowPos` does through its synchronous
`WM_SIZE`; SDL's resize event comes a loop later, and never while full screen. The clang Windows exe compiles PC's
own `CSettings__SetCurrentVideoMode`, so there the window layer (`window_win32.cpp`'s `PortWindowSetVideoMode`) sends
the mode's `WM_SIZE` itself: its borderless window over the desktop (no display mode change) keeps the monitor's
size whatever the mode, and without it the front buffer kept the old mode's size, the colour filter lighting only that
rectangle of a larger mode (#4780). The game's `CameraSize` resizes a
camera raster by writing its width and height alone, so RWMBR's camera lock takes the stride from the width, and its
raster copy (the camera into the front buffer, `CPostEffects::Render`) is clipped to the destination (#4637). The
GPU copy (`OpenGLCopyCameraToTexture`, both backends) takes its columns from the camera's width too, not its stride:
after a change to a wider mode the stride was the first mode's, and the columns past it kept an old frame (a dark band
right of 800 at 1024x768, on GL and Vulkan alike, #4719).

The menu's resolution is a number in the mode list, in gta_sa.set as on PC (`m_PrefsResolution`), and the list is the
display's: another display, a list with one size more (an SDL that reports another mode) or a gta_sa.set from PC (whose
list is D3D9's, with 16-bit modes) gives the number another size, or none. So the ports keep the mode's size beside it
in settings.ini's `[GTA:San Andreas]` `VideoMode` (`1280x1024x32`), written whenever a mode is set (`psSelectDevice`,
the menu's `CSettings__SetCurrentVideoMode`), and the selection window (with or without its window) takes the menu's
number while it is still that size, else the number of that size in the list, else 800x600x32 as on a first start;
gta_sa.set then gets the new number. With no saved size yet the number is taken as it is, as before. gta_sa.set keeps
PC's layout: PC itself still reads a port's number in its own list (PC's psSelectDevice takes it as it is).

<a id="scaled-displays"></a>**Scaled displays** (#4427, dpiA). On a Wayland output at 125%, 150% or 200% (GNOME's and
KDE's fractional scaling), the game draws in the display's pixels, as PC's modes are. The window is made with
`SDL_WINDOW_ALLOW_HIGHDPI`, as the Metal window always was: the drawable the swap scales the back buffer to (GL's
default framebuffer, Vulkan's swapchain, Metal's layer, all `PortWindowGetDrawableSize`) is the window's pixels,
while its size and the mouse stay in SDL's points, which `GameRect` maps to the mode. Under sdl2-compat, SDL 3's
Wayland driver makes a window's points its pixels (sdl2-compat's default `SDL_VIDEO_WAYLAND_SCALE_TO_DISPLAY=1`), so
there nothing changes: the mode list is the display's pixels (1920x1080 at every scale), a full-screen window is the
output's pixels (1920x1080 at 1.5, 1280x720 logical) and shown 1:1, a windowed 800x600 mode is 800x600 pixels
(533x400 logical at 1.5, which the compositor then resamples by half a pixel; 400x300 at 2, shown 1:1), and moving
between outputs of different scales keeps it so. Where SDL leaves the scale to the program (classic SDL 2's Wayland
driver, or `SDL_VIDEO_WAYLAND_SCALE_TO_DISPLAY=0`), the window's points are the logical size: before, the drawable
was those points too, and the compositor stretched it, blurred (a full-screen game at 1.5 drawn into 1280x720, a
1920x1080 mode included); now the drawable is the output's 1920x1080. X11 (and XWayland) has no per-window scale:
`Xft.dpi`, `GDK_SCALE` and `QT_SCALE_FACTOR` change nothing, and an XWayland window's scaling is the compositor's.
macOS (Retina): the window is in points and its Metal layer in pixels (1600x1200 for an 800x600 window); the modes
are SDL's, which on macOS are the display's sizes in points, so the largest is the desktop's points (1512x982 on a
3024x1964 panel) and the swap scales it up.

How a unit gets through:

- `gtasa_linux_compat.h` is forced in ahead of everything. It covers MSVC's keywords (`__int64`, `__declspec(align)`,
  `__forceinline`, calling conventions), the CRT's other names (`stricmp`, `_snprintf`, `strupr`, `itoa`), MSVC's
  `rand` (its generator, 0 to `RAND_MAX` 0x7fff, a seed per thread: `CGeneral::GetRandomNumberInRange` scales
  `rand() & 0xffff` by 1/32768, and glibc's larger numbers indexed past `CEntity::GetRandom2dEffect`'s table, #4569's
  crash), and sends
  `fopen`, `chdir` and `mkdir` through the port's path resolution and `getcwd` through its long-path alias.
- Win32 and DirectX stand-in headers (`windows.h`, `mmsystem.h`, `objbase.h`, `guiddef.h`, `d3d9.h`,
  `prerelease/dsound.h`, `prerelease/dinput.h` ...) give **types only**: what the shared headers keep as members
  (`DIJOYSTATE2`, `DSCAPS`, `WAVEFORMATEX`, `CRITICAL_SECTION`, `IStream`). They also declare one **Win32 subset**: the
  kernel calls generic units make (timers, the clock, plain files, threads, semaphores, critical sections, `lstr*`), and
  the three cursor calls. `platform/win32.cpp` implements the kernel ones on POSIX.
- The exceptions are DirectSound and DirectInput: `prerelease/dsound.h` declares the DirectSound 8 interfaces PC's
  audio device units call, and `audio/dsound_openal.cpp` implements them on OpenAL, so those units compile as they are
  ([Audio](#audio-portlinuxaudio)); `prerelease/dinput.h` declares the DirectInput 8 subset osw.cpp's input code calls,
  and `platform/dinput_port.cpp` implements it on SDL2 ([Input](#input)).
- Any other Win32 or DirectX call stays undeclared on purpose. A unit that makes one is a platform unit.
- Defines: `PLATFORM_LINUX` for the OS's code, and #4421's `GTA_PORT` for the portable, architecture-dependent forms
  (pointer-wide ids, the pools' slot checks), so the x86-64 build ([x86-64](#x86-64)) needs no other switch.
  `GTA_FIXES` (CMake's `GTASA_FIXES`, on by default) for the fixes of PC's own bugs, which aren't port adaptations
  ([the list](https://github.com/Almamu/sa_modern/wiki/Fixes)).
- Flags: `-std=gnu++98` (cl 13's C++), `-funsigned-char` for the game (`/J`), the precompiled header's text forced in
  (`/FI`), `-iquote` of each source's folder (cl searches the folders of every open file), `-Wno-narrowing`, and with
  clang `-fdelayed-template-parsing` and `-fno-strict-return` (cl returns what's in eax from a function that ends
  without a return, as `AEVorbisDecoder.cpp`'s `vorbisCloseCB` does; clang took the end as unreachable and ran on into
  `vorbisSeekCB` from libvorbisfile's `ov_clear`).

### Side by side with the Windows build (#4464)

`port/linux/tools/side-by-side.py` takes frames of the same scene from the Windows build under wine (D3D9 by
wined3d, on Mesa's llvmpipe) and from the port, compares them, and moves saves between the two. Both builds need the
scene hook, `port/linux/tools/scene-hook.patch`, which isn't in `src/`: apply it in a scratch worktree and build the
Windows exe there with `build.py --nonmatching --link7` (`build/link7/gta_sa_nonmatching.exe`; build.py's own
non-matching link places no function or data the original lacks, and the hook adds both) and the port with CMake. The
matching exes are never touched. `verify.yml` checks on every pull request that the patch still applies (#4427, hookC:
#5523's user folder had broken it unnoticed): a change to the lines it hooks refreshes it in the same pull request, by
`git apply --reject` in a scratch tree, the rejected hunks added again by hand (the same variables, the same effect),
and the patch written again with `git diff` there. It also checks that both start-ups (`osw.cpp`, `osw_linux.cpp`)
still ask `CLoadingScreen::SkipIntroSetting()`, which `$GTASA_SCENE_NOINTRO` answers, so that hook can't apply and do
nothing (hookD).

```sh
git apply port/linux/tools/scene-hook.patch      # in a scratch worktree only
python3 tools/build.py --nonmatching --link7     # the Windows exe with the hook
cmake --build build/linux                        # the port with the hook
python3 port/linux/tools/side-by-side.py all build/link7/gta_sa_nonmatching.exe build/linux/gta_sa --out <dir> --work <dir>
python3 port/linux/tools/side-by-side.py saves build/link7/gta_sa_nonmatching.exe build/linux/gta_sa --out <dir> --work <dir>
python3 port/linux/tools/side-by-side.py renderers build/linux/gta_sa --out <dir>   # GL ES 2 against Vulkan (#4718)
python3 port/linux/tools/side-by-side.py matrix build/link7/gta_sa_nonmatching.exe --clang build/modern/gta_sa.exe \
  --linux build/linux/gta_sa [--gpu] --out <dir> --work <dir>   # every build and renderer against D3D9 (#4689)
```

The port's runs skip the start-up selection window (`GTASA_PORT_SELECT=skip`, #4686); `linux --renderer` and
`renderers` choose the backend with `GTASA_RENDERER` (the Vulkan runs need `VK_DRIVER_FILES`, as the nix shell sets).

- **The hook** (`$GTASA_SCENE`): every cutscene is skipped (`IsCutsceneSkipButtonBeingPressed`); 100 frames after the
  new game's intro cutscene has been skipped and cleaned up (before #4735 the scene came first, so the intro cutscene,
  started under the fixed camera, couldn't be skipped and ran on behind every scene; with no cutscene seen it waits 1000
  frames and 10 s of game time, as the intro's starts 3.1 s in: the frames alone came first from about 325 fps, #4956),
  the scene is loaded around a fixed camera (`CStreaming::LoadScene`), the main map's area set (a new game
  starts in an interior's area, 14), the player put down and a car of fixed colours made next to him
  (`CCheat::VehicleCheat`); from then on, every frame, the clock, the weather (`ForceWeatherNow`), the fixed camera
  (`SetCamPositionForFixedMode` and `TakeControlNoEntity`, as the script's commands), no new peds or cars, no HUD, no
  fade, no messages. `$GTASA_SCENE_READY` names a file it writes "applied", then "ready" 200 frames and 15 s of game time later (#4792).
  `$GTASA_SAVE_SLOT` saves after that (the new game's mission failed first: a save made on a mission crashes the game
  that loads it, below), `$GTASA_LOAD_SLOT` loads a slot from the main menu as its load screen does, and reports the
  player's position and area, the clock and the money 4 s of game time into the game. The load is asked a frame after the
  menu opens (#5153), or on its first frame with `GTASA_PORT_PLAY` or `$GTASA_SCENE`, which leave the menu at the end
  of that frame (before hookA, #4956, such a run never loaded the slot and played a new game; its report said day 1,
  money 0).
- **A mission from a save** (#4956, hookA: the frame-rate agents' mission-level comparisons): `$GTASA_START_MISSION`,
  with `$GTASA_LOAD_SLOT`, starts a mission as its trigger in main.scm does, once the save is in play (its report made)
  and the trigger's own tests pass: `$ONMISSION` 0 and no mission script running, the player playing and
  `CanPlayerStartMission`, no cutscene. Then, as the trigger: `$ONMISSION` set to 1 (so no trigger of main.scm's starts
  its own mission), and `LOAD_AND_LAUNCH_MISSION_INTERNAL` run through its own handler by a script of the hook's (the
  mission read from main.scm after the 200,000 bytes of main script, its locals wiped, started as the one mission).
  - The value is the mission's index in main.scm's table (`LOAD_AND_LAUNCH_MISSION_INTERNAL`'s operand) or its
    `SCRIPT_NAME` in any case: `SWEET1` is 13, `CRASH1` 22, `GUNS1` (RYDER_1, "Home Invasion") 24, `RYDER2` 26,
    `SMOKE2` 28, `CESAR1` 36.
  - `$GTASA_START_MISSION_AT "x y z heading [car]"`: the player is put on the trigger's marker in the main map first
    (area 0, its buildings, the scene loaded), 3 s of game time before the start, the same at every frame rate; `car`, a
    model, puts him in a new car of it (`WARP_CHAR_INTO_CAR`'s handler) for a trigger that wants one. Without it the
    player must already be in the main map: a save is made in a safehouse, and a mission started inside keeps the
    interior's area (SWEET1 left CJ in area 3 on Grove Street). The markers are main.scm's globals: Sweet's door 2515.07
    -1673.98 12.71 (`$1848`), Ryder's 2459.55 -1687.75 12.56 (`$1860`), Smoke's 2070.87 -1703.01 12.55 (`$1872`),
    Tenpenny's (CRASH) 1042.85 -1338.62 12.55 (`$1908`), Cesar's 1801.08 -2117.92 12.56 (`$1920`; in a low rider,
    CESAR1's `IS_CAR_LOW_RIDER`: 567). Give a z a metre up.
  - `$GTASA_SCENE_READY`'s file says `mission <n> <NAME> started at frame <f>, game time <ms>`, then `... ended ...`
    when the mission's `MISSION_HAS_FINISHED` runs (passed, failed, the player wasted or busted). Not with
    `$GTASA_SCENE` (its fixed camera and empty streets every frame), and not in a new game, whose start-up launches its
    own missions (INITIAL, INITIL2, INTRO) whatever runs.
  - `$GTASA_SKIP_CUTSCENES` skips every cutscene as the skip button does (the mission's own, without `$GTASA_SCENE`).
  - **Why not by hand:** fpsDiff's launch (LOAD_AND_LAUNCH's work copied into a test block) crashed in
    `ProcessCommands0To99` at every rate. Its runs had `GTASA_PORT_PLAY` with `GTASA_LOAD_SLOT`, so (above) a new game
    ran, its `intro` mission script still running; the new mission was read over the one mission script space, and
    `intro`'s next command, at 200,469, was CRASH1's bytes: opcode 17,742, past the handler table (2,699). The game
    never starts a mission over another. A trigger also tests more than the place: CESAR1 started on foot crashes in
    `STORE_CAR_CHAR_IS_IN` (a NULL car, PC's code), so its `car` is needed.
  - Checked (headless i386, null renderer, every frame exactly 1000/R ms, the user's day-22 save): SWEET1, GUNS1,
    RYDER2, SMOKE2, CRASH1 and CESAR1 (in a Savanna) each run 60 s of game time from their start at 30 and at 140 fps
    with no crash, cutscenes skipped. TRUTH1 and SYN1 run too, but their markers are in areas the save hasn't opened:
    four stars, and TRUTH1's CJ is killed (the mission ends, as it would on PC).
- **Repeatable runs** (#4427, initE): two runs repeat frame for frame only if the building pool sits at the same
  address. When the world is made, `CEntity::CreateEffects` seeds `rand()` with `day + this` for each entry-exit that
  closes on a coin toss (`EEFLAG_RANDOMLY_CLOSED`: eight LA houses, models 3589, 3646, 3648 and 3649), and every
  `rand()` number after that follows the seed. This is PC's own design, not a read of unset memory (Android seeds from
  the address too). With ASLR, each launch closes a different set of those houses and starts a different random
  sequence.
  - **For a differential run** (one build with two settings, or two builds, compared frame by frame): run both under
    `setarch -R` (gdb turns ASLR off by itself), with the same preloads and the same sanitizer options, and compare the
    `rand()` state at the first logged frame. Two builds keep the pool in one place only if what they allocate before
    `CPools::Initialise` is the same.
  - **If the two states differ** but their low 12 bits agree, the pool moved by whole pages: something allocated
    before `CPools::Initialise` changed.
  - **What moves the pool:** the environment's size doesn't, and neither do CPU pinning or concurrent runs. That held
    on the i386 ASan build from 1 byte to 130 KB of environment and for pads of 1 to 16 bytes, and on the plain i386
    and x86-64 builds at 1 byte and at 60 KB. One extra 1 MB mapping made before `main` does.
  - **`$GTASA_SCENE_REPEATABLE`** (#4427, detA) takes out what makes one binary play differently run to run. Each is
    PC's own design, kept in the game and only switched in the hook:
    - **The CD stream:** every read ends before `CdStreamRead` returns. Otherwise whether the reader thread has finished
      decides `CStreaming::IsVeryBusy` and `ProcessLoadingChannel`, so zone peds (`StreamZoneModels`) load on other
      frames (DES3, DESERT5, DESERT9, MAF4, VCR2, from the save's load on).
    - **`CGame::Process`'s budgets:** the streaming update's and the population's wall-clock times read as 0. PC adds
      peds only after a streaming update under 4 ms and cars only after a population update under 4 ms
      (`GAME_STREAMING_BUSY_TIME`), so a loaded machine or a slower build made fewer (SWEET4 under load).
    - **The load monitor:** its level is held at Ok (`m_bForceProcLevel`). It's chosen from the frames' wall-clock
      cost and read by `CWeapon::DoBulletImpact` and `CTaskComplexKillPedOnFootArmed::LineOfSightClearForAttack`.
    - **The null audio device's tracks** play on the game's pause-mode clock, not the wall clock.
    - **The start-up seed:** `CLoadingScreen::LoadSplashes` seeds `rand()` with `QueryPerformanceCounter`, and
      `CAERadioTrackManager::Initialise` picks the radio's first station from it. `CMenuManager::Initialise` keeps
      that station, `InitialiseWhenRestarting` tunes the loaded game to it, and a script can read it
      (`GET_RADIO_CHANNEL`: one of DES3's mission variables). The switch seeds with 0.
  - **Checked** with the switch, exact 30 fps frames (`1000/R` ms) and the hook's mission starts: msnSan's 119 missions,
    75 s each, match frame for frame (positions, speeds, `rand()` state, mission variables). Two runs of one build and
    two of the same source padded by 64 KB, two runs at once on a loaded machine, matched in 118: DES3 differed until
    the start-up seed was added. With it, five runs of one build (two at once, then three at once) match in all 119.
    Without the switch, 5 to 8 differ run to run, more under load.
  - **Two builds of the same source** played five missions differently (HEIST2, SMOKE3, SWEET3, SWEET4, WUZI5) until
    the particle steps stopped following their owners' addresses (#5593); and the film grain reseeded `rand()`
    from the clock until it got a generator of its own (#5594). An address or a clock read in game logic is a
    bug to fix in the game; the switch is only for PC's deliberate real-time budgets.
- **Windows**: tools/playtest.py's recipe (its prefix functions, now importable): a wine prefix of its own under
  `--work` (never `~/.wine`), sound into ALSA's null device, the logos and movies skipped in a throwaway copy of the exe,
  on a private Xvfb of 800x600 (an explicit display from :200 up; playtest.py no longer uses `-displayfd`) with openbox
  for the focus; Return through the menu until the hook says applied, the root window grabbed when it says ready. A run
  that stalls on a loading screen (CdStreamSync's lost wakeup, the original's own) is tried again, up to three times.
- **Linux**: the port windowed (800x600) on a private Xvfb, in the bubblewrap sandbox, `ALSOFT_DRIVERS=null`,
  `GTASA_PORT_PLAY`; a test pad file's `screenshot` line takes the back buffer when the hook says ready, and the
  window is grabbed as X shows it (through PC's gamma ramp).
- **compare**: per region (the frame and a 4x3 grid) each frame's channel means, the mean absolute difference, the
  share of pixels more than 24 levels apart, PSNR, and the mean absolute difference of 8x8 block means (a low pass: an
  edge a pixel to one side weighs little there, a shading difference over an area stays); and a picture of the two
  frames and their difference times 4. `--ramp-a` puts PC's gamma ramp on the Windows frame first.

**What wine is as a reference.** wined3d is D3D9 translated to GL, on the same Mesa llvmpipe as the port, so it is
close to a Windows driver but not one: its fixed-function pipeline is GLSL of its own (lighting, fog, texture stages
and their `D3DTOP_*` combiners), its table fog may be computed from depth where a Windows driver uses eye distance,
its texture filtering and mip selection are Mesa's (no driver's anisotropy or LOD bias defaults), and on Xvfb the
gamma ramp never reaches the frame (wine sets it on the X screen, after the framebuffer the grab reads). Where the two
builds agree, both may share a wined3d/Mesa trait; where they differ, either may be off.

**Results** (2026-12-01, lx31; the port at c3e4383e5 with #4700's gamma ramp; 800x600; A Windows, B the port's back
buffer; "ramped" is the port's window against the Windows frame through PC's ramp at the default brightness):

| scene | \|A-B\| | >24 | PSNR | \|A-B\| of 8x8 means | ramped: \|A-B\| of means |
|---|---|---|---|---|---|
| grove-noon (12:00, sunny) | 8.9 | 12% | 22.0 | 2.8 | 2.8 |
| grove-evening (19:30) | 8.1 | 10% | 22.8 | 2.6 | 2.7 |
| grove-night (23:00) | 4.7 | 6% | 25.9 | 1.7 | 1.9 |
| grove-fog (12:00, FOGGY_SF) | 14.8 | 18% | 21.2 | **11.5** | 11.2 |
| car-close (Infernus, red) | 8.1 | 8% | 23.7 | 2.1 | 2.1 |
| skyline (17:00, downtown from Ganton) | 6.3 | 9% | 23.6 | 1.9 | 1.9 |

The frames' channel means agree to within 1.5 levels in every region of every scene but the fog's. What the
difference pictures show:

| area | what differs | |
|---|---|---|
| geometry | the same view and objects, with edges often a pixel off (rasterisation, the alpha-tested foliage's edges): most of the per-pixel difference, gone in the 8x8 means | wined3d and RWMBR draw the same triangles with other state; expected |
| lighting (#4602) | the buildings' day/night colours, the peds and CJ (skin), the world's directional light at noon, evening and night: within 1-2 levels a region | matches |
| fog (#4580) | **the port fogs more at middle distance**: the houses across the street and the trees 10-25 levels lighter in FOGGY_SF (r0c0 +25, r1c0/r1c1 +12), the near ground the same; in clear weather the skyline's far towers fade alike | settled (#4711): not the fog state but `CClouds::MovingFogRender`'s random sprites, placed elsewhere by each build; with them off or seeded alike the fog scene agrees as the clear ones do. The port's table fog is now clamped per pixel, as D3D9's and wined3d's |
| env maps (#4624) | the car's body: the same highlights and reflections in car-close, the door seams a little darker on Windows; no building env map in view | matches as far as seen |
| specular (#4625) | the car's light 1 highlight on the bonnet and roof: the same place and size | matches |
| gamma (#4700) | the port's window equals its back buffer through PC's ramp (the ramped column equals the unramped one); wine on Xvfb applies no ramp, so the Windows side can't show it | the ramp itself needs a real machine |
| post effects (#4453) | the colour filter: the frames' means agree (it's in both back buffers); no grain, heat haze or night vision in these scenes | matches |
| texture filtering | Windows' far grass and road a little sharper (the wrecked car's bonnet, the ground) | wined3d's or Mesa's mip choice; small |
| coronas | the street lights' coronas at night a little dimmer in the port | small; not followed |
| not the renderer | the peds placed before the density went to 0 (each run's own), the car's resting pose after its physics settle (a few pixels) | not compared |

**Saves** (`side-by-side.py saves`): each build saved grove-noon in slot 0 (the player at 2475, -1668, money $4464, the
new game's mission scripts ended first), and each save was loaded by both from the main menu:

| saved by | loaded by | 100 frames after the load |
|---|---|---|
| Windows (wine) | Windows | player 2475.33 -1668.00 13.32, area 0, 18:04 day 2, $4464 |
| Windows (wine) | Linux | the same |
| Linux | Windows (wine) | the same |
| Linux | Linux | the same |

(the clock is 6 hours on: saving does that, as at a savehouse). Both files are 202,752 bytes, PC's fixed size, and
differ in 2,052 bytes (the save's date, the peds and their random state). A save made while a mission script runs
crashes both builds on loading (a call through `ScriptsArray`), the matching normal exe too: a property of such a save,
not of the platform; the game itself never saves on a mission.

**More scenes** (2026-12-01, lxa; the port at 679c12c5f): the forms #4624, #4615 and #4580 asked to see. The hook takes
an area (an interior's) and can keep the HUD, and a `menu` scene grabs the main menu before any game
(`$GTASA_SCENE_MENU`).

| scene | what's in it | \|A-B\| | >24 | PSNR | \|A-B\| of 8x8 means | ramped: \|A-B\| of means |
|---|---|---|---|---|---|---|
| copcar-envmap | a cop car (`copcarla`) close up: the car pipeline's first env map (`vehicleenvmap128`) and specular light | 7.3 | 7% | 23.9 | 2.1 | 2.1 |
| casino-envmap | the Royal Casino's domes (`casroyale01-04_lvs`): the building pipeline's env map | 2.5 | 1% | 29.7 | 1.2 | 1.3 |
| flamingo-envmap | the Flamingo (`flamingo01_lvs`): the day/night building pipeline's env map, times the vertex colour | 10.5 | 19% | 20.9 | 3.1 | 2.9 |
| restaurant-dual | interior 1, `int_rest_main`'s walls: matfx's dual pass | 6.6 | 11% | 21.3 | 2.2 | 2.5 |
| fourdragons-env | interior 10, the gold Buddha (`triad_buddha01`): matfx's env map | 4.0 | 6% | 26.6 | 1.7 | 3.3 |
| grove-hud | grove-noon with the HUD: the radar, clock, money, health and weapon icon | 9.3 | 12% | 21.6 | 3.0 | 3.1 |
| menu | the main menu, no game started | 1.2 | 2% | 31.5 | 0.4 | 0.4 |

In every one the difference picture shows edges only (rasterisation a pixel off, alpha-tested foliage, the flamingo's
window grid), and no area of another shade: the env maps' reflections, the Buddha's gold, the dual-pass walls, the
HUD's widgets and the menu's text and background are the same. The cars' and the buildings' env maps differ by no
more than the scene around them. Not reachable in PC's data, so not in a frame: a matfx bump map on matfx's own
pipeline (`tikitorch01_lvs`'s bump-env and the other bump materials are on the building pipelines, which draw only
their env map; lx30's scan, #4707), and a dual pass with no base texture.

`side-by-side.py`'s picture pairs from these runs were kept with the pull request's notes, not in the repository.
The same scenes on a real Windows machine, the full-screen mode and the saves through a real Windows install are in
[Real Windows results](#real-windows-results-4735), with DirectSound's levels and panning (#4651's measurement).

### Real Windows results (#4735)

The same scenes on a real Windows machine (2026-12-01, win1): the user's laptop, Windows 11 Home 26100 (Spanish
locale), an **NVIDIA GeForce GTX 1050** (driver 32.0.15.8278) and an **Intel HD Graphics 630** (31.0.101.2111) in an
Optimus pair, the display on the Intel at 1920x1080, 120 Hz. The Windows exe is `build.py --nonmatching --link7`'s
with `scene-hook.patch`, the port the same commit's i386 build with the same patch on Mesa llvmpipe, as above.

**How it was run.** Everything was kept in one folder on the laptop (the game's files, the exes, the runs). Each run was
started in the user's session by a one-off scheduled task (`schtasks /create ... /it`, then `/run`, then `/delete`),
because a program started over ssh has no desktop. A `wscript` launcher set the run's environment, so no console
window showed. The patch's Windows switches made the runs unattended:

- `GTASA_SCENE_NODIALOG` presses OK in the device dialog with its own choices;
- `GTASA_SCENE` leaves the main menu at once, as the port's `GTASA_PORT_PLAY` does;
- `GTASA_SCENE_SHOT` writes the frame as D3D9 presented it (`RwGrabScreen`: `GetFrontBufferData`, before any gamma
  ramp) to a BMP when the scene is ready;
- `GTASA_SCENE_BRIGHTNESS` sets the menu's brightness;
- `GTASA_SCENE_NOINTRO` skips the movies and the title after the first load (the clang exe, which
  `playtest.skip_intro` can't patch): since hookD (#4427) the hook answers `CLoadingScreen::SkipIntroSetting` as
  `SkipIntro=1` does (#5539), without reading or writing the setting, so the ports skip them too (before, it hooked
  `osw.cpp` only);
- `GTASA_SCENE_RENDERER` chooses the clang exe's renderer;
- `GTASA_NO_MOVINGFOG` turns off lx33's moving fog (#4711);
- `GTASA_SCENE_FX` forces a post effect;
- `GTASA_SCENE_USERDIR` gives the run a user folder of its own (lx43): no `gta_sa.set` or save of the machine's
  user is read or written;
- `GTASA_SCENE_MODES` (`WxH,...`, `GTASA_SCENE_MODE_FRAMES` apart) changes the resolution in play as the menu does,
  and writes `mode <n> WxH camera WxH` and a frame for each (lx43, the clang exe's checks below).

A hidden PowerShell script in the same session read the display's mode, the GDI gamma ramp and the foreground window,
and took a GDI screenshot. The `GPU Engine` performance counters and `nvidia-smi` said which GPU drew. The game
created its user folder and registry key (`HKCU\Software\Rockstar North Ltd`) on the first run. Both were exported to
the test folder and removed afterwards, since neither was there before.

**Choosing the GPU without a system setting.** The device dialog lists one adapter, the Intel that drives the display
(Optimus gives D3D9 no second one). NVIDIA's driver profile for `gta_sa.exe` does the choosing: the same exe named
`gta_sa.exe` (in a folder of its own, run from the game's folder) draws on the GTX 1050. `nvidia-smi` lists it as a
C+G process, and its 3D engine and 22 MB of dedicated memory are on the NVIDIA LUID. Named anything else
(`sbs-hook.exe`) it draws on the Intel. Nothing in Windows' graphics settings or NVIDIA's control panel was changed.

**Frames** (800x600; A the real D3D9 frame, B the port's back buffer; the columns as above; "Intel" is the 8x8-block
difference of the Intel frame against the port's, "NV/Intel" that of the two GPUs; "detail" is the mean |pixel minus
its 1-pixel blur| over the frame's lower third, for NVIDIA / Intel / the port):

| scene | \|A-B\| | >24 | PSNR | \|A-B\| of 8x8 means | Intel: 8x8 | NV/Intel: 8x8 | detail |
|---|---|---|---|---|---|---|---|
| grove-noon | 3.8 | 4% | 26.5 | 1.3 | 1.3 | 0.3 | 6.21 / 6.15 / 5.91 |
| grove-evening | 3.5 | 3% | 27.1 | 1.2 | 1.2 | 0.3 | 5.27 / 5.27 / 5.10 |
| grove-night | 1.8 | 2% | 31.5 | 0.8 | 0.8 | 0.2 | 2.12 / 2.11 / 2.16 |
| grove-fog (moving fog off) | 3.1 | 2% | 28.2 | 1.3 | 1.2 | 0.4 | 5.05 / 4.96 / 4.83 |
| car-close | 2.4 | 1% | 32.2 | 0.6 | 0.7 | 0.2 | 6.15 / 6.10 / 6.82 |
| skyline | 1.7 | 2% | 31.6 | 0.5 | 0.6 | 0.1 | 9.15 / 9.14 / 9.11 |
| shadow-morning | 2.4 | 2% | 30.5 | 0.8 | 0.7 | 0.5 | 6.02 / 5.88 / 6.30 |
| shadow-noon | 2.5 | 1% | 30.1 | 0.7 | 0.7 | 0.3 | 6.27 / 6.12 / 6.53 |
| shadow-evening | 2.5 | 1% | 30.3 | 0.7 | 0.8 | 0.3 | 6.17 / 6.04 / 6.43 |
| menu | 3.0 | 3% | 21.8 | 2.1 | 2.1 | 0.0 | |
| grove-hud | 3.5 | 3% | 27.3 | 1.4 | 1.3 | 0.3 | 6.86 / 6.80 / 6.49 |
| copcar-envmap | 2.0 | 1% | 32.7 | 0.6 | 0.6 | 0.2 | 5.45 / 5.39 / 5.83 |
| casino-envmap | 0.4 | 0% | 38.7 | 0.3 | 0.3 | 0.1 | 1.64 / 1.62 / 1.65 |
| flamingo-envmap | 1.5 | 0% | 35.4 | 0.7 | 0.6 | 0.2 | 3.43 / 3.44 / 3.49 |
| restaurant-dual | 1.8 | 2% | 27.5 | 1.0 | 0.6 | 0.6 | 1.62 / 1.60 / 1.65 |
| fourdragons-env | 0.4 | 0% | 42.7 | 0.2 | 0.2 | 0.2 | 3.77 / 3.68 / 3.79 |

wine on the same commit, for three scenes (8x8 means): grove-noon wine/port 1.0, NVIDIA/wine 0.9; grove-fog 1.0 and
0.7; car-close 0.8 and 0.7. Detail: grove-noon wine 5.68, grove-fog 4.55, car-close 6.54.

- **The port matches real D3D9 more closely than wine did.** Every scene's 8x8-block difference is 0.2-1.4, and the
  menu's 2.1 is its text: PC takes its first language from Windows' locale (`osw.cpp`, `GetUserDefaultLCID`), so the
  laptop's menu is in Spanish and the port's in English. The difference pictures show edges, the peds placed before
  the density went to 0 and the cars' resting poses. No area is of another shade: the lighting, the env maps (copcar,
  car-close, casino, flamingo), matfx (restaurant, Four Dragons), the HUD and CJ's and the car's real-time shadows are
  all the same.
- **The two GPUs agree with each other** to 0.1-0.6 (peds aside), and each agrees with the port as well as the other
  does. The pass-through runs found nothing that depends on the driver.
- **Fog** (#4580, #4464): with the moving fog off, grove-fog is the same in every region, at 1.3 on NVIDIA and 1.2 on
  Intel. A real driver's table fog over w agrees with the port's, as wined3d's did. Underwater: below, under wine.
- **Texture filtering and mips** (#4464, lx36's grainier ground under wine): neither GPU's ground is grainier or
  sharper than the port's. Close crops of the forecourt look the same. The detail measure differs by under 6% in
  each direction (D3D9 a little more on the far ground at noon and in fog, the port a little more in the close
  scenes). wine's is the lowest of the three in two of three scenes. No driver default (LOD bias, anisotropy) shows.
- **Full-screen exclusive mode** (#4464): the matching renderer's full screen is a real mode change. While the game
  runs, the desktop's mode is 800x600 at 120 Hz, and it goes back to 1920x1080 when the game ends. Alt+Tab leaves
  the game minimised with the desktop back at 1920x1080. Restoring its window (as clicking its taskbar button does)
  brings 800x600 back, and the game goes on drawing: CPU time grows and the screen shows the scene, with no lost
  device left behind.
- **The gamma ramp** (#4464, #4700): the brightness was set to the menu's 0, 256 and 384. The front buffer is taken
  before the ramp, so it doesn't show it. GDI's `GetDeviceGammaRamp` of the display reads identity in every run,
  even at 0 and 384. D3D9's `SetGammaRamp` in full screen doesn't reach GDI's ramp on Windows 11, so a program can't
  read whether the panel applies it. It has to be seen by eye: move the menu's brightness slider in full screen on
  the laptop. The port's ramp is still checked only against PC's formula. **Seen by eye** by the user on the laptop
  (2026-12-03): it looks fine.
- **Post effects** (#4453): the colour filter is in every frame above and matches. The darkness filter, forced, is
  0.5 apart. Night vision, infrared, heat haze and the speed blur set in the hook's frame didn't show in either build
  (both agree, 1.0-1.8). The cause was the intro cutscene left running behind the scene, not a reset; see "Post
  effects and underwater" below.
- **A stall**: one Intel run (shadow-noon) stopped for good after the scene was applied, at 8 s of CPU. A second run
  passed. This is the original's loading-screen stall (CdStreamSync's lost wakeup, as under wine), not the port's.
  The runs now give up 90 s after the expected marker.

**Saves through a real Windows install** (#4464): the port saved grove-noon in slot 0 and the Windows exe loaded it
from the main menu: player 2475.36, -1668.00, 13.32, area 0, 18:04 day 2, $4464. The Windows exe saved it on the
laptop (code 0, 202,752 bytes) and the port loaded that file: 2475.33, -1668.00, 13.32, area 0, 18:04 day 2, $4464.
The same as under wine, both ways.

**The clang exe's renderers** (#4713/#4719; `tools/modern.py --link` with the Vulkan headers and SPIR-V table, and
`scene-hook.patch` for its switches):

| renderer | GTX 1050 | HD 630 |
|---|---|---|
| D3D9 | grove-noon plays (but at 640x480: the saved mode's index means another mode in this exe's list) | not run |
| OpenGL | menu shows; **grove-noon never loads** (no scene in 4 minutes, CPU spinning, killed) | menu and grove-noon reach their markers, but GDI captures white boxes on black |
| Vulkan | menu and grove-noon show | **never reaches the menu** (90 s, nothing captured) |

Two things are wrong in RWMBR's Windows full screen whatever the GPU. It doesn't change the mode (the desktop stays
1920x1080), and the game's 800x600 is drawn in the top left of the 1920x1080 screen (OpenGL, Vulkan on NVIDIA's
menu) or offset to the right (Vulkan's menu), with the rest black. Its `RwGrabScreen` gives a black frame (no D3D9
front buffer), so these were judged from the GDI screenshots. The OpenGL hang on NVIDIA, the Vulkan start on Intel
and the full-screen placement are left to the clang exe's issues: #4763 (the hang and the Vulkan start: a suspected
deadlock between the render queue's thread and the window's, fixed but not yet re-tested there; the #4763 item among
the window's events above), #4766 (white boxes in the GDI capture on the HD 630), #4767 (D3D9 at
640x480), #4768 (RWMBR's full screen), #4769 (`RwGrabScreen` black on OpenGL/Vulkan).

**Re-run after #4772** (2026-12-01, win1). I rebuilt the clang exe from #4772's head (366daf5b4, as merged): the main
thread's waits on the render queue answer the window. It has Vulkan and the scene hook, with its PDB next to it.
Each run had a 90 s cap and no retry, and a stack sample was ready to take on a hang. No run hung:

| renderer | GTX 1050 (`gta_sa.exe`) | HD 630 (another name) |
|---|---|---|
| OpenGL | menu, then grove-noon ready at frame 303 (20 s); was the hang after Start Game | menu and grove-noon ready; GDI still captures white boxes |
| Vulkan | menu and grove-noon ready | menu (9 s), then grove-noon ready (19 s); was never reaching the menu |

So #4763's two failures were the deadlock #4772 fixed. `nvidia-smi` lists the `gta_sa.exe` runs as C+G processes on
the GTX 1050, and the other name draws only on the Intel. On NVIDIA the game's frame is now centred and pillarboxed
in the 1920x1080 screen, at grove-noon with both renderers and at the Vulkan menu. The OpenGL menu's capture is
still offset to the right. The mode still isn't changed (#4768).

**Fixed since, under wine only** (rv10, 2026-12-01; to re-check on the laptop): RWMBR's full screen changes the
display's mode and gives the desktop's back on Alt+Tab and at the end (#4768, rv8's #4725 work), `RwGrabScreen` is
the frame on OpenGL and Vulkan (#4769: psGrabScreen read the stand-in device's black front buffer), and RWMBR's mode
list is D3D9's, so a resolution saved by one renderer is the same one in the others (#4767: the 640x480 was the
OpenGL/Vulkan runs' saved 800x600, index 1 of RWMBR's old list, read by D3D9 as its index 1, 640x480x16).

The HD 630's white boxes on black (#4766) now show with **Vulkan too**, at the menu and in grove-noon. So they come
from how GDI captures the Intel's presented window, or from the Intel present path, not from GL. The game reaches its
markers and the Intel's 3D engine is busy (22-32%). Whether the panel shows the frame has to be checked by eye.

**Screen capture of the GL and Vulkan full screen** (#4766, rv15, 2026-12-02; under wine only, to re-check on the
laptop). The user's own Win+PrtScn, in play with Vulkan, saved the intro's "Rockstar Games Presents" frame, and GDI's
capture showed white boxes or a stale frame. The panel showed the game, so the capture was reading something the
panel wasn't. The likely cause is the GPU drivers' full-screen heuristic. A GL or Vulkan window of exactly the
monitor's size (the borderless full-screen window, #4725/#4768) is taken by NVIDIA's and Intel's drivers for one they
flip straight to the display, past DWM. DWM's copy of the window keeps the last thing drawn through it: the intro
movie's frame, which DirectShow draws, or the white of a window never painted. Win+PrtScn, the Snipping Tool and GDI
all read that copy. PC's D3D9 doesn't have this problem because Windows 10 and 11 run a D3D9 exclusive device on
DWM's own flip model ("full-screen optimizations"), and DWM knows that frame. The fix, in `window_win32.cpp`'s
`CoverMonitor`:

- **Vulkan** asks for presentation through DWM: `VK_EXT_full_screen_exclusive` with
  `VK_FULL_SCREEN_EXCLUSIVE_DISALLOWED_EXT` on the swapchain, plus its instance extension
  `VK_KHR_get_surface_capabilities2`, each only when the loader and device list it. The window stays the monitor's
  size. A driver without the extension behaves as before, and the trace (`$GTASA_PORT_TRACE`) says
  `VK_EXT_full_screen_exclusive enabled` or `not there`. The present mode is the Linux port's: FIFO (or FIFO_RELAXED)
  with the flip's vsync, MAILBOX for a frame limit above the refresh where there is one, IMMEDIATE (else MAILBOX,
  FIFO_RELAXED, FIFO) without vsync (Display Setup's Vertical Sync Off, [above](#allow-tearing)). DWM's
  own independent flip can still take a composed swapchain, and capture sees that.
- **OpenGL** has no such request, so its window isn't the monitor's size. It starts one row above the monitor's top
  edge, a row that is off the screen. The drawable (`PortWindowGetDrawableSize`) is the rest of the window, the
  monitor's size, and GL's origin is the bottom left, so the swap's blit lands on the monitor 1:1 with nothing scaled.
  The window still covers the monitor, so the shell hides the taskbar. With a second monitor directly above, that row
  would show there as a black line.
- In full screen the game's `WM_SIZE` carries the mode's size whatever the window's size, so the camera stays the
  mode's size. Before, an Alt+Tab back into a borderless window of another size resized the camera to the monitor.
- `$GTASA_PORT_EXCLUSIVE` restores the old behaviour: a window of exactly the monitor's size and the driver's choice
  of exclusive mode. That may give a frame less latency, and the capture goes stale again.
- The trade-off: presentation through DWM can cost the drivers' direct flip, and with it perhaps a frame of latency
  when DWM composes rather than independently flips. D3D9 (PC's own path in this exe) is unchanged.

Under wine (no DWM, so this checks only that nothing broke): the trace shows `full-screen window 0,-1 800x601 on a
800x600 monitor (GL: a row above it, for DWM)` for OpenGL and `(Vulkan: exclusive disallowed)` for Vulkan. Wine's
Vulkan on lavapipe has no `VK_EXT_full_screen_exclusive`, so it's `not there`. The OpenGL menu frame is identical to
the unchanged exe's (99 dB), so the image is placed 1:1. Against the unchanged exe at the same commit, grove-noon is
within run-to-run noise (8x8 means 0.1 on OpenGL, 0.2 on Vulkan), and so is the frame rate. The Vulkan
menu frame is identical too.

**To re-check on the laptop** (both GPUs: `gta_sa.exe` runs on the GTX 1050, any other name on the HD 630), with
OpenGL and Vulkan, at the desktop's 1920x1080 and at a changed mode (800x600):
1. Win+PrtScn in play, and the Snipping Tool. Each should save the frame on the panel, not the intro or white boxes.
   The harness's GDI capture should match too.
2. With `GTASA_PORT_TRACE=1` and `GTASA_PORT_LOG`: Vulkan's `VK_EXT_full_screen_exclusive enabled` on each GPU, and the
   `full-screen window` line (`0,-1 1920x1081` for GL).
3. The taskbar stays hidden in play, there's no line at the top or bottom edge, and Alt+Tab out and back works.
4. PresentMon, if it's installed, should show the present mode as `Composed: Flip` or `Hardware Composed: Independent
   Flip`, not `Hardware: Legacy Flip`. Running again with `GTASA_PORT_EXCLUSIVE=1` should bring back the stale capture,
   which confirms the cause.
5. If GL on either GPU still captures stale: the driver also treats a window that covers the monitor with a hidden row
   as full screen. In that case, try NVIDIA's "Vulkan/OpenGL present method: Prefer layered on DXGI swapchain".

**Re-checked on the laptop** (2026-12-02, lx43; #4766, #4780). The clang exe is `modern.py --link --opt` (-O2) at
d9b0d1c11 with `scene-hook.patch`, in a copy of the game folder: `gta_sa.exe` on the GTX 1050 and another name on the
HD 630. Each run starts in full screen at 800x600 (the default with a fresh `gta_sa.set`) and plays grove-noon. Once
the scene is ready, the hook changes the resolution in play as the menu's entry does (`GTASA_SCENE_MODES`): to
1920x1080, 1024x768, 1280x1024, 800x600 and 1920x1080, about 15 s apart. At the start and after each change, GDI's
`CopyFromScreen` took the whole screen and the game took its own frame (`RwGrabScreen`). Then Alt+Tab out and back.
The table compares the game's frame, through PC's gamma ramp at the default brightness, with the screen capture
(8x8-block difference; GDI's capture is taken after the ramp):

| run | 800x600 at the start | 1920x1080 | 1024x768 | 1280x1024 | 800x600 | 1920x1080 again |
|---|---|---|---|---|---|---|
| OpenGL, GTX 1050 | 0.4 | 0.3 | 0.4 | 0.3 | 0.3 | 0.3 |
| OpenGL, HD 630 | 0.3 | 0.5 | 0.5 | 0.4 | 0.2 | 0.5 |
| Vulkan, GTX 1050 | 0.5 | 0.2 | 0.4 | 0.5 | 0.4 | 0.5 |
| Vulkan, HD 630 | 0.3 | 0.4 | 0.3 | 0.3 | 0.4 | 0.5 |

- **Screen capture sees the live frame** (#4766, after #4794) with both renderers on both GPUs, in every mode. No
  intro frame, no stale frame, and no white boxes on the HD 630, where GL and Vulkan both showed them before. Without
  the ramp the difference is a uniform 11.7, which is the ramp itself. So the panel gets the frame through PC's gamma
  ramp at the swap.
- **The trace**: Vulkan says `VK_EXT_full_screen_exclusive enabled` on both GPUs (NVIDIA Vulkan 1.4.312, Intel 1.3.215).
  Its window is `full-screen window 0,0 WxH on a WxH monitor (Vulkan: exclusive disallowed)` at every mode. OpenGL's
  is `0,-1 1920x1081 on a 1920x1080 monitor (GL: a row above it, for DWM)`, and likewise `0,-1 800x601`, `1024x769`
  and `1280x1025` at the others. Every change is a real display mode change (`display mode 1024x768 at 120 Hz:
  changed (0)`), and back at 1920x1080 the desktop's mode is restored.
- **Resolution changes in play** (#4780, after #4784): the camera has the new mode's size at every change (`mode 0
  1920x1080 camera 1920x1080`, ...). Each frame, scaled to 800x600, is 1.2-1.4 from the start frame (8x8; the
  worst region 1.5), with no lit rectangle, no darker band and no stretch, on all four runs.
- **Alt+Tab** (all four runs): the game minimises, Explorer takes the foreground, and the display stays at the mode.
  Back (restored as its taskbar button would), the game has the foreground again and draws: CPU time grows, and the
  capture shows PC's pause menu, which the game opens when it loses the focus.

**Post effects and underwater** (2026-12-02, lx43; item 8 and item 1's underwater scene). `scene-hook.patch` now
forces each effect at the start of `CPostEffects::Render` (`$GTASA_SCENE_FX`, the `fx-*` scenes: grove-noon with one
effect). Another fix was needed first, and that one was in the hook itself. A new game's intro cutscene starts about
110 frames in, which was after the hook had placed the scene. The hook's fixed camera then made the cutscene
impossible to skip: `Update_overlay` calls `SkipCutscene` only under the flyby camera. So the cutscene ran on behind
every scene, `IsCutsceneRunning()` stayed set and `Render`'s `m_bInCutscene` with it. That flag turns off night and
infrared vision (and `IsVisionFXActive`'s lights), so win1's frames had no vision effect in either build. The flags
weren't being reset. The hook now waits for the intro cutscene to be skipped and cleaned up and places the scene 100
frames later. It also clears the intro mission's help text and the zone name every frame, and stops its flashing radar
(`CHud::m_ItemToFlash`, #4791): `CHud::DrawRadar` draws a flashing radar on 8 frames of 16 only, so grove-hud's frame
had a radar or not by the frame it was grabbed at, which went with the build's speed (missing in the -O0 clang exe and
the port's lavapipe runs, drawn in the faster ones). The moving fog's random
sprites are off in grove-fog and grove-rain (`movingfog=False`, which sets lx33's `GTASA_NO_MOVINGFOG`). `rand` is
seeded alike at the start of `Render`, so the heat haze's random shifts are the same sequence in both builds. The grain
reseeds itself from the clock, and the water ripple and the sea's surface move with the clock, so those still differ
a little between builds.

The Windows exe under wine (A) against the port (B), with GL ES 2 and with Vulkan (lavapipe); the columns as above,
and "worst region" is the largest difference of a 4x3 region's channel mean:

| scene | what it shows | \|A-B\| | >24 | PSNR | \|A-B\| of 8x8 means | worst region | Vulkan: 8x8 / worst region |
|---|---|---|---|---|---|---|---|
| grove-noon | the reference, colour filter only | 1.9 | 1% | 31.8 | 0.6 | 0.9 | 0.7 / 0.9 |
| fx-night | night vision: green, the switch-on flash spent, grain 48 | 8.6 | 8% | 26.6 | 2.5 | 1.0 | 2.3 / 0.6 |
| fx-infrared | infrared: the heat objects' lights, purple, grain 64 | 9.0 | 16% | 25.6 | 2.6 | 1.4 | 2.7 / 1.4 |
| fx-heathaze | `HeatHazeFX(1.0)`, the shifted tiles | 2.5 | 2% | 30.9 | 0.9 | 1.0 | 0.9 / 0.9 |
| fx-speed | `SpeedFX(1.0)`: the blur and darkening | 1.7 | 1% | 36.9 | 0.6 | 1.4 | 0.5 / 0.9 |
| fx-darkness | the darkness filter and its radiosity | 0.8 | 1% | 38.7 | 0.3 | 0.3 | 0.2 / 0.3 |
| fx-grain | `Grain(64)` alone | 9.2 | 10% | 25.8 | 2.7 | 0.7 | 2.6 / 0.8 |
| fx-water | the underwater ripple and tint above water (`m_waterEnable`) | 4.0 | 5% | 28.1 | 1.1 | 0.8 | 1.4 / 0.9 |
| fx-radiosity | `Radiosity` ("trails"): nearly nothing, as lx25 found (#4453) | 1.7 | 1% | 32.5 | 0.5 | 0.9 | 0.7 / 1.2 |
| fx-cctv | the CCTV lines (**fixed**: 52.8 / 47% / PSNR 9.0 before) | 0.9 | 0% | 36.2 | 0.4 | 0.4 | 0.3 / 0.4 |
| fx-fog | `CPostEffects::Fog` | 2.1 | 1% | 32.9 | 0.8 | 0.9 | 1.4 / 0.7 |
| underwater | the sea off Santa Maria Beach, 3 m down, CJ swimming above: the camera's underwaterness turns on the ripple, its tint, the heat haze pass and the water fog | 1.8 | 0% | 39.3 | 0.9 | 0.7 | 0.5 / 0.5 |
| grove-rain | the rain's grain and streaks (RAINY_LA) | 10.5 | 10% | 25.1 | 8.5 | 19.0 | |

- **Every effect matches** in its colours and placement. The grain (night, infrared, grain alone) is noise: per
  pixel it is 8-9 levels apart, but a region's mean agrees to 1.4 or less. GL against Vulkan is the same distance
  apart (8x8 2.4-2.5), so that much is just the noise.
- **Underwater** matches: the fog colour, the depth darkening, the ripple and the seabed. The difference picture shows
  only the moving surface and CJ's pose.
- **grove-rain** can't be compared frame to frame. Two runs of the same build differ as much as the two builds do
  (8x8 11.5 for Windows against Windows, 11.7 for the port against the port), because the rain draws large random soft
  patches. Not a renderer difference.
- **The CCTV lines were a row low in the port, now fixed.** `CCTV()` draws 2-pixel quads at whole coordinates every
  4 rows. D3D9 covers rows 0-1, 4-5 and so on, and the port covered rows 1-2, 5-6. RWMBR's Im2D projection
  (`baim2dgl.cpp`) shifts every vertex half a pixel, D3D9's pixel centres onto GL's (#4744). That puts a quad's edges
  exactly on GL's pixel centres, and GL resolves those ties the other way in a flipped target. The shift is now a 128th
  of a pixel less than half, so no edge falls on a centre and both rules give D3D9's rows. Texture coordinates move by
  under 1% of a texel. shadow-noon (8x8 0.9) and grove-hud (0.7) stayed as they were with the change.

**The same scenes on real D3D9** (2026-12-02, lx43): the laptop's GTX 1050 (`gta_sa.exe`) and HD 630 (another name).
The exe is `build.py --nonmatching --link7`'s at d9b0d1c11, with `scene-hook.patch` (#4793's radar hold, #4795's 15 s
settle). The port is the same commit's i386 GL build on llvmpipe. A is the D3D9 front buffer (`GTASA_SCENE_SHOT`), B
the port's back buffer. The columns are as above, plus "NV/Intel", the 8x8 difference between the two GPUs:

| scene | \|A-B\| | >24 | PSNR | \|A-B\| of 8x8 means | worst region | Intel: 8x8 / worst region | NV/Intel: 8x8 |
|---|---|---|---|---|---|---|---|
| grove-noon | 3.7 | 4% | 27.3 | 1.2 | 2.0 | 1.2 / 1.9 | 0.2 |
| fx-night | 9.5 | 11% | 25.7 | 2.7 | 0.9 | 2.6 / 0.8 | 2.4 |
| fx-infrared | 9.9 | 20% | 24.3 | 2.9 | 1.2 | 2.9 / 1.4 | 2.4 |
| fx-heathaze | 3.5 | 4% | 28.3 | 1.1 | 1.5 | 1.2 / 1.9 | 0.5 |
| fx-speed | 2.4 | 1% | 34.2 | 1.0 | 2.0 | 1.0 / 2.0 | 0.1 |
| fx-darkness | 1.1 | 1% | 38.1 | 0.4 | 0.7 | 0.4 / 0.6 | 0.1 |
| fx-grain | 9.7 | 11% | 25.0 | 2.8 | 1.4 | 2.9 / 1.4 | 2.6 |
| fx-water | 5.1 | 6% | 26.3 | 1.5 | 2.3 | 1.4 / 1.4 | 1.4 |
| fx-radiosity | 3.1 | 3% | 28.7 | 1.0 | 1.5 | 1.1 / 1.9 | 0.3 |
| fx-cctv | 1.7 | 2% | 31.0 | 0.6 | 0.8 | 0.6 / 0.7 | 0.1 |
| fx-fog | 3.4 | 3% | 28.7 | 1.3 | 1.3 | 1.4 / 1.6 | 0.4 |
| underwater | 1.9 | 0% | 38.7 | 0.8 | 0.7 | 0.8 / 3.1 | 0.9 |
| grove-rain | 41.7 | 87% | 14.8 | **41.5** | 72.2 | 29.6 / 50.4 | 15.1 |

- **Every post effect and the underwater scene match real D3D9**, on both GPUs, as closely as the scenes without
  effects (grove-noon 1.2, as in win1's runs). The grain is random, and the two GPUs differ by the same 2.4-2.6. The
  worst regions (2.0 at most) are the top row's sky and palms, as in grove-noon. The CCTV lines are on D3D9's rows
  (0.6). Underwater on the Intel, one region of 3.1 is the moving surface (the two GPUs also differ there, 2.5).
- **grove-rain** is much hazier on real D3D9: frame means 137 (NVIDIA) and 125 (Intel), against 96 in the port and
  103 under wine. The two GPUs differ from each other (15.1) by less than either differs from the port. The haze comes
  in soft bright patches, which are the rain's own particles, not a post effect: the moving fog is off, and
  `CPostEffects::Render`'s rain grain is small. It grows with the frame rate (NVIDIA 90 fps, Intel 81, wine and the
  port on llvmpipe much lower), so it looks like the game's own frame-rate dependence and not a renderer
  difference. It is: the port at the laptop's frame rates is as hazy (lx48, #4799, below).
- **How the runs were made safe on a machine someone plays on.** The user plays the clang exe on the laptop, so their
  own user folder (and `gta_sa.set`) is there. The hook's new `$GTASA_SCENE_USERDIR` gives each run a user folder of
  its own, so the user's settings are neither read nor written. The harness records the user folder's and the
  registry key's state before each run, backs them up, and afterwards checks the folder is unchanged; it removes the
  key only if the run created it. All 26 runs left the folder unchanged. `GTASA_SCENE_NOINTRO` skips the logos and
  movies: before `$GTASA_SCENE_USERDIR`, the first attempts read the user's settings (1280x1024) and stalled on the
  intro's NVIDIA logo.

**DirectSound's levels and panning** (#4651; `port/linux/tools/dslevels.cpp`, the same program on both sides).
On Windows it runs on real DirectSound and measures the output by WASAPI loopback inside the program (no recorder,
no Stereo Mix, no setting changed). On Linux it runs on the port's `dsound_openal.cpp` and `dslevels.py` measures
OpenAL Soft's wave writer. The setup is the game's: `InitialisePrimaryBuffer`'s listener (front +y, top -z, roll-off
0, Doppler 0), AEStaticChannel_PC's 3D buffers (mono, `DSBCAPS_LOCSOFTWARE | CTRL3D`, `DS3DALG_DEFAULT`), and white
noise at -30 dBFS RMS. The laptop has no free hardware 3D buffers, so software 3D is PC's path there; its speaker
config is 0x140004 (stereo, wide). Levels are per channel, L / R, in dB against the source:

| case | Windows DirectSound | the port before #4771 (OpenAL Soft, basic stereo) | the port since #4771 |
|---|---|---|---|
| 2D mono buffer, 0 mB | 0.0 / 0.0 | -4.5 / -4.5 | 0.0 / 0.0 |
| 3D ahead, 10 m | -7.8 / -7.8 | -4.5 / -4.5 | -7.8 / -7.8 |
| 3D 90° right, 10 m | silent / -4.9 | silent / 0.0 | silent / -4.8 |
| 3D 90° left, 10 m | -4.9 / silent | 0.0 / silent | -4.8 / silent |
| 3D behind, 10 m | -7.8 / -7.8 | -7.9 / -7.9 | -7.8 / -7.8 |
| 3D 90° right, 1 m | -10.0 / -6.3 | silent / 0.0 | -10.0 / -6.4 |
| 3D 45° right, 10 m | -10.1 / -6.3 | -22.5 / 0.0 | -10.1 / -6.3 |
| 3D ahead, 100 m | -7.8 / -7.8 | -4.5 / -4.5 | -7.8 / -7.8 |

More cases, measured for #4771 on the same laptop with the same program, give the law its shape ("up" is the
listener's top, -z in the game's coordinates):

| case | Windows DirectSound | the port since #4771 |
|---|---|---|
| 3D 22.5° right, 10 m | -8.8 / -7.0 | -8.8 / -7.0 |
| 3D 67.5° right, 10 m | -12.6 / -5.6 | -12.6 / -5.6 |
| 3D 135° right (behind), 10 m | -10.1 / -6.3 | -10.1 / -6.3 |
| 3D above, 10 m | -7.8 / -7.8 | -7.8 / -7.8 |
| 3D 90° right, 10° up, 10 m | -32.9 / -4.9 | -32.7 / -4.8 |
| 3D 90° right, 30° up, 10 m | -27.8 / -5.0 | -27.6 / -4.8 |
| 3D 90° right, 45° up, 10 m | -25.4 / -5.0 | -25.3 / -4.8 |
| 3D 90° right, 45° down, 10 m | -25.4 / -5.0 | -25.3 / -4.8 |
| 3D 90° right, 60° up, 10 m | -23.1 / -5.0 | -22.9 / -4.9 |
| 3D 90° right, 80° up, 10 m | -12.2 / -5.7 | -12.1 / -5.7 |
| 3D 45° right, 45° up, 10 m | -10.2 / -6.3 | -10.1 / -6.3 |
| 3D 90° right, 0.5 m | -8.8 / -7.0 | -8.8 / -7.0 |
| 3D 90° right, 1.5 m | -11.8 / -5.8 | -11.8 / -5.8 |
| 3D 90° right, 2 m | -14.8 / -5.3 | -14.8 / -5.3 |
| 3D 90° left, 2 m | -5.3 / -14.8 | -5.3 / -14.8 |
| 3D 90° right, 4 m | silent / -4.9 | silent / -4.8 |
| 3D 90° right, 45° up, 2 m | -11.3 / -5.9 | -11.3 / -5.9 |
| 3D 45° right, 1 m | -8.6 / -7.1 | -8.6 / -7.2 |
| 3D 45° right, 2 m | -9.6 / -6.6 | -9.6 / -6.6 |
| 3D 135° right, 1 m | -8.6 / -7.1 | -8.6 / -7.2 |
| 3D at the listener | -7.8 / -7.8 | -7.8 / -7.8 |

- **DirectSound's software 3D is constant power at -4.8 dB.** Ahead, it gives -7.8 dB in each channel; at 90° it
  gives -4.9 dB in the near channel and nothing in the far one. Behind is the same as ahead (no front/back cue). At
  45° the split is -10.1 / -6.3, a gentle pan. Within the minimum distance (1 m) it pans less. `+x` is the right
  channel on both, and with roll-off 0 distance changes nothing on both.
- **Before #4771 the port's 3D sounds were louder and panned harder.** They were 3.3 dB louder ahead and 4.9 dB louder at the side.
  At 45° the port is already almost fully to one side: -22.5 / 0.0 against Windows' -10.1 / -6.3. Behind is the same
  level (-7.9) on both. So against the 2D streams (the music and the radio, stereo 2D buffers), the port's sound
  effects sit about 3-5 dB louder than on PC, and more to one side.
  (lx21's earlier figures, -5 dB ahead and -0.8 / -15.3 at the side, came from a harness of its own; this table is
  the like-for-like one.)
- **A mono 2D buffer** plays at unity on Windows and played at -4.5 dB in the port before #4771, which put it on
  `AL_DIRECT_CHANNELS_SOFT`, where a mono source is centred at -4.5 dB. The game's own 2D buffers are stereo (the
  streams), which the port plays at unity (Audio, above), so the game wasn't affected.
- **DirectSound's law, as fitted (#4771):** constant power at -4.8 dB, the right channel taking (1 + t) / 2 of it and
  the left (1 - t) / 2. In the listener's horizontal plane t is the tangent of half the azimuth, x / (h + |y|) with h
  the horizontal distance (0 ahead and behind, 0.41 at 45°, 1 at 90°). Above or below, |z| adds a little to the
  denominator (0.0183 |z|): at 90° right and 45° up the far channel is at -25.4 dB, not silent. Within 2.5 m
  horizontally t shrinks in proportion (h / 2.5) at any azimuth, so at 0.5, 1, 1.5 and 2 m to the right the
  channels are 1.8, 3.7, 6.0 and 9.5 dB apart. Every 3D case above is within 0.2 dB of the law. The game never sets
  a minimum distance, so the 2.5 m is measured only at DirectSound's default of 1 m.
- **The port pans as DirectSound since #4771.** `dsound_openal.cpp` gives each mono buffer to OpenAL Soft as stereo
  floats with its own gain per channel (`AL_DIRECT_CHANNELS_SOFT`, so OpenAL Soft pans nothing): a 3D buffer at
  `PanGains`' law from its position and the listener's (kept by the port, not OpenAL's listener), a 2D one at unity
  (so the mono 2D row matches too). The gains ramp from one mixer block to the next. With EAX, the send to FXSlot0 takes
  the same samples, at EAX's level against them (#4923, "EAX's levels and width"). The port's column is
  `dslevels.py` on OpenAL Soft's wave writer: every case within 0.2 dB of Windows.
- **Measured again on main** (2026-12-03, snd1, at 1c264e669, after #4846's changes to `dsound_openal.cpp`):
  `dslevels.py` gives the "since #4771" column again to 0.1 dB (2D 0.0 / 0.0; ahead -7.8 / -7.8; 90° right 10 m
  silent / -4.8; 90° left 10 m -4.8 / silent; behind -7.8 / -7.8; 90° right 1 m -10.0 / -6.4; 45° right -10.1 / -6.3).
- **A sound that seems to swap speakers** (user, 2026-12-03: now and then, with different sounds). Not reproduced
  in the layer: on the wave writer, 40 short 3D sounds back to back on new buffers (as `CAEStaticChannel` makes one
  per sound: created at the origin, positioned, then played at `Service`) alternating 5 m left and right, a looped
  sound at the listener with 5 cm of jitter a frame, one orbiting at 3 m and one still at 0.36 m each come out
  steady in every 5 ms block: each new sound starts at its own side, the jittered and near ones stay centred, the
  orbit pans smoothly. The game's own positions (`SetPosition` traced through a 150 s `GTASA_PORT_PLAY` run) show
  no sound within 60 m whose pan jumps by more than 0.8 between frames. The game positions its sounds once a frame
  (`CAESoundManager::Service`, then `CommitDeferredSettings`) and sets the listener once
  (`InitialisePrimaryBuffer`), so applying DirectSound's deferred settings at once changes nothing it hears. One
  difference from PC's software path remains: **EAX's reverb**, which PC gave only with an EAX card. Its tail
  reaches both speakers, alternating by a few dB from one 20 ms block to the next, and at a Room of 0 mB it's as loud
  as the dry sound (a 50 ms burst at 90° right: GENERIC's tail -31 / -32 dB against the direct -30 dB in the right
  channel; SEWERPIPE's -25 / -27), so a sound panned to one side is heard again from the other. In the 150 s run the
  game set Rooms of -1000 and -1200 mB (environments 2 and 4: a tail about 10 dB lower) and -10000 (none) for the
  rest. `GTASA_PORT_EAX=0` plays as PC
  without an EAX card; if the swapping goes with it, the reverb is the cause. **It did** (the user's A/B, 2026-12-03),
  and #4923 fixed it (snd2): the reverb was 7.8 dB too loud against the direct sound, and its decorrelated tail swung
  from speaker to speaker in the gaps between syllables. The send is now at EAX's level and the tails are narrowed
  (Audio, "EAX's levels and width"): a voice 3 m ahead in ROOM at -1000 mB had its gaps 11.8 dB under the direct
  sound with 31 of 89 blocks more than 3 dB to one side and 6 side changes in 1.3 s; now 15.4 dB under, 0 blocks and
  0 changes. The direct path never moved: with 15-20 cm of jitter a frame at the listener, 1 and 3 m ahead or 1 and
  2 m behind, EAX on or off, every 5 ms block of the direct sound stays within 0.5 dB of the middle.

**grove-rain's haze goes with the frame rate, on PC as in the port** (#4799, lx48). On the laptop grove-rain was much
hazier than the port and wine (#4798): frame means 137 (GTX 1050, 90 fps) and 125 (HD 630, 81 fps) against 96 and 103
at 25-38 fps. It is PC's own code. `CWeather::AddRain` (`CWeather::Update`, once a frame) adds a `prt_sand2` haze
sprite (alpha up to `Rain * 0.2`, life 5 s in effects.fxp) and `Rain * 5` drops of 15 + `Rain * 2` `prt_splash`
splashes each, all once a frame, not by the time step. The particles live by the time step, so at 90 fps three times
as many are alive as at 30. (`rainAlpha`'s ramp, 0.0025 a frame, only changes how fast the haze sets in.)
`RenderRainStreaks` draws its fixed number of streaks every frame, so they don't add up. The port on the RX 5700 XT
(GL ES 2, radeonsi), frame rate held by the scene hook's new `$GTASA_SCENE_FPS` (a wait in its frame; `side-by-side.py` passes it on from its
environment), 3 runs of 6 frames 1.5 s apart, a
lightning flash left out:

| port's frame rate | frame mean: median (range) | 8x8 means against GTX 1050 / HD 630 |
|---|---|---|
| 30 | 103.5 (93.5-120.9) | 33.7 / 22.9 |
| 78-81 | 130.9 (109.3-139.3) | 14.7 / 12.9 |
| 90 | 134.7 (114.5-156.8) | 14.9 / 15.1 |
| 107-112 (no limit) | 131.4 (114.0-144.9) | 15.1 / 13.4 |
| 90, `AddRain` on one frame in 3 (test only) | 102.8 (95.2-123.2) | 34.5 / 22.7 |

At the laptop's frame rates the port is as hazy as real D3D9 (laptop 137 and 125), and its frames are as far from the
laptop's (8x8 13-15) as the laptop's two GPUs are from each other (15.1). The rain is random from frame to frame, so
that is the floor. At 30 fps it is 23-34, as far off as lx43's port and wine frames were. With `AddRain` run on one frame in three at 90 fps, the haze is back
to the 30 fps one, so the extra haze is all `AddRain`'s particles. Above about 90 fps it stops growing. Not a renderer
difference: compare grove-rain only at the same frame rate, and with `GTA_FIXES` off.

**The rain's frame-rate fix** (#4799, lx49; asked for by the user). Under `GTA_FIXES` (the ports' default),
`CWeather::AddRain` adds its haze sprite and drops once per 2.0 of time step (1/25 s, the rate PC's default frame
limiter gives: its 1000/30 ms wait plus the vsync flip land on 25 fps, as the port with the limiter on does) instead of
once a frame, the fraction carried to the next frame, so the limiter's look is kept at every frame rate. The streaks
and the sand storm's particles are as they were. Same rig as above (x64 port, RX 5700 XT, GL ES 2), 2 runs of 6 frames
at each rate, lightning flashes (mean over 170) left out:

| frame rate | `GTA_FIXES` on: median (range) | `GTA_FIXES` off |
|---|---|---|
| 25 | 96.9 (92.7-111.9) | 101.0 (92.1-112.8) |
| 30 | 96.0 (92.5-103.6) | 99.1 (94.1-110.0) |
| 60 | 96.5 (89.7-123.5) | 121.4 (103.9-126.5) |
| 90 | 98.1 (90.9-116.6) | 132.3 (117.5-158.9) |
| 103-108 (no limit) | 95.5 (90.0-120.3) | 131.5 (113.1-144.9) |

With the fix the haze is the same from 25 fps to no limit (medians 95.5-98.1); without it, it grows with the frame
rate as before. The laptop's D3D9 frames (#4798, 81 and 90 fps) were with PC's exe, so they keep the hazy look.

The gamma ramp, the last item, was judged fine by eye by the user (2026-12-03).

### Every build and renderer against D3D9 (#4689)

`side-by-side.py matrix` runs every scene with every build and renderer and compares each frame with the cl 13 exe's
D3D9 under wine (`cl13-d3d9`: wined3d on llvmpipe, the same reference as above). The labels:

- `clang-d3d9`, `clang-opengl`, `clang-vulkan`: the clang exe (`modern.py --link`, -O0) under wine. The hook's
  `$GTASA_SCENE_RENDERER` picks the renderer, `$GTASA_SCENE_NODIALOG` OKs the dialog and `$GTASA_SCENE_NOINTRO` skips
  the intro. Wine's Vulkan runs on lavapipe (`$GTASA_WINE_VK_DRIVER_FILES`, by default NixOS's x86-64 lvp ICD);
- `clang-o2-*`: the same with `modern.py --link --opt`'s -O2 exe (#4714);
- `linux-gles2`, `linux-vulkan`: the port on Xvfb (llvmpipe, lavapipe; the sandbox hides `/dev/dri`);
- `linux-gles2-gpu`, `linux-vulkan-gpu` (`--gpu`): the port on the machine's GPU with SDL's offscreen driver. The
  sandbox binds only `/dev/dri`, and Vulkan uses `$GTASA_GPU_VK_DRIVER_FILES` (here the i686 RADV ICD).

The hook's "ready" line now carries the real frame rate (`GetTickCount`) over the second half of the 200 settling
frames, with the frame limiter off from "applied" on. Since #4792 "ready" also waits for 15 s of game time after
"applied" (`$GTASA_SCENE_SETTLE_MS`), so a fast run is as settled as a slow one (below). The matrix keeps it beside each frame (`<scene>-<label>.fps`) and
writes `matrix.md`. Vulkan runs write their shader flag sets (`-shaders.txt`, for `vkspirv.py --merge`). A frame
already in `--out` is kept: `--again` retakes it, `--only` picks labels and `--table-only` only builds the table. The
clang exe's GL and Vulkan frames carry PC's gamma ramp: RWMBR applies it at the swap, and the root window grab sees
it, while wined3d sends its ramp to the X screen, which Xvfb ignores. So they are compared with the ramp put on the
reference.

**Results** (2026-12-02, rv14; 800x600, the 28 scenes; RX 5700 XT for the GPU runs). The cl 13 exe and `linux-gles2`
were built at b5e3b39e5 and the rest at be6a2e7a2 (#4787's full SPIR-V table, #4714's -O2). Nothing between the two
commits touches the D3D9 or GL ES paths. Each cell is |A-B| of 8x8 means / PSNR (dB) of the whole frame against `cl13-d3d9`:

| scene | cl13-d3d9 | clang-d3d9 | clang-opengl | clang-vulkan | clang-o2-d3d9 | clang-o2-opengl | clang-o2-vulkan | linux-gles2 | linux-gles2-gpu | linux-vulkan | linux-vulkan-gpu |
|---|---|---|---|---|---|---|---|---|---|---|---|
| grove-noon | — | 0.3 / 35.6 | 0.6 / 31.3 | 0.8 / 30.7 | 0.4 / 32.8 | 0.8 / 30.6 | 0.8 / 30.6 | 0.8 / 30.2 | 2.1 / 26.9 | 0.8 / 29.0 | 2.0 / 27.3 |
| grove-evening | — | 0.2 / 33.4 | 0.7 / 31.1 | 0.7 / 30.6 | 0.9 / 34.0 | 0.7 / 31.6 | 0.7 / 31.0 | 0.6 / 31.4 | 3.1 / 27.5 | 0.6 / 30.7 | 3.0 / 27.5 |
| grove-night | — | 0.7 / 43.6 | 1.1 / 32.1 | 1.0 / 33.2 | 0.5 / 43.5 | 1.1 / 33.2 | 1.1 / 33.3 | 1.1 / 34.3 | 0.9 / 31.9 | 1.0 / 34.8 | 0.8 / 31.0 |
| grove-fog | — | 0.7 / 44.5 | 0.6 / 35.0 | 0.6 / 35.1 | 1.2 / 43.4 | 0.6 / 35.0 | 0.7 / 35.1 | 0.5 / 34.3 | 3.0 / 30.0 | 0.5 / 34.4 | 3.4 / 30.0 |
| car-close | — | 0.3 / 39.3 | 0.4 / 33.8 | 0.6 / 33.5 | 0.1 / 39.0 | 0.5 / 33.3 | 0.5 / 30.0 | 0.7 / 28.6 | 2.6 / 29.3 | 0.5 / 31.9 | 2.1 / 30.0 |
| skyline | — | 0.2 / 32.7 | 0.3 / 39.9 | 0.4 / 34.5 | 0.2 / 43.6 | 0.3 / 37.5 | 0.6 / 30.8 | 0.6 / 32.6 | 1.7 / 32.1 | 0.4 / 33.0 | 1.3 / 29.9 |
| shadow-morning | — | 0.3 / 30.3 | 0.6 / 29.5 | 0.6 / 29.4 | 0.3 / 29.6 | 0.7 / 28.9 | 0.4 / 32.9 | 0.5 / 30.2 | 2.5 / 27.7 | 0.5 / 29.9 | 2.2 / 28.4 |
| shadow-noon | — | 0.3 / 33.3 | 0.6 / 31.9 | 0.6 / 30.7 | 0.3 / 32.8 | 0.6 / 31.4 | 0.6 / 31.0 | 0.5 / 33.3 | 2.8 / 29.8 | 0.5 / 32.2 | 2.6 / 29.9 |
| shadow-evening | — | 0.2 / 31.8 | 0.4 / 32.4 | 0.4 / 32.5 | 0.1 / 34.5 | 0.5 / 32.1 | 0.4 / 31.6 | 0.5 / 30.3 | 2.3 / 30.4 | 0.4 / 31.5 | 2.0 / 30.5 |
| menu | — | 0.0 / 106.7 | 0.0 / 52.2 | 0.0 / 52.2 | 0.0 / 106.7 | 0.0 / 52.2 | 0.0 / 52.2 | 0.0 / 53.3 | 0.0 / 61.6 | 0.0 / 53.4 | 0.0 / 52.0 |
| grove-hud | — | 0.3 / 43.4 | 0.7 / 29.4 | 2.1 / 23.8 | 0.3 / 42.0 | 0.8 / 30.4 | 0.7 / 30.7 | 0.8 / 29.9 | 1.6 / 27.4 | 2.2 / 23.6 | 1.9 / 27.8 |
| copcar-envmap | — | 0.3 / 31.4 | 0.5 / 31.9 | 0.6 / 31.4 | 0.2 / 33.6 | 0.4 / 34.0 | 0.7 / 31.9 | 0.6 / 30.3 | 2.3 / 26.8 | 0.6 / 29.1 | 2.2 / 26.2 |
| casino-envmap | — | 0.0 / 66.0 | 0.3 / 49.6 | 0.3 / 50.0 | 0.1 / 55.3 | 0.3 / 50.4 | 0.3 / 50.1 | 0.1 / 52.3 | 0.8 / 44.8 | 0.2 / 51.1 | 0.8 / 43.8 |
| flamingo-envmap | — | 0.9 / 46.0 | 0.8 / 44.0 | 0.4 / 45.7 | 0.9 / 46.0 | 0.5 / 45.3 | 0.8 / 44.2 | 0.7 / 44.3 | 2.0 / 35.3 | 0.4 / 45.7 | 2.6 / 32.4 |
| restaurant-dual | — | 0.0 / 54.5 | 0.5 / 33.6 | 0.4 / 34.2 | 0.4 / 37.8 | 0.5 / 33.7 | 0.8 / 32.2 | 0.3 / 33.6 | 0.5 / 29.6 | 0.3 / 33.7 | 0.5 / 28.1 |
| fourdragons-env | — | 0.3 / 37.1 | 0.5 / 37.1 | 0.5 / 37.1 | 0.1 / 37.2 | 2.1 / 23.6 | 0.5 / 37.1 | 1.8 / 23.3 | 1.9 / 23.2 | 0.4 / 36.7 | 1.9 / 23.2 |
| underwater | — | 1.0 / 37.4 | 2.9 / 31.9 | 2.9 / 32.0 | 0.2 / 45.6 | 2.9 / 32.0 | 2.0 / 34.0 | 2.9 / 32.4 | 3.6 / 30.2 | 2.5 / 32.9 | 3.0 / 31.7 |
| grove-rain | — | 8.2 / 25.9 | 8.9 / 24.5 | 6.7 / 25.4 | 8.7 / 25.3 | 7.5 / 25.9 | 10.9 / 23.9 | 6.8 / 25.5 | 15.3 / 20.7 | 7.6 / 24.8 | 28.1 / 18.1 |
| fx-night | — | 2.3 / 27.3 | 2.9 / 25.1 | 3.0 / 25.0 | 2.3 / 27.2 | 2.9 / 25.3 | 2.9 / 25.3 | 2.4 / 26.9 | 2.8 / 25.7 | 2.3 / 27.1 | 2.8 / 25.9 |
| fx-infrared | — | 2.3 / 26.2 | 2.8 / 24.9 | 2.9 / 24.8 | 2.4 / 26.3 | 2.9 / 24.5 | 2.8 / 24.8 | 2.6 / 25.5 | 2.9 / 24.6 | 2.5 / 25.8 | 2.8 / 24.8 |
| fx-heathaze | — | 0.7 / 30.6 | 0.9 / 30.1 | 1.0 / 30.5 | 0.6 / 35.0 | 0.9 / 29.8 | 0.9 / 29.7 | 0.9 / 29.2 | 2.2 / 27.4 | 0.8 / 30.1 | 2.1 / 27.6 |
| fx-speed | — | 0.0 / 47.8 | 0.5 / 37.9 | 0.7 / 34.3 | 0.3 / 35.5 | 0.6 / 36.7 | 0.6 / 34.2 | 0.7 / 34.3 | 1.3 / 31.8 | 0.7 / 34.2 | 1.2 / 32.7 |
| fx-darkness | — | 0.1 / 44.1 | 0.4 / 38.3 | 0.4 / 38.3 | 0.1 / 44.6 | 0.3 / 41.0 | 0.4 / 38.4 | 0.3 / 39.2 | 0.7 / 36.7 | 0.3 / 38.1 | 0.7 / 37.1 |
| fx-grain | — | 2.5 / 26.2 | 2.8 / 25.2 | 2.9 / 25.1 | 2.5 / 26.1 | 2.7 / 25.5 | 2.7 / 25.2 | 2.6 / 25.5 | 3.2 / 24.3 | 2.8 / 25.2 | 3.1 / 24.8 |
| fx-water | — | 2.3 / 23.4 | 3.0 / 23.2 | 5.4 / 21.5 | 2.1 / 23.6 | 1.7 / 25.8 | 4.9 / 21.8 | 2.5 / 23.9 | 3.3 / 22.8 | 1.5 / 26.3 | 3.1 / 23.1 |
| fx-radiosity | — | 0.4 / 32.8 | 0.7 / 31.5 | 0.8 / 30.6 | 0.4 / 32.9 | 0.6 / 33.3 | 0.8 / 30.4 | 0.7 / 30.7 | 2.5 / 26.8 | 0.7 / 29.0 | 2.2 / 27.5 |
| fx-cctv | — | 0.1 / 37.7 | 0.4 / 33.0 | 0.4 / 33.1 | 0.1 / 37.7 | 0.4 / 32.9 | 0.4 / 34.0 | 0.5 / 33.2 | 0.9 / 30.0 | 0.4 / 33.6 | 1.0 / 31.0 |
| fx-fog | — | 1.2 / 30.4 | 1.6 / 31.3 | 1.7 / 30.5 | 1.4 / 32.5 | 0.9 / 33.7 | 1.5 / 31.1 | 1.3 / 32.3 | 2.5 / 27.5 | 1.2 / 29.8 | 2.0 / 28.6 |

- **The clang exe's D3D9 matches cl 13's D3D9**: 0.0-1.2 in every scene except the random ones below, at -O0 and -O2.
- **Every renderer matches D3D9 on llvmpipe/lavapipe**: 0.3-1.1 for the clang exe's GL and Vulkan and the port's
  GL ES 2 and Vulkan, in every scene. That covers lighting, fog, env maps, matfx's dual pass, the shadows and the post
  effects.
- **The radar is missing** in grove-hud from the -O0 clang exe's Vulkan and the port's Vulkan on lavapipe (2.1-2.2).
  The -O2 clang exe on lavapipe, RADV and GL ES 2 all draw it. It isn't the renderer: the intro mission flashes the
  radar, drawn on 8 frames of 16, and the shot lands on whichever frame the build's speed gives (a -O0 port had no
  radar on GL ES 2 either). The hook now stops the flashing (#4791), so these runs draw the radar.
- **The GPU runs were about 2 levels brighter** than the same build on llvmpipe, across the whole frame (1.3-3.4
  against D3D9), on GL ES 2 and Vulkan alike (#4792). That came from the hook, not the GPU. The colour filter's extra
  multiplier (`CPostEffects::Render`'s `extraMultiplierLocal`) follows the player's lighting at 0.0005 per time step.
  The intro leaves it at 0.27 and noon wants the cap, 0.35, which takes 3.2 s of game time. With the frame limiter off,
  the 200 settling frames were 2 s at the GPU's 110 fps and 6 s at llvmpipe's 30-35. So the GPU frames were taken with
  the multiplier at 1.06 instead of 1.00. With the colour filter off, or a shot taken 1.5 s later, the GPU and llvmpipe
  agreed to 0.2. The hook now also waits for 15 s of game time (the multiplier's whole range takes 14 s). After the
  fix, against win1's GTX 1050 frames (8x8 means / mean shift of the whole frame), on the GPU and on llvmpipe:

  | scene | GL ES 2 GPU | GL ES 2 llvmpipe | Vulkan GPU | Vulkan lavapipe |
  |---|---|---|---|---|
  | grove-noon (before the fix) | 2.07 / +1.5 | 1.36 / -0.2 | | |
  | grove-noon | 1.17 / 0.0 | 1.27 / 0.0 | 1.41 / +0.3 | 1.22 / 0.0 |
  | car-close | 0.99 / 0.0 | 0.84 / -0.1 | 0.91 / +0.1 | 0.92 / +0.2 |
  | grove-evening | 1.38 / +0.6 | 1.07 / 0.0 | | |
  | shadow-noon | 1.76 / +0.4 | 1.56 / -0.2 | | |

  **What remains** is smaller and depends on the scene. shadow-noon is +1.2 red on the GPU (+0.6 before the colour
  filter, which nearly doubles it) and grove-evening +0.5-0.7 in every channel. grove-noon and car-close have nothing.
  The difference picture is per-pixel noise on the textured ground with a slight lean, not a change of shade. GL ES 2
  and Vulkan on the GPU give the same frame to 0.02. It isn't the anisotropy (RWMBR's 2x off: no change), the DXT
  decoder (the port's CPU decoder on both drivers: still +1.0 red), or radeonsi's 16-bit `mediump` (`AMD_DEBUG=nofp16`:
  no change). Real D3D9 on the GTX 1050 sides with llvmpipe here.
- **Not renderer differences**: grove-rain (6.7-28: the rain streaks are random, and a lightning flash whitens a
  frame), underwater and fx-water (0.2-5.4: the ripple's phase), fx-night, infrared and grain (2.3-3.2: random grain)
  and fourdragons-env (0.1-2.1: the signs' lights blink). In each, the frames' channel means agree, and the difference
  pictures show displacement or noise, not a change of shade.
- **Before #4787** (the first run, built at b5e3b39e5), the clang exe's Vulkan skipped the draws of 8 flag sets that
  had no SPIR-V (`0200042a 02000430 02000431 0800042a 08000430 10000430 8200042b 8800042b`). The casino's and the
  Flamingo's facades, the restaurant's walls and the Four Dragons' room were missing (12-124). With #4787's table no
  scene has a miss, and all of them match.

Frame rates over the last 100 settling frames. They were taken in the sweep, with two or three runs at once on a shared
machine (24 threads, load 4-32, other agents' runs too), so they are relative only. The menu scene has none:

| scene | cl13-d3d9 | clang-d3d9 | clang-opengl | clang-vulkan | clang-o2-d3d9 | clang-o2-opengl | clang-o2-vulkan | linux-gles2 | linux-gles2-gpu | linux-vulkan | linux-vulkan-gpu |
|---|---|---|---|---|---|---|---|---|---|---|---|
| grove-noon | 39.92 | 44.13 | 36.43 | 26.56 | 41.00 | 35.09 | 32.04 | 33.10 | 105.37 | 22.17 | 118.34 |
| grove-evening | 39.46 | 34.92 | 36.10 | 30.08 | 43.59 | 35.83 | 31.42 | 28.42 | 108.70 | 22.14 | 103.73 |
| grove-night | 41.51 | 44.09 | 35.64 | 29.74 | 44.21 | 36.59 | 27.61 | 13.27 | 103.84 | 24.05 | 119.76 |
| grove-fog | 42.18 | 47.89 | 39.15 | 26.73 | 39.23 | 36.43 | 26.65 | 36.89 | 106.95 | 23.22 | 115.47 |
| car-close | 54.44 | 53.48 | 43.05 | 40.82 | 52.08 | 41.34 | 35.60 | 24.34 | 120.34 | 30.95 | 122.10 |
| skyline | 40.82 | 54.91 | 44.94 | 33.04 | 51.89 | 43.25 | 30.53 | 15.95 | 120.05 | 31.67 | 117.65 |
| shadow-morning | 10.55 | 36.54 | 31.29 | 23.45 | 29.67 | 28.38 | 18.93 | 21.85 | 112.99 | 25.91 | 110.86 |
| shadow-noon | 11.91 | 36.94 | 31.39 | 22.14 | 37.71 | 33.01 | 27.02 | 10.17 | 111.73 | 25.61 | 111.11 |
| shadow-evening | 13.61 | 32.45 | 30.47 | 24.84 | 36.54 | 31.73 | 26.75 | 16.31 | 110.38 | 25.89 | 112.49 |
| menu | - | - | - | - | - | - | - | - | - | - | - |
| grove-hud | 41.82 | 42.72 | 35.45 | 25.71 | 43.74 | 36.89 | 29.66 | 34.72 | 103.84 | 21.39 | 121.07 |
| copcar-envmap | 50.71 | 52.14 | 42.39 | 36.05 | 51.79 | 44.70 | 41.15 | 40.47 | 117.51 | 34.51 | 123.00 |
| casino-envmap | 73.21 | 66.71 | 52.74 | 59.45 | 72.89 | 53.94 | 58.89 | 53.42 | 129.53 | 57.97 | 128.87 |
| flamingo-envmap | 78.80 | 81.90 | 53.16 | 69.01 | 83.40 | 56.12 | 50.61 | 55.99 | 143.68 | 65.40 | 161.81 |
| restaurant-dual | 82.78 | 85.03 | 57.67 | 85.03 | 57.84 | 54.67 | 77.10 | 56.43 | 141.04 | 55.37 | 139.66 |
| fourdragons-env | 86.06 | 89.29 | 61.46 | 78.00 | 84.10 | 60.50 | 82.51 | 61.27 | 152.91 | 77.88 | 142.25 |
| underwater | 115.21 | 107.18 | 68.45 | 90.33 | 118.62 | 70.47 | 98.23 | 72.10 | 166.11 | 90.66 | 155.52 |
| grove-rain | 37.62 | 37.82 | 29.99 | 25.99 | 36.90 | 31.26 | 26.66 | 28.91 | 95.06 | 19.56 | 106.61 |
| fx-night | 40.95 | 41.68 | 35.44 | 27.34 | 42.41 | 36.85 | 30.31 | 30.64 | 101.63 | 22.01 | 106.84 |
| fx-infrared | 40.40 | 35.19 | 28.77 | 23.60 | 40.68 | 34.66 | 27.85 | 25.97 | 107.18 | 20.98 | 111.23 |
| fx-heathaze | 41.61 | 37.62 | 31.98 | 25.90 | 36.62 | 35.88 | 29.90 | 29.24 | 112.36 | 18.08 | 119.90 |
| fx-speed | 35.74 | 35.79 | 34.53 | 26.82 | 42.63 | 35.56 | 29.11 | 29.36 | 106.84 | 20.58 | 117.51 |
| fx-darkness | 41.00 | 44.76 | 36.56 | 30.08 | 42.66 | 37.68 | 31.58 | 33.56 | 109.65 | 21.68 | 114.42 |
| fx-grain | 38.90 | 42.44 | 35.79 | 29.74 | 42.88 | 36.42 | 30.37 | 33.83 | 108.34 | 23.35 | 110.38 |
| fx-water | 38.12 | 44.35 | 35.88 | 30.08 | 44.80 | 37.24 | 31.41 | 35.09 | 108.70 | 20.44 | 122.10 |
| fx-radiosity | 38.18 | 45.23 | 36.00 | 30.99 | 46.23 | 37.61 | 31.25 | 34.81 | 110.86 | 21.39 | 110.62 |
| fx-cctv | 37.11 | 42.11 | 33.81 | 25.93 | 40.52 | 36.00 | 28.11 | 32.39 | 113.64 | 18.12 | 112.49 |
| fx-fog | 31.24 | 34.70 | 25.45 | 23.63 | 37.89 | 32.09 | 27.27 | 29.61 | 110.86 | 19.30 | 113.38 |

A quiet pass afterwards (one run at a time, load 2-3), on two scenes:

| scene | cl13-d3d9 | clang-d3d9 | clang-opengl | clang-vulkan | clang-o2-d3d9 | clang-o2-opengl | clang-o2-vulkan | linux-gles2 | linux-gles2-gpu | linux-vulkan | linux-vulkan-gpu |
|---|---|---|---|---|---|---|---|---|---|---|---|
| grove-noon | 43.80 | 42.52 | 35.36 | 30.14 | 39.67 | 37.29 | 31.31 | 35.20 | 105.04 | 21.99 | 112.61 |
| casino-envmap | 74.79 | 70.92 | 52.41 | 59.95 | 71.74 | 53.02 | 57.90 | 53.42 | 133.69 | 59.07 | 127.55 |

In software every renderer is bound by the rasteriser. D3D9 (wined3d's GL on llvmpipe) is the fastest, RWMBR's GL
is 15-30% behind it, and Vulkan on lavapipe is 30-50% behind in the open city but level with GL indoors. -O0 and -O2
land within the run-to-run spread, as #4714 found. On the RX 5700 XT both of the port's renderers run at 105-134 fps
(800x600, the hook's frame limiter off), and neither is ahead of the other.

## Sanitizers

`-DGTASA_PORT_SANITIZE=ON` (off by default) builds everything the port compiles with AddressSanitizer and
UndefinedBehaviorSanitizer (`-fsanitize=address,undefined`), as a test build in a folder of its own. The nix shell's
clang has the i386 runtimes, so the default build takes it:

```sh
nix-shell nix/linux-port-shell.nix --run 'cmake -S port/linux -B build/linux-san -DGTASA_PORT_WINDOW=headless \
  -DGTASA_PORT_RENDERER=null -DGTASA_PORT_SANITIZE=ON -DCMAKE_BUILD_TYPE=RelWithDebInfo && cmake --build build/linux-san'
ASAN_OPTIONS=detect_leaks=0:halt_on_error=0:log_path=san UBSAN_OPTIONS=print_stacktrace=1:log_path=san \
  GTASA_PORT_PLAY=1 build/linux-san/gta_sa --data <the game's folder>
```

- A report doesn't end the run (`-fsanitize-recover=address`, `halt_on_error=0`), and UBSan reports each place once.
  `-fno-sanitize=return` is in the set: PC's `vorbisCloseCB` ends without a return (what the port's
  `-fno-strict-return` is for), and that check can't go on.
- Most reports are PC's own code doing what PC does: out-of-range enum values loaded from the data (`AssocGroupId`
  128-133), float-to-integer conversions out of range, misaligned reads of the sound banks and the script, reads past a
  few arrays. #4427 has the first run's list, sorted into those, the port's own bugs (fixed, #5331) and the system
  libraries' noise. PC's are left as they are.
- With the GL ES 2 and Vulkan backends, `ASAN_OPTIONS` needed `detect_odr_violation=0` while tools/prefix-backend.py
  renamed copies of the backends' objects (each carried AddressSanitizer's module constructor, so the game's globals
  were registered more than once). The backends are told apart in the source since 2026-12-08 (ide1); not measured
  again under AddressSanitizer since.
- The i386 build has 4 GB of address space, and AddressSanitizer's shadow memory and quarantine take a large part of
  it: the GL ES 2 and Vulkan builds on llvmpipe and lavapipe (whose LLVM compiles the shaders in the process) reach
  some 3 GB at once and can run out of memory after a few minutes. Most of that is llvmpipe's threads, one per CPU,
  each with an 8 MB stack and its own malloc arena: `LP_NUM_THREADS=4` keeps them few, and with it both sanitized
  builds ran 9 minutes of driving below 2.5 GB (`quarantine_size_mb=16` helps too). The headless null-renderer build
  stays near 1 GB. The x86-64 build (`-DGTASA_PORT_ARCH=x86_64`) has no such limit.
- Without sanitizers, the GL ES 2 and Vulkan builds grow by some 300-400 MB over the first 10-20 minutes of play and then
  level off (about 1.4 and 1.6 GB of address space). That isn't a leak: the backends' textures, buffers and pipelines
  stay bounded and every destroyed raster frees its texture; the growth is llvmpipe's and lavapipe's compiled shaders
  and the streaming's working set warming up (#4427, leakA's measurements).

### ThreadSanitizer

`-DGTASA_PORT_TSAN=ON` (off by default) builds everything the port compiles with ThreadSanitizer, as a 64-bit test
build in a folder of its own. It can't be combined with `GTASA_PORT_SANITIZE`, and ThreadSanitizer has no i386 runtime:

```sh
NIX_BUILD_SHELL=bash nix-shell nix/linux-port-shell.nix --arg x64 true --run 'cmake -S port/linux -B build/linux-tsan \
  -DGTASA_PORT_ARCH=x86_64 -DGTASA_PORT_WINDOW=headless -DGTASA_PORT_RENDERER=null -DGTASA_PORT_TSAN=ON \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo && cmake --build build/linux-tsan'
TSAN_OPTIONS="suppressions=port/linux/tests/tsan.supp halt_on_error=0 history_size=5 report_signal_unsafe=0 log_path=tsan" \
  GTASA_PORT_PLAY=1 build/linux-tsan/gta_sa --data <the game's folder>
```

- `port/linux/tests/tsan.supp` lists the races that were looked at and found harmless. Each entry says why: values
  polled across threads, where a stale read only delays (the stream thread's status getters, the audio clock's
  start-up); and OpenAL Soft's own synchronisation, which ThreadSanitizer can't see in an uninstrumented library.
  A race that can change behaviour is fixed, not listed there.
- With it, tsanA's runs (#4427: 68 missions with and without cutscenes, free roam with radio retunes, user tracks and
  save/load) left PC's unlocked audio hand-overs. The streaming channel's state and play time are read and written by
  the game's thread and the stream thread without a lock, and so is `g_numSoundChannelsUsed`, a count nothing reads.
  #4427's results comment sorts them.
- The x86-64 headless null-renderer build stayed below 320 MB resident in those runs, and kept to 30 fps in step with real
  time.
- tsanB's runs (#4427) added the ports' newer threads: Discord Rich Presence's worker (against a stand-in IPC socket),
  the crash report and the hang watchdog (`GTASA_PORT_CRASH_TEST`, SIGQUIT), the audio device watcher (a private
  PulseAudio's sinks removed and back), and the Vulkan renderer on RADV in a private headless KWin, with Frame Pacing's
  present waits, Smooth Gradients switched on and off, and SDL's virtual pad plugged in and out. The races found there
  were fixed (#5654, #5655, #5656). The file's later entries list what's left: libpulse's and D-Bus's internals, the
  smooth-fade thread's stop flag, the reports' snapshot of the game, and `GTASA_PORT_RATE`'s trace counters. A Vulkan
  run needs its window focused, as the game pauses without focus, so run one game per display at a time.

## <a id="windows"></a>Windows

`package/build.sh windows` makes the package for Windows (x86-64). It isn't the original project's Windows build
(`tools/windows.py`: MSVC, the original's renderers), but this port, compiled with clang and mingw-w64's headers and C
library: the same platform layer, stand-in `windows.h`, librw and PlayStation 2 picture as on Linux. `PLATFORM_LINUX` is
defined there too, `_WIN32` isn't (in the shared sources it means the original project's exes), and `PLATFORM_MINGW`
says where Windows differs. What differs is in `port/mingw/`:

- `posix.h`, included before everything else: the POSIX calls that mingw lacks, and other names for the layer's Win32
  calls, because SDL and the C library in the same program need Windows' own.
- Paths have forward slashes and are UTF-8 (the code page is in the program's manifest). The game's folders get short
  names, `/@0`, that `ResolvePath` turns back (`paths.cpp`), so a long path fits the game's buffers.
- A crash writes `crash-<date>-<time>.txt` with addresses in `gta_sa.exe`. There is no hang watchdog and no Discord.
- librw is in the program itself, not in a library next to it.
- No movies and no user tracks: both need FFmpeg.

## Modding: the symbols file

Each link of `gta_sa` writes `gta_sa.symbols.txt` next to it (a POST_BUILD step running `tools/linksymbols.py` on the
ELF, #4750): every FUNC and OBJECT symbol its symbol table defines, one `address name` line each (a readable name
after a tab when llvm-cxxfilt is there), under a line naming the build:

```
# gta_sa i386 ELF, base 0x0, PIE, sha256 0e413e95...
00178a60 _ZN5CGame10InitialiseEPKc	CGame::Initialise(char const*)
0064ea0c gfFireFrequencyVariations
```

The exe is a PIE, so the addresses are from base 0 and move by its load bias at run time: the main program's
`dl_iterate_phdr` entry (its first) has it in `dlpi_addr`. The i386 and x86-64 builds have files of their own, with the
same names (Itanium ones: the port's names are clang's, not the Windows exes'). A mod in a library given to the game
with `LD_PRELOAD`, checked in both builds (#4750; in the sandbox, it calls `CGeneral::LimitRadianAngle` and reads
`CRenderer::ms_lodDistScale` and `gfFireFrequencyVariations` before `main`):

```c
#define _GNU_SOURCE
#include <link.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int MainProgram(struct dl_phdr_info *info, size_t size, void *bias)
{
    *(unsigned long *)bias = info->dlpi_addr; /* the main program comes first */
    return 1;
}

/* a name's address in the running game, from its symbols file */
void *GameSymbol(const char *path, const char *want)
{
    char line[4096], name[2048];
    unsigned long address, base = 0, bias = 0;
    void *found = NULL;
    FILE *f = fopen(path, "r");
    dl_iterate_phdr(MainProgram, &bias);
    while (f && !found && fgets(line, sizeof line, f)) {
        char *at = strstr(line, ", base ");
        if (line[0] == '#') { if (at) base = strtoul(at + 7, NULL, 16); continue; }
        if (sscanf(line, "%lx %2047[^\t\n]", &address, name) == 2 && !strcmp(name, want))
            found = (void *)(bias + address - base);
    }
    if (f) fclose(f);
    return found;
}

__attribute__((constructor)) static void ModMain(void)
{
    float (*limitRadianAngle)(float) = GameSymbol("build/linux/gta_sa.symbols.txt", "_ZN8CGeneral16LimitRadianAngleEf");
    float *lodDistScale = GameSymbol("build/linux/gta_sa.symbols.txt", "_ZN9CRenderer15ms_lodDistScaleE");
    printf("%f %f\n", limitRadianAngle(7.0f), *lodDistScale);   /* 0.716815 1.200000 */
}
```

```sh
clang -m32 -shared -fPIC -o mod.so mod.c      # -m64 for build/linux64
LD_PRELOAD=$PWD/mod.so build/linux/gta_sa --data <the game's folder>
```

A failure to write the file fails the build with the reason. The macOS bundle has no step yet (Mach-O).

## x86-64

The macOS port (#4657) has to run 64-bit, so the Linux port builds for x86-64 too (#4659), as its testable first step.
Same sources, same switches (`PLATFORM_LINUX`, `GTA_PORT`), its own build folder and its own libraries:

```sh
nix-shell nix/linux-port-shell.nix --arg x64 true \
  --run 'cmake -S port/linux -B build/linux64 -DGTASA_PORT_ARCH=x86_64 && cmake --build build/linux64 -- -k'
# on Xvfb, as the i386 one: add --arg x64 true to the shell
nix-shell nix/linux-port-shell.nix --arg x64 true --arg withXvfb true \
  --run 'python3 port/linux/tools/xvfb-check.py build/linux64/gta_sa <the game's folder> --windowed'
```

`GTASA_PORT_ARCH` (`i386`, the default, or `x86_64`) picks `-m32` or `-m64`; the shell's `x64` argument takes the
approved packages (SDL2, Mesa/libglvnd, OpenAL Soft, libogg/libvorbis, FFmpeg) from nixpkgs' own x86-64 set in place of
`pkgsi686Linux`. Elsewhere it's the distribution's ordinary (non-`:i386`) `-dev` packages and no multilib.

What the 64-bit build stands on is #4421's: pointer-wide ids (`u_native`/`s_native`), the pools' slot sizes by pointer
width, saves and file formats read and written in PC's 32-bit layouts (with `static_assert`s on each saved structure),
no assembly. What #4659 added:

- **Win32's types as Win64's.** Linux is LP64 (`long` is 64-bit), Windows' 64-bit ABI LLP64. The stand-in `windows.h`
  spells `DWORD`, `LONG`, `ULONG` and `HRESULT` with `int` under `__LP64__`, so every structure the game shares with
  them keeps its size, and the `_PTR` types (`WPARAM`, `LPARAM`, `DWORD_PTR`, `SIZE_T` ...) are pointer-wide. Where the
  game wrote `long` for Windows' 32-bit `LONG` (`AEDataStream`'s COM reference count) `InterlockedIncrement` has a
  `long` overload. x86-64 has one calling convention: `__stdcall`, `__cdecl`, `__fastcall`, `WINAPI`, `CALLBACK` and
  DirectSound's `PASCAL` are empty there.
- **RWMBR's `u_native`** (`OSWrapper/arch64define.h`) chose its 64-bit type on `__aarch64__`; it chooses on pointer width
  now, so the render queue's alignment and the render-state values keep whole pointers on x86-64 too.
- **Pointer-to-int casts that clang refuses** (a cast to a smaller integer is an error in C++, a warning only under
  MSVC's extensions): the remaining class-B sites of #4421 that its journals listed as harmless (the flicker phases and
  random seeds from `this`, skidmark, water-cannon, light and sphere ids, `void *` callback data round trips, font
  alignment tests, cargen's index) take Android's forms (`(u_native)this`, `(uint32)(u_native)pData`); two were real:
  `CMemoryHeap::MoveMemory`'s alignment and `AEStaticChannel_PC`'s buffer arithmetic, which made pointers from a
  truncated 32-bit address. They are `u_native` now. `GetAnimFileIndex` in `VehicleModelInfo.h` has its port form
  under `GTA_PORT` (a cast added in a header moves the count-fragile functions). Each is the original's text to cl 13:
  the same bytes, counts and both exes.
- **The car env map plugin's stream data** (`renderer/pipes/CustomCarEnvMapPipeline.cpp`): the DFF's 24 bytes end
  before the texture pointer, which sits at offset 24 with 64-bit pointers, as on arm64; the read sets it to NULL first,
  as Android's does, or the first car crashed in `IsTextureUsingEnvMap2FX`. The write (#4668) keeps PC's 24 bytes too:
  the size callback says 24, and the pointer's low dword goes where PC's 32-bit pointer was (the game never writes a
  DFF; this is for tools). A material written by the x86-64 build has the same 24-byte chunks with the same floats as
  the i386 build's, all 136 of a police car's.
- **The platform layer**: `osw_linux.cpp` kept gta_sa.set's file id in an `int` (it's a `FILE *` since #4433) and
  declared two `long` functions as `HRESULT`.
- **A pad's stick held down on its own** (#4719): with any pad attached (a real one, or the tests' virtual pad), CJ ran
  off by himself the moment play started, the movies were skipped, and a teleported player didn't stay put. The
  stand-in `dinput.h` spelled `DIPROP_RANGE` as DirectInput does, `*(const GUID *)4`, and `dinput_port.cpp`'s
  `SetProperty` compared the reference's address with it. Binding a reference to address 4 is undefined, and clang
  on x86-64 and arm64 (not i386) compiled `&property != &DIPROP_RANGE` to `true`: `SetProperty` refused every
  range, the axes stayed at DirectInput's default 0 to 65535, and a centred stick read 32768, which `CapturePad`
  scales to 16.4 (more than full travel) on the left stick's both axes. The property ids are real `GUID` objects now
  (`PortDIPropRange` ...), compared by address as before. `guiddef.h`'s `GUID` was 24 bytes under LP64 (`Data1` a
  64-bit `unsigned long`); it is 16 as on Windows, with a `static_assert`.
- **UV animation's parametric frames** (#4719): the Four Dragons' neon signs (`sign_neondollar&star`, the lights'
  `ab_optilite`) stayed dark and still on x86-64. `RpUVAnimParamKeyFrameApply` (`plugin/uvanim/param.c`) and the
  SDK's `RpUVAnimParamKeyFrameToMatrixMacro` (used by `RpMaterialUVAnimApplyUpdate`) read the interpolated frame
  through `RpUVAnimKeyFrame`, whose data is at the interpolated frame's offset only with 4-byte pointers (8 and 8;
  12 and 16 with 8-byte ones), so each field came one float early (s0 read theta, the translation the skew). Under
  `GTA_PORT` they read `RpUVAnimInterpFrame`'s own data (the macro is given the address that puts its data there);
  the matching builds keep the original text.
- **The replay's camera packet** (#4421, sanB): `CPacketCamera` holds the camera's `CMatrix`, 0x50 bytes and
  8-aligned with 64-bit pointers, so its `m_vecPlayerCoors` sat at 0x58, past the packet's 0x58 bytes
  (`REPLAY_PACKET_CAMERA_SIZE`): the clock and weather packets recorded after it overwrote it. A replay's camera then
  looked at a point made of their bytes, and `TriggerPlayback` loaded the scene around it (`FindFirstFocusCoordinate`):
  1,100 m from the player in the run that found it, on the sanitizer build's UBSan misalignment report. Under
  `GTA_PORT` the packet keeps PC's 32-bit matrix (`CMatrixSerialize`, as the saves do), so it is PC's 0x58 bytes on
  every target, and `static_assert`s check every packet's size against the size the recording steps over.
- **The replay buffers' alignment** (#4427, repA): the packets are read and written in place in `CReplay::Buffers`
  through their classes (4-byte alignment), but the `uint8` array asked for none, and the i386 build's linker put it at
  an odd address: every packet access was misaligned (UBSan's `-fsanitize=alignment`: 416 sites in replay.cpp; x86
  forgives it). The declaration asks for 4 (`__declspec(align(4))`). Every packet's offsets are PC's on i386, x86-64 and
  aarch64, and a `replay.rep` written by any of the three plays back on the others position for position, frame by
  frame (repA's results on #4427).

Measured (2026-11-30, llvmpipe on Xvfb, in the bwrap sandbox): the x86-64 build compiles every unit with no
error; windowed, `GTASA_PORT_PLAY` plays both movies with their sound, loads and runs into the game (state 9: the
intro's cutscene draws) and exits 0 on the close; the headless build (`-DGTASA_PORT_WINDOW=headless`) runs 3,000 frames
into a new game and exits 0; the sound renders on OpenAL Soft's wave writer (the game's at -19 to -44 dB RMS a
second). **Saves cross:** a PC save (202,752 bytes, titled "Ryder", in CJ's house) loaded in each build, written back by each
through the game's own save (`C_PcSave::SaveSlot`), gives two files with the same size and the same 34 blocks at the
same offsets; the i386 build loads the x86-64 build's save and the x86-64 build loads the i386 one's, each with the money
and place as saved, and plays on (see the journal for the runs).

**Saves with mission state** (#4668): the "Ryder" save holds the story's pickups, radar blips, the mission
launcher's script locals and handles, garages and stored cars. Loaded and saved straight away by each build, the two
files differ only in uninitialised padding (the save name's tail, structure padding the game never clears: PC's own
save has junk there too) and timers, block by block: the scripts, pickups, radar, car generator and zone blocks are
identical, and the garages' differ only in padding. Each build then loaded the other's save and saved again; against the same build's
second generation from its own save, the only extra differences are the script threads' wake times (the game timer at
the save), and a run's repeat shows the same noise. A save made after the play test below (13 game hours on, after a
death) loads in every build. The headless x86-64 build used to hang on it now and then in
`CAudioEngine::InitialisePostLoading` (#4677): the bank loader's requests share one CD stream channel, and each one
polls the channel's status on its own, in slot order. So the loading tune's half could finish after the weapons bank
that replaced it in slot 5, and overwrite it. That is a race PC has too, not a 64-bit issue, and the save only made it
likelier. Under `GTA_FIXES` (a fix of PC's own bug, on in the ports by default), `readAudioStreams` reads the status once per pass and serves the requests oldest first
(24 of 24 loads, against 4 hangs in 14 before).

**A long play** (#4668), windowed on SDL's offscreen driver (no X server; llvmpipe), from the "Ryder" save, driven by
an uncommitted debug hook that teleports the player and spawns vehicles (the cheat's `VehicleCheat`, then the warp
into the driver's seat that `WARP_CHAR_INTO_CAR` uses): 9,300 frames through Grove Street (Infernus), Ganton (Rhino),
San Fierro (NRG-500), the Las Venturas strip (quad), the LV airport (Hunter, Hydra), Ammu-Nation's interior, Dillimore
(Monster: CJ died there and came back at the hospital, money -100), Mount Chiliad (BMX), Santa Maria beach (Squalo, in
the water), El Quebrados (Sanchez) and back to CJ's house interior, then a save; no crash. Missions and cutscenes past
the intro's still need a player.

A save made in the middle of the intro's mission (which the game's menus never offer) crashes in a script command
after the load (`SET_CAR_COORDINATES`), in either build and either direction alike, on a mission car the save doesn't
hold: not a 64-bit problem.

## arm64

The macOS port runs on Apple Silicon, so the Linux port cross-compiles for aarch64 too (#4660), as the check that no
x86-only code is left in a port build. Same sources and switches as x86-64, its own build folder:

```sh
nix-shell nix/linux-port-shell.nix --arg arm64 true --run 'cmake -S port/linux -B build/linux-arm64 \
  -DCMAKE_TOOLCHAIN_FILE=$PWD/port/linux/cmake/aarch64-linux-gnu.cmake && cmake --build build/linux-arm64 -- -k'
# headless, under qemu-user (a test tool), in the sandbox
cmake -S port/linux -B build/linux-arm64-headless -DCMAKE_TOOLCHAIN_FILE=... -DGTASA_PORT_WINDOW=headless
QEMU_SET_ENV=LD_LIBRARY_PATH=$GTASA_AARCH64_SYSROOT/lib GTASA_HEADLESS_FRAMES=3000 GTASA_PORT_PLAY=1 \
  bwrap --unshare-net --dev-bind / / --dev /dev --tmpfs /run/udev --tmpfs /tmp -- \
  qemu-aarch64 -L $GTASA_AARCH64_SYSROOT build/linux-arm64-headless/gta_sa --data <the game's folder>
```

- **The toolchain.** The shell's `arm64` argument gives the build machine's clang and lld, and a sysroot of nixpkgs'
  native aarch64-linux glibc and gcc runtime (a symlink tree with glibc's `libc.so` scripts rewritten to name their
  libraries from the sysroot's root, which lld needs); the approved packages are the aarch64-linux builds of the same
  ones, all from the binary cache (`pkgsCross.aarch64-multiplatform` would build some 380 derivations from source).
  `PKG_CONFIG_LIBDIR` lists only their folders. `cmake/aarch64-linux-gnu.cmake` sets `--target=aarch64-linux-gnu`,
  `--sysroot` (from `GTASA_AARCH64_SYSROOT`; without one, a distribution's own cross toolchain), lld, and the dynamic
  linker by name (nixpkgs' clang leaves it out). CMake finds ogg next to vorbisfile, as `vorbis.pc` names it only as
  a private requirement.
- **The render queue backends** (#4685's symbol prefixes) were renamed with `llvm-nm`/`llvm-objcopy` by
  `tools/prefix-backend.py` until 2026-12-08 (ide1; the source prefixes them now, `rq/RQBackendNames.h`), as the
  build machine's `nm` and `objcopy` take only x86 objects: the cross build failed there from #4685 until #4719. The
  sets were linked into one object with `-r` until #4764: LLVM 21.1's lld wrote some of that object's section symbols
  as undefined, and the executable's link failed on symbols with no name from #4749 on. The shell has the
  Vulkan loader, its headers and shaderc in their aarch64 builds too, so the Vulkan backend is linked beside GL ES 2's
  (#4719). CI builds it (`build (aarch64)`), without starting it.
- **`GTASA_PORT_ARCH=aarch64`:** no `-m32`/`-m64` and no `-msse2 -mfpmath=sse` (x86 options), and
  `-ffp-contract=off`, as clang fuses `a * b + c` into one `fmadd` on arm64 (one rounding where x86 has two). The
  compat header accepts `__aarch64__`, refuses a big-endian target (the game reads its files and saves in place), and
  empties the calling-convention keywords on everything but i386.
- **`char`:** `-fsigned-char` for every unit (x86's and cl's default, which RenderWare, the libraries and the port's
  code were written for; arm64's is unsigned), then `-funsigned-char` for the game's units as before (`/J`).

The audit (what is x86-only, and what each became):

| Risk | Where | Handled |
| --- | --- | --- |
| Inline asm | `osw.cpp`, RenderWare's D3D9 driver, `cpuext.c` (platform units, not in the port); `win32.cpp`'s thread start | the platform units aren't built; `win32.cpp`'s is under `__i386__` with a plain call otherwise |
| cpuid, rdtsc, MXCSR | `portcpu.h` | its non-x86 arm (zeros); only platform units call it |
| SSE intrinsics, `-msse2` | `CMakeLists.txt` | i386 only; none in the port's sources |
| Calling conventions | `gtasa_linux_compat.h`, `windows.h`, `dsound.h` | empty except on i386 |
| `char` signedness | every unit | `-fsigned-char`, then `-funsigned-char` for the game |
| Byte order | file and save readers | little-endian required (`#error`), as all three targets are |
| Unaligned access | file readers | arm64 Linux and macOS allow it for ordinary loads; the atomics (`Interlocked*`, the DirectSound stand-in's counts) are on aligned members |
| `va_list` | `p2define.c`, `BugstarInterface.cpp` | standard `va_start`/`va_arg`/`vsprintf` only, nothing that takes it for a pointer |
| `long double` | none | |
| Fused multiply-add | all float code | `-ffp-contract=off` |
| Float to `unsigned` | 124 sites (LLVM IR's `fptoui ... to i32/i64` over every port unit) | cl converts through `__ftol2`'s 64-bit integer, so a negative float wraps; arm64's `fcvtzu` makes it 0. Interior.cpp's and ProcObjects.cpp's seeds are negative for most of the map: `(uint32)(Int64)` under `GTA_PORT`. So are (#4670) the health added to the stats when health is over the maximum (the health pickup in pickups.cpp, eating in `CStats::IncrementStat`: PC's wrap raises max health at once) and `DRAW_CORONA`'s id west or south of -3000 (script3.cpp). The others are times, sizes and counters that aren't negative, and colours: fxInfo.cpp's come from effects.fxp's keys, all 0 to 255, and Lines.cpp's interpolate between colours |
| Float to an integer out of range | any | x86 gives 0x80000000 for a 32-bit integer and keeps the low bits of that for a narrower one, arm64 saturates (and NaN gives 0), and every clang (21-23, i386 and x86-64) vectorises some narrowing conversions with saturating packs (`cvttps2dq`, `packssdw`, `packuswb`). cl keeps the low bits of `__ftol2`'s 64-bit integer. Each conversion UBSan saw out of range with a finite value (#4427, ubG) goes through `dma.h`'s `ClFtol` under `GTA_PORT`, which gives PC's bits on every target: the decision makers' chances (500 and 1000 in a byte, saturated to 255 by the vectorised `CDecision::Set`), the compressed quaternions, translations and matrices, the health bytes, timecyc.dat's doubled alphas, cover and car generator headings, sound frequencies and play times, colours, the replay's packing and `TimeToLeaveLink` past 2^31. The NaN and infinity ones are left: they come only from positions that are already wrong (#5379), and narrower types get PC's 0 from x86 anyway |
| Flush to zero | RenderWare's D3D9 device sets MXCSR.FTZ | not in the port on any architecture: PC's own float code was x87, which FTZ doesn't touch. arm64's counterpart is FPCR.FZ, for a denormal path that is ever slow on Apple Silicon; nothing measured needs it |
| `%d` given a float | `Stats.cpp`'s weight in kilograms (`sprintf("%dkgs", inum1 * 0.4536f)`) | i386 passes the double on the stack and `%d` reads its low dword, which PC shows (a large or 0 number); x86-64 and arm64 pass it in a vector register and `%d` reads an unrelated integer register. Under `GTA_PORT` the low dword is passed as an int (#4670), so every target prints PC's number |
| Memory order | stream, fade and CD threads | data crosses under critical sections and events (pthread locks, full barriers); the flags polled with `Sleep` only stop a loop. The fade thread's requests (`AESmoothFadeThread.cpp`) cross with no lock: a request's fields, then its state, read in that order by the other thread, which x86 keeps and arm64 needn't. Release and acquire fences there (#4427, armA). The stream thread's new track crosses the same way (`AEStreamingChannel.cpp`): the decoder and the filled buffer, then `STREAM_STATUS_READY`, which the game's thread reads before `Play`. A release fence before each READY and an acquire fence in `Play` (#4427, armB) |
| `realloc` moving a block | `FxMemoryPool_c::Optimise` | PC's heap shrinks in place; glibc under qemu-user moved the 1 MB pool (macOS's malloc can too) and the blueprints dangled: the ports leave it, as Android's empty Optimise does |

Measured (2026-11-30): every unit compiles for aarch64 with no error and the game links, with SDL2, GL ES 2 (RWMBR),
OpenAL and FFmpeg; the headless build runs under qemu-aarch64 in the sandbox: 3,000 and 8,000 frames into a new game (state 9),
exit 0 both times. The windowed build (#4670) runs under qemu-aarch64 with no X server at all, on SDL's offscreen
video driver (EGL with aarch64 Mesa's llvmpipe, found through `__EGL_VENDOR_LIBRARY_FILENAMES`):

```sh
M=<aarch64 Mesa's store path>   # the one whose lib/libEGL_mesa.so.0 is aarch64
QEMU_SET_ENV=LD_LIBRARY_PATH=$GTASA_AARCH64_SYSROOT/lib:$M/lib,__EGL_VENDOR_LIBRARY_FILENAMES=$M/share/glvnd/egl_vendor.d/50_mesa.json,SDL_VIDEODRIVER=offscreen,GTASA_PORT_WINDOWED=1,GTASA_PORT_PLAY=1,ALSOFT_DRIVERS=null \
  bwrap --unshare-net --dev-bind / / --dev /dev --tmpfs /run/udev --tmpfs /tmp -- \
  qemu-aarch64 -L $GTASA_AARCH64_SYSROOT build/linux-arm64/gta_sa --data <the game's folder>
```

It reports OpenGL ES 3.2 on llvmpipe, plays Logo.mpg and GTAtitles.mpg through FFmpeg with their sound (complete at
15 s and 89 s), and loads, then crashes in state 8 in `CSprite2d::SetRenderState` under `CLoadingScreen::RenderSplash`
(a splash sprite's texture pointer is bad), which neither the x86-64 windowed build nor the headless arm64 build does:
#4670's follow-up. The same offscreen driver runs the x86-64 build with no display too.

The Vulkan backend runs there too (#4719), on aarch64 Mesa's lavapipe: add
`VK_DRIVER_FILES=$M/share/vulkan/icd.d/lvp_icd.aarch64.json` to `QEMU_SET_ENV` and set `GTASA_RENDERER=vulkan` (the
game's own variables can be set outside `QEMU_SET_ENV`, which splits at commas: qemu-user passes the environment on).
Measured (2026-12-01): `GTASA_PORT_RENDER_CHECK` makes the device, a 640x480 swapchain and its frame (`render check:
ok`); with `GTASA_PORT_PLAY` the game plays both movies, loads and reaches state 9, drawing the intro's cutscene in
Grove Street at 1.8 fps (lavapipe under qemu) for 15 minutes with no crash.

## CI

`.github/workflows/linux-port.yml` (#4708): on pull requests that touch `port/**`, `src/**`, `thirdparty/**`,
`nix/linux-port-shell.nix` or the workflow, and by hand (`workflow_dispatch`), on `ubuntu-24.04`. It's separate from
`verify.yml`, whose `gates` stays the one required check. No secrets, no game files and no SDK: RenderWare's
headers are `src/RenderWare/include`'s, and the DirectX names the game's units use are the port's stand-ins
(`port/linux/include`).

- `build (i386)` and `build (x86-64)`: the nix shell (`--arg x64 true` for x86-64), configured with each layer forced
  (`-DGTASA_PORT_WINDOW=sdl2 -DGTASA_PORT_RENDERER=gles2 -DGTASA_PORT_AUDIO=openal -DGTASA_PORT_USERTRACKS=ffmpeg
  -DGTASA_PORT_MOVIES=ffmpeg`), so a library that goes missing fails the configure rather than falling back to a null
  layer, and `-DGTASA_PORT_VULKAN=on` (the Vulkan backend, #4687); `build (i386 headless)`: `-DGTASA_PORT_WINDOW=headless`; `build (i386, Ubuntu's packages)`: a clean
  `ubuntu:24.04` container with the [Dependencies](#dependencies) Debian/Ubuntu line, `CC=clang CXX=clang++` and
  `PKG_CONFIG_LIBDIR=/usr/lib/i386-linux-gnu/pkgconfig:/usr/share/pkgconfig`, the way the README gives for a
  distribution; `build (x86-64, Ubuntu's packages)` (#4719): the same line's ordinary amd64 packages (no `:i386`, no
  multilib, no `PKG_CONFIG_LIBDIR`) and `-DGTASA_PORT_ARCH=x86_64`. Both Ubuntu builds have the Vulkan backend
  (`libvulkan-dev mesa-vulkan-drivers`, `:i386` for i386; no shaderc since #5663). A container, because the runner image's own amd64 `-dev` packages keep the i386 ones from installing
  (`libglib2.0-dev:i386` needs an i386 `libglib2.0-dev-bin`, which isn't Multi-Arch: same). The line lacked
  `libswscale-dev:i386`, which the movies need (found by this job, added).
- Each checks the executable's machine (`readelf`) and prints its libraries (`ldd`), then a **start with no game
  files**: `port/linux/tools/start-check.sh` runs it in a scratch `HOME` with an empty environment, five ways (no data
  folder, `--data` empty, `--data=` missing, `$GTASA_DATA` empty, `$XDG_DATA_HOME` set): each must exit with status 1
  and the data-folder message within 60 s, and the user folder (`~/.local/share/gtasa-pc`, `$XDG_DATA_HOME/gtasa-pc`)
  must have been made.
- The SDL2 builds then run the **render check**, `port/linux/tools/render-check.sh`: `$GTASA_PORT_RENDER_CHECK` makes
  the game's window and its GL ES 2.0 context as the renderer does, prints GL's vendor, renderer and version, clears
  and shows one frame, and exits 0 if GL reported no error (the same check as the macOS port's, #4679). It runs on
  SDL's offscreen video driver, so EGL with no X server, and must report Mesa's llvmpipe. Nix's Mesa isn't where
  libglvnd looks outside NixOS (`/run/opengl-driver`), so EGL is given its vendor file
  (`__EGL_VENDOR_LIBRARY_FILENAMES`, from the shell's `$buildInputs`); Ubuntu's is found as it is. The nix builds
  run it again with `GTASA_RENDERER=vulkan` (#4718): the window's Vulkan instance, the device the backend would take,
  a swapchain on the offscreen driver's headless surface and one cleared, presented frame, on the nix shell's lavapipe
  (its `VK_DRIVER_FILES`, given in `GTASA_START_ENV`; lavapipe's device is named llvmpipe too). The Ubuntu builds run
  it on Ubuntu's lavapipe (`/usr/share/vulkan/icd.d/lvp_icd.json`: Ubuntu's ICD files name no architecture) and on an
  Xvfb with SDL's X11 driver, since Ubuntu 24.04's SDL 2.30 has no Vulkan on its offscreen driver (2.32 has). After each check it
  runs `gta_sa --diagnose` in the same environment, which must end in its summary with status 0 (#4745).
- Each job uploads `gta_sa` as an artifact, kept 7 days.

Locally (with `bwrap` per the sandbox rule; neither needs a display):

```sh
ctest --test-dir build/linux --output-on-failure    # the Win32 shim's handle test (#4758), the skin reinstance test (#4848)
bash port/linux/tools/start-check.sh build/linux/gta_sa
GTASA_START_ENV=__EGL_VENDOR_LIBRARY_FILENAMES=<Mesa>/share/glvnd/egl_vendor.d/50_mesa.json \
  bash port/linux/tools/render-check.sh build/linux/gta_sa
GTASA_START_ENV="GTASA_RENDERER=vulkan VK_DRIVER_FILES=$VK_DRIVER_FILES" bash port/linux/tools/render-check.sh build/linux/gta_sa
```

## Inventory

`port/linux/tools/inventory.py` counts Windows-only names in the code of `src/Game` and `src/RenderWare` (933 files,
comments ignored). 134 files have at least one; that excludes the 400 or so whose only hit is `#pragma once`, which
gcc and clang take.

| category | files | occurrences | where |
|---|---|---|---|
| `<windows.h>` and friends included | 27 | 30 | audio headers, controllerconfig.h, GenericGameStorage.h, 9 units for GUID placement |
| Win32 window and messages | 20 | 268 | win/osw.cpp (220), d3d9device.c (23), Frontend_PC.cpp |
| registry | 1 | 25 | win/osw.cpp |
| Win32 files and paths | 7 | 70 | AEDataStream, AEPCTrackLoader, AEUserRadioTrackManager, eecdstream_osw, osw.cpp |
| threads and sync | 10 | 40 | AEStreamThread, AESmoothFadeThread, eecdstream_osw, MemoryMgr |
| timers | 10 | 18 | Timer.cpp, AEAudioUtility, loadingscreen, savegame_overlay |
| DirectInput | 7 | 56 | win/osw.cpp (47), Pad.cpp, ControllerConfig.cpp |
| DirectSound and EAX | 12 | 104 | Audio/ (101) |
| movies (DirectShow, QuickTime, WMF) | 5 | 49 | osw.cpp (DirectShow movies), AudioFileQT and AEWMADecoder (user tracks) |
| Direct3D 9 and RenderWare's D3D9 API | 55 | 6,230 | RW driver/d3d9 (3,019), matfx D3D9 (1,458), RwStuff (806), Pipes/MBR (506), skin2 D3D9 (267) |
| `__asm` | 6 | 43 | RW cpuext.c, ssematml.c, skin2's ssematbl/x86matbl, d3d9device.c, osw.cpp: none left under `GTA_PORT` (#4472) |
| SEH (`__try`) | 0 | 0 | |
| MSVC-isms (`__declspec`, `__int64`, CRT `_` names, pragmas) | 40 | 129 | spread out; the compat header covers them |
| SecuROM/HASP | 1 | 1 | Main.cpp. HASP4's 77 functions are in asm/ (one file since #4820) and the SecuROM pass is post-link: neither is in the port |
| other Win32 (COM, GDI, system info) | 23 | 332 | osw.cpp, RW d3d9, Audio |

Also outside the compiled C:

- RenderWare's `driver/common/*.asm`: `baprocfp`, `x86matml` and `x86matvc`. A `GTA_PORT` build needs none of them
  (#4472): d3d9device.c takes RenderWare's own C multiplies and the MXCSR intrinsics instead.
- `win/gta_sa.rc`, the resources.

### The platform units, by area

These are the 43 units left in `platform-units.cmake` (54 in the skeleton; phase 1 took out the ten in [What phase 1
changed in src/](#what-phase-1-changed-in-src), phase 2 StencilShadows.cpp).

| area | units | replaced by |
|---|---|---|
| window, messages, registry, video modes, DirectInput devices, DirectShow movies | win/osw.cpp | `platform/` on SDL2 (see the phases) |
| CD streaming (overlapped Win32 reads) | IOP/cdstream/eecdstream_osw.cpp | a pthread reader on the Win32 subset's files |
| audio device (DirectSound, EAX) | AEAudioHardwarePC, AEAudioChannel, AEStaticChannel_PC, AEStreamingChannel, AESmoothFadeThread | Android's OpenAL layer (`OALManagement`) with PC's rates and mixing |
| user tracks | AEWMADecoder, AudioFileQT (AEUserRadioTrackManager only without FFmpeg) | `audio/usertracks_ffmpeg.cpp`'s decoders on FFmpeg, PC's player and scan as they are ([User tracks](#user-tracks)) |
| Direct3D 9 in the game | Pipes/MBR (4), RwStuff d3d9raster.c, d3d9texdic.c, TexturePool.cpp | PC's pipelines rewritten on Android's GL emulation, PC logic kept |
| RenderWare's D3D9 driver | driver/d3d9 (14), plugin matfx/skin2/anisot D3D9 (8), world/pipe/p2/mbr/native.c | Android's RWMBR GL driver |
| x86 asm | driver/common/cpuext.c, ssematml.c | intrinsics under `GTA_PORT` (#4472); cpuext.c's `_rwCPUGetOSName` is Win32's |

## Android's counterparts

All paths below are in `../gtasa-android/src`.

### Renderer

War Drum's mobile RenderWare (RWMBR) lives in `RWMBR/SDK`:

- **`driver/mbr`**: the device and raster driver. Its main files are `baintogl` (1,004 lines), `barstate` (832),
  `baconvgl` (778), `basprigl` (530), `texcreate` (623), `bawines2` (video modes) and `bantexgl`.
  `texcreate.cpp`'s `_rwOpenGLNativeTextureReadD3D9` reads **PC D3D9 native textures**. That's the piece that lets
  PC's .txd/.img load without the mobile texture database. DXT needs `RQC_DXT`.
- **`rq/`**: the render queue, about 1.3k lines.
- **`rq/es2`**: the GLES2 backend, about 2.9k lines. `RQES2.h` is the only file that includes `<GLES2/gl2.h>`,
  `gl2ext.h` and `<EGL/egl.h>`. It holds the shader builder, textures, buffers and state.
- **`gl2toes2/`**: the fixed-function emulation (`emu_*`), about 4.7k lines. It covers lighting, matrices, the
  alternate render target, environment maps and skinning.

The game's pipelines in `Code/Pipes` (CustomBuilding, CustomBuildingDN, CustomCarEnvMap, plants, grass, CarFX)
instance through `emu_Arrays*` where PC uses D3D9 vertex buffers. `Code/RwStuff/TexturePool.cpp` is an empty stub, and
there's no counterpart of `d3d9raster.c` or `d3d9texdic.c`: `driver/mbr` and `src/texdb` replace them.

What it depends on:

- the `OS_*` layer (`OSWrapper/OS_BASE`, `OS_AND`) for the screen size, chip, swap, threads, mutexes and files;
- NvEvent's EGL (`OSWrapper/OS_AND/BUILD/jnilibs/nv_event`).

Android's own Linux port (`../gtasa-android/port/linux`) shows that the OS and EGL layer can be replaced by SDL2,
which gives a GLES 2.0 context with 24-bit depth and 8-bit stencil, with the rest unchanged.

### Audio

Android's audio is OpenAL. `Code/Audio/OALManagement.cpp/.h` has `OALBase`, `OALBuffer` and `OALSource`, with a trash
list under `OS_Mutex`.

- `AEAudioHardwarePC.cpp`, `AEAudioChannel`, `AEStaticChannel_PC` and `AEStreamingChannel` are PC's classes, ported to
  OpenAL sources. The Linux port keeps PC's own and puts OpenAL under their DirectSound calls instead
  ([Audio](#audio-portlinuxaudio)).
- `AEDataStream` uses `OS_File*`, keeping the encryption flag.
- `AEStreamThread` and `AESmoothFadeThread` use `OS_Thread`.
- What it needs: OpenAL Soft (vendored there as 1.15.1, `OSWrapper/OAL/Soft`) and mpg123, which Android uses for its
  MP3 data.
- Android dropped EAX, Vorbis, user tracks (`AEUserRadioTrackManager` and `AEWMADecoder` are empty stubs, there's no
  `AudioFileQT`) and PC's raw banks: its `AEPCBankLoader`/`AEPCTrackLoader` are replaced by MP3 loaders.

## What not to take from Android

This is every place found where Android's render, audio or UI behaviour differs from PC's. The port keeps PC's: each
item says what's PC's truth. "Exclude" means don't port it; "PC values" means port the mechanism with PC's numbers;
"glue" means something the port has to provide instead. Line numbers are Android's
(`../gtasa-android/src/Code/...` unless they say otherwise).

**Shaders** (`RWMBR/SDK/rq/es2/RQES2ShaderBuilder.cpp`; PC's truth is D3D9's fixed function plus PC's pipelines)

1. **2D "gamma" boost**, `fcolor += fcolor*0.5` (:137). It's switched on around the HUD, fonts and messages (`Main.cpp`
   820/857/1009, `hud.cpp` 1464-1508). Exclude: `emu_GammaSet` does nothing. Done (#4453): `emu_GammaSet` is empty and
   the shader has no such line.
2. **Lit vertex colour ×1.5 and `CAMERANORMALS` ambient ×1.5** (:361, :389). PC values (×1), checked against D3D9's
   lighting. Done (#4602): D3D9's lighting.
3. **Mobile specular**, `pow(...,10/9)*EnvMapCoefficient*2`, and skin specular ×0.125 (:401-417). Exclude, or match
   PC's car specular (`CustomCarEnvMapPipeline.cpp`). Done (#4602): excluded.
4. **Backlight** (:195, :371, from `EmuLighting.cpp:278` when the effects setting is 3). Exclude. Done (#4602): excluded.
5. **Fixed alpha-test discards** 0.2/0.5/0.8 (:141-168). Glue: use `rwRENDERSTATEALPHATESTFUNCTIONREF`, as PC does. Done (#4580).
6. **Mip LOD bias** −0.5/−1.5 (:86-91). Exclude: PC's bias is 0. Done (#4453): `texture2D` with no bias, and no
   enhanced detail (`emu_TexturingSetEnhancedDetail` is empty).
7. **Fog clamped to 0.90** (:318), and distance fog off at Visuals 0 (`Core/Renderer.cpp:91`). PC's fog. Done (#4602): D3D9's linear fog over the depth.
8. **Detail textures** from the texture database (`driver/mbr/barstate.cpp:169`) and the **water detail shader**
   (`SHADERFLAG_WATER`, `emu_SetWater`, `Vehicles/WaterLevel.cpp` 1042/1191). Exclude: PC's `CWaterLevel` rendering.
   Done (#4453): `emu_SetWater` and `emu_TextureSetDetailTexture` set nothing, and the shaders have neither branch.
9. **Mali, Tegra and low-memory branches** (`RQES2Misc.cpp` 25-76). Glue: desktop caps forced. Done (#4453): 24-bit
   depth, packed depth-stencil and RGBA8 render targets always (GL ES 3.0's core), none of the Adreno 320, Mali,
   slow-GPU, low-memory or Qualcomm branches; the texture compression extensions are still read.

**Post effects and colour**

10. **`CPostEffects::MobileRender`** (`Main.cpp:788`, `PostEffects.cpp:852`). It replaces PC's colour filter,
    radiosity, heat haze, grain, SpeedFX and darkness filter with grading from the mobile-only `colorcycle.dat`
    (`Init_overlay.cpp` 1676-1701, ×0.67). It also adds a pause desaturate and blur, and a brightness slider. Exclude;
    PC's `CPostEffects::Render` (`src/Game/Core/Main.cpp:674`, `PostEffects.cpp`'s `ColourFilter`, `Radiosity`,
    `HeatHazeFX`, `Grain`). Glue: the GL driver has to give PC's camera-texture raster (a copy of the back buffer),
    as D3D9's does. Done (#4645, #4453): PC's `CPostEffects::Render` runs as it is, on the GPU copy into the front
    buffer, an X8R8G8B8 camera texture as on D3D9 ([The renderer](#the-renderer-portlinuxrenderer)).
11. **Brightness slider on the timecycle's ambient** (`TimeCycle.cpp:675`). Exclude: PC's gamma/brightness
    preference.
12. **Resolution scaling** of the render target, `640+(max−640)*res/100` (`Main.cpp` 879-896). Exclude: native size.

**Reflections and shadows**

13. **Car sphere-map reflections**. `CMirrors::MIRTYPE_SPHEREMAP` renders the scene into `reflBuffer`
    (`specialfx.cpp` 2457-2635) and `SetReflMap` uses it (`CustomBuildingDNPipeline.cpp:721`), behind
    `MS_CarReflections` (`CustomCarEnvMapPipeline.cpp` 288/367/411, `Main.cpp:689`). There's also a fake reflection
    on spec-only materials (:365). Exclude: PC's env-map texture only.
14. **The shadow render target** (`emu_BindShadowRenderTarget`, `Main.cpp` 698-707). Its distances are 256/512/32
    where PC's are 144/288/18 (`Shadows.cpp` 322-378, 601, 665, 801, 1837), and peds have their own realtime-shadow
    rules (`Ped.cpp` 3548-3589, `RealTimeShadow.cpp` 815-1106). PC's code (`Shadows.cpp`, `RealTimeShadow.cpp`).
15. **Sun reflection only at Visuals 3** (`Main.cpp:726`). PC's.

**Quality and LOD gates** (`MS_Visuals`, `MS_DrawDistance`, `MS_Traffic`): all excluded, PC's values kept

16. `FadeDistMult` 0/0.25/0.5/0.6 (`Core/Renderer.cpp` 196-232).
17. `SetLodDistanceScale(DrawDistance*0.875/100+0.875)` (`MobileMenuImpl.cpp:327`). PC's draw-distance preference.
18. `m_fFarClip` capped at 450/625/700/800 (`TimeCycle.cpp` 249-273).
19. Birds, skidmarks and glass gated (`Main.cpp` 745-755).
20. Particle rate ×0.5/0.75 (`fxEmitter.cpp:1065`).
21. Rain streaks halved (`weather.cpp` 597/847).
22. Moving fog at 25, or ×3/4 (`clouds.cpp:1259`).
23. `fluff.cpp:177`.
24. Traffic-light coronas (`trafficlights.cpp:254`).
25. Ped fade distance ×0.75 (`VisibilityPlugins.cpp:70`).
26. Peds 17/25 (`Population.cpp:786`). PC's is 25 (`src/Game/Peds/Population.cpp:115`).
27. Traffic density mode (`Game.cpp:694`, `EventHandler.cpp:4360`).
28. The second population update (`Game.cpp:668`).
29. Streaming limits for low specs, 15 MB and 16 vehicles (`FileLoader_overlay.cpp:2515`). PC's are 50 MB and 22, with
    gta.ini's override (`src/Game/Core/FileLoader_overlay.cpp:2764`, `Init_overlay.cpp:2146`).
30. Frame limiter at 30, or 20 (`win/GameState.cpp:192`). PC's `maxFPS` 30 (`src/Game/skeleton/skeleton.cpp:248`).
31. `MobileSettings` as a whole, with its per-chip defaults (`MobileSettings.cpp` 99-205). Exclude. Glue: where a
    ported file still asks it, answer with PC's preferences.

**HUD, UI and aspect**

32. **Aspect ratio** = screen width/height (`Renderer/Draw.cpp:31`), with no widescreen branch in the camera's FOV.
    PC's fixed 4:3, 5:4 or 16:9 from `m_PrefsUseWideScreen` (`src/Game/Renderer/Draw.cpp` 29-45, `Camera.cpp`
    2273/4532).
33. **The HUD's widgets.** The player info, wanted level, weapon icon and ammo, and health/armour/breath moved to
    `WidgetPlayerInfo.cpp`/`AdjustableHUD.cpp`. The radar's alpha and position come from
    `CTouchInterface::GetWidget(WIDGET_RADAR)` (`Radar.cpp`). Exclude every `Widget*`, `TouchInterface`,
    `AdjustableHUD`, `HoldEffect`, `TapEffect` and `Telemetry`. PC's `hud.cpp` and `Radar.cpp`.
34. **Button icons in text** via `CTouchInterface::DrawHelpIcon` (`font.cpp:744`). PC's `font.cpp`.
35. **The mobile menu** (`MobileMenu.cpp`, `MobileMenuImpl`, `MobileMenuMap`, `gMobileMenu.Update/Render`). Exclude:
    PC's `Frontend*.cpp` and `MenuSystem.cpp`.
36. **Cloud saves, billing, rate-the-app, `OS_ServiceOpenLink`**. Exclude.

**Input and camera**

37. **The `CHID*` classes, `TouchInterface`, and `Pad.cpp`'s `MobileSettings` branches** (steering type,
    accelerometer, analog tweak, auto-climb; `Pad.cpp` 638-2725).
38. **Camera sensitivities** from `MS_MouseSensitivity`/`JoypadLook`, the camera-height option, and lock-on and
    tap-to-target (`Camera.cpp` 1593-1730, 2916-2993, 3220, 3785). PC's `Pad.cpp`, `ControllerConfig.cpp` and
    `Camera.cpp`, with SDL2 feeding PC's mouse, keyboard and joypad state.
39. Android's Linux port keeps the HID layer and patches `hud.cpp`/`HIDKeyboard.cpp`: **not this port's approach**.

**Audio**

40. **22050 Hz context** (`AEAudioHardwarePC.cpp:116`). PC's 48000 Hz primary buffer and 44100 Hz channels
    (`src/Game/Audio/AEAudioHardwarePC.cpp` 780/810). Done (#4454): a 48000 Hz device, the banks' own rates.
41. **Listener gain 0.5** and `AL_NONE` distance model. PC's level (1.0), checked for loudness against the Windows
    build. The gain is 1 (#4454); the levels and panning are measured on Linux ([Audio](#audio-portlinuxaudio),
    #4631), the comparison with Windows' DirectSound is #4651.
42. **25 channels.** PC's: the hardware's channels − 7, or 48 software ones. Done (#4454): 48 software ones.
43. **MP3 banks and tracks** (`AEMP3BankLoader`, `AEMP3TrackLoader`, `AEMP3Decoder`). Exclude: PC's
    `AEPCBankLoader`, `AEPCTrackLoader` and `AEVorbisDecoder` on PC's data. Done (#4454): PC's loaders and channels as
    they are, on OpenAL callback buffers.
44. **No EAX.** Glue: OpenAL Soft's EFX reverb set to what `InitialiseEAX` asks (`src/Game/Audio/AEAudioHardwarePC.cpp:65`),
    or a documented loss (#4455). Done (#4455): PC's EAX 4.0 properties on an EFX EAX reverb and the sources' sends.
45. **HRTF and OpenSL pause.** Exclude.
46. **`MS_Autotune`, `MS_SFXVolume`, `MS_MusicVolume`.** PC's frontend preferences.
47. **User tracks** are Windows-only on PC (WMA, QuickTime). Glue: a portable decoder if they're wanted. Done (#4460):
    PC's player on FFmpeg's decoders ([User tracks](#user-tracks)).

**What to take from Android:**

- `RWMBR/SDK/driver/mbr` (with the D3D9 texture reader), `rq`, `rq/es2` (with the shader edits above) and `gl2toes2`;
- `OALManagement`;
- the `OS_*` thread and mutex pattern.

## Dependencies

Each of these needed the user's OK before it was fetched or vendored; the approved ones (below) come from the nix
shell's binary cache, none of them in the tree.

| dependency | for | Android uses it? | licence | i386 packages |
|---|---|---|---|---|
| gcc or clang with multilib (32-bit glibc headers and libs) | the build | the NDK's clang | GPL / Apache-2.0 | Debian/Ubuntu `gcc-multilib g++-multilib`; Fedora `glibc-devel.i686 libstdc++-devel.i686`; Arch `lib32-glibc lib32-gcc-libs` (multilib); Nix `pkgsi686Linux` |
| SDL2 (or sdl2-compat over SDL3) | window, GL context, keyboard, mouse, joypads | its Linux port, not libGTASA | zlib | `libsdl2-dev:i386`; Fedora `SDL2-devel.i686` (sdl2-compat since F42); Arch `lib32-sdl2-compat`; Nix `pkgsi686Linux.SDL2` |
| OpenGL ES 2.0 through EGL: Mesa, or NVIDIA's 32-bit driver, through libglvnd | the renderer (RWMBR's `rq/es2` as it is) | no (vendored GLAD; driver loaded at runtime) | MIT (Mesa, libglvnd); GLAD/Khronos licenses in thirdparty/glad | `libgles2:i386 libegl1:i386` plus the 32-bit drivers (`libgl1-mesa-dri:i386`); Fedora `mesa-libGLES-devel.i686 mesa-libEGL-devel.i686`; Arch `lib32-mesa lib32-libglvnd` |
| (later, optional) desktop OpenGL 2.1/3.x | where GLES on desktop is missing | no | — | `libgl-dev:i386` |
| OpenAL Soft | audio | yes (1.15.1, vendored) | LGPL-2.1+ | `libopenal-dev:i386`; Fedora `openal-soft-devel.i686`; Arch `lib32-openal`; Nix `pkgsi686Linux.openal` |
| libogg + libvorbis (vorbisfile) | PC's streams (AEVorbisDecoder, the stream thread) | no (Android uses MP3) | BSD-3-Clause | `libvorbis-dev:i386 libogg-dev:i386`; Fedora `libvorbis-devel.i686`; Arch `lib32-libvorbis`; Nix `pkgsi686Linux.libvorbis` |
| a movie decoder for MPEG-1 (`movies/Logo.mpg`, `GTAtitles.mpg`): pl_mpeg (one header), or FFmpeg's libavcodec/libavformat | osw.cpp's DirectShow movies | no (`AND_PlayMovie`; its Linux port stubs it) | pl_mpeg MIT, vendored; FFmpeg LGPL-2.1+ | pl_mpeg: none needed; FFmpeg `libavcodec-dev:i386` (Debian), `lib32-ffmpeg` (Arch) |
| (optional) mpg123 or dr_mp3 | MP3 user tracks, in place of QuickTime | yes (mpg123 1.13.3) | LGPL-2.1 / public domain | `libmpg123-dev:i386`, `lib32-mpg123` |
| zlib, libpng, libjpeg | already in the tree from their original releases (#2745) | yes | zlib / libpng / IJG | none (built from `thirdparty/`) |
| RenderWare 3.6's public headers | rwcore.h, rpworld.h ... | its own RWMBR headers | sa_modern's own (`src/RenderWare/include`, since 2026-12-07; the SDK's before) | none: in the tree |
| CMake ≥ 3.16, Python 3 | the build and its reports | — | BSD-3 / PSF | everywhere |
| Vulkan loader and Vulkan-Headers; shaderc (glslang) only for `tools/vkspirv.py`'s table and, loaded at run time, for a shader the table lacks (#5663); Mesa's lavapipe for tests | the Vulkan renderer (`GTASA_PORT_VULKAN`, #4687) | no | Apache-2.0 / MIT | `libvulkan-dev:i386 libshaderc-dev:i386` + `mesa-vulkan-drivers:i386`; Arch `lib32-vulkan-icd-loader vulkan-headers shaderc lib32-vulkan-swrast`; Nix `pkgsi686Linux.vulkan-loader vulkan-headers shaderc` (the user's OK, 2026-12-01, #4683; not the validation layers) |
| (testing only) Xvfb, xdotool, xwininfo, xprop | `port/linux/tools/xvfb-check.py`: the SDL2 build on a virtual display | — | MIT | `xvfb xdotool x11-utils`; Nix: the shell's `--arg withXvfb true` |

The user approved SDL2, GLES2/EGL (Mesa, libglvnd), OpenAL Soft, libogg/libvorbis and FFmpeg as **system packages**
(2026-11-30), none copied into the tree. What to install for the build and phases 1-5, by distribution:

```sh
# NixOS (or any nix): nothing to install; the shell fetches them
nix-shell nix/linux-port-shell.nix
# Debian / Ubuntu
sudo dpkg --add-architecture i386 && sudo apt update
sudo apt install gcc-multilib g++-multilib clang cmake pkg-config libsdl2-dev:i386 libgles2:i386 libegl1:i386 \
  libgl1-mesa-dri:i386 libopenal-dev:i386 libvorbis-dev:i386 libogg-dev:i386 libavcodec-dev:i386 libavformat-dev:i386 \
  libswscale-dev:i386
sudo apt install libvulkan-dev:i386 mesa-vulkan-drivers:i386   # the Vulkan renderer (optional; shaderc isn't needed)
export CC=clang CXX=clang++ PKG_CONFIG_LIBDIR=/usr/lib/i386-linux-gnu/pkgconfig:/usr/share/pkgconfig   # then cmake
# Debian / Ubuntu, x86-64 (-DGTASA_PORT_ARCH=x86_64): the same packages without :i386, g++ for gcc-multilib and
# g++-multilib, and no PKG_CONFIG_LIBDIR
# Fedora
sudo dnf install glibc-devel.i686 libstdc++-devel.i686 clang cmake SDL2-devel.i686 mesa-libGLES-devel.i686 \
  mesa-libEGL-devel.i686 openal-soft-devel.i686 libvorbis-devel.i686 libogg-devel.i686
# Arch ([multilib] enabled)
sudo pacman -S lib32-glibc lib32-gcc-libs clang cmake lib32-sdl2-compat lib32-mesa lib32-libglvnd lib32-openal \
  lib32-libvorbis lib32-libogg lib32-ffmpeg
```

Phase 1 needs only the compiler and, for a window, SDL2; libvorbisfile is linked if pkg-config finds it.

32-bit packages are a risk in themselves. Ubuntu keeps its i386 libraries for Steam and Wine, Fedora still builds i686
user-space libraries, and Arch has them in `[multilib]`. They are all shrinking.

## Plan

Rough estimates, for one agent with reviews, assuming the renderer's interface question (risk 1) comes out well.

### Phase 0: skeleton (this pull request)

The compat layer, the stand-in headers, the Win32 subset, the CMake build, and the compile report and inventory.

### Phase 1: platform layer (2–3 weeks; first link and headless run done, see [Where it stands](#where-it-stands-2026-11-30-phase-1-the-platform-layer-first-link))

- Give the four GUID-placement units a `PLATFORM_LINUX` guard on their DirectX SDK includes. This is a `src/` change:
  it must leave both exes and the normal sha256 unchanged (it does if `__LINE__` reaches no code; check with
  build.py).
- Give `AEStreamThread::Pause` a cooperative form.
- Write `platform/` on SDL2: the entry point and event loop, video modes and the window (osw.cpp's `WinMain`,
  `WndProc` and display-mode code), and settings in an ini file where osw.cpp uses the registry.
- Port the CD stream to a pthread reader (eecdstream_osw.cpp).
- Make every `RwFopen`/`CFileMgr` path case-insensitive (`ResolvePath`).
- Link a first executable with the renderer and audio stubbed: the game runs headless to its first frame.
- Link SDL2 and run windowed into the front end (#4448, done: [Where it stands](#where-it-stands-2026-11-30-phase-1-the-platform-layer-first-link)).
- With gcc, fix TaskSeekEntity.h's templates. Only in a way that's free for the matching build: those headers'
  symbol counts are count-fragile (EventHandler.cpp 4c2610), so if no free way exists, gcc stays unsupported and clang
  is the port's compiler.

### Phase 2: renderer (6–10 weeks, the main work)

- Bring `RWMBR/SDK/driver/mbr`, `rq`, `rq/es2` and `gl2toes2` in as `port/linux/renderer/` (or `src/RenderWare/driver/gl`
  under the switch), on PC's RenderWare 3.6 core (`src/RenderWare/src`, `world`, `plugin`) in place of
  `driver/d3d9`. **Done for the device, rasters, textures, Im2D and the swap (#4449: the front end draws), and for
  the world's and atomics' pipelines, lights and Im3D (#4578: the world draws).**
- Decide the public headers: the SDK's d3d9 `rwcore.h`/`rpworld.h`, or a port set with the GL platform's sections. The
  game's pipelines read D3D9's instancing structures from them. **The SDK's d3d9 ones (#4449).** The default
  pipelines don't need a port set (#4578): no generic unit reads `RxD3D9ResEntryHeader` or `RxD3D9InstanceData`; only
  skin2's `skind3d9plain.c` (#4450) and the game's Pipes/MBR (#4451), which are rewritten on the GL ones anyway.
- Rewrite matfx's and skin2's D3D9 pipelines on the GL ones (Android's `plugin/matfx/mbr`, `plugin/skin2/mbr`).
  **Done (#4450): peds and CJ draw skinned.**
- Rewrite `src/Game/Pipes/MBR` (four units), `d3d9raster.c`, `d3d9texdic.c`, `TexturePool.cpp`, `RwCam.cpp`,
  `StencilShadows.cpp` and Main.cpp's D3D9 calls on `emu_*`, keeping PC's logic: CPU prelit lerp, PC's env map, PC's
  post effects with a back-buffer copy, stencil shadows. **Done (#4451)**: the three pipelines are PC's on RWMBR's
  (#4628; CustomPipelinesCommon.cpp is D3D9 calls only), StencilShadows.cpp and RwCam.cpp compile as they are
  (#4639; RwCam's `CameraSize` needed RWMBR's camera lock to follow the raster's width, #4637), and Main.cpp's one D3D9
  call, the gamma ramp, has a device ([Gamma](#gamma)). Kept as stand-ins, each for a reason:
  - `d3d9raster.c` and `d3d9texdic.c` are RenderWare's D3D9 raster driver and native-texture stream code (the SDK's
    files, changed for the game and built with it: rasters on `IDirect3DTexture9`/surfaces, `_rwD3D9NativeTextureRead`
    and `Write`). Compiling them would mean emulating D3D9's textures, surfaces and locks under them; RWMBR's raster
    driver is the port's device as the rest of `driver/d3d9` is RWMBR's, and it follows these files' semantics instead
    (#4579: their formats, lock layout, mips and d3d9convrt.c's conversions), and `texcreate.cpp` reads PC's D3D9
    native textures as `_rwD3D9NativeTextureRead` does. Writing a TXD (`_rwD3D9NativeTextureWrite`) isn't done by the
    game.
  - `TexturePool.cpp` pools `IDirect3DTexture9`s and `IDirect3DIndexBuffer9`s for reuse, filled only by d3d9raster.c's
    `gtaD3D9CreateTexture`/`gtaD3D9TextureDestroy` and the D3D9 driver's index buffers, none of which exist on the
    port: compiled over a fake D3D9 texture it would be dead code, and its pools empty. Its entry points the game calls
    (`D3DPoolsInitialise`, `SetEnabled`, `ReleaseTextures`, ...: Init_overlay.cpp, Game.cpp) stay empty in
    `render_null.cpp`, which is what PC's do with empty pools. RWMBR's textures could be pooled the same way; nothing
    shows that the allocations cost a frame on the port.
- Apply the shader edits in [What not to take from Android](#what-not-to-take-from-android).
- Load textures through `_rwOpenGLNativeTextureReadD3D9` from PC's TXDs.
- RenderWare's asm (`cpuext.c`, `ssematml.c`, `driver/common/*.asm`) has its C and intrinsic forms under `GTA_PORT`
  (#4472). cpuext.c's `_rwCPUGetOSName` (Win32's `GetVersionEx`) needs no Linux form: nothing calls it.

### Phase 3: audio (2–3 weeks)

- Done (#4454), another way than planned: PC's own `AEAudioHardwarePC`, `AEAudioChannel`, `AEStaticChannel_PC`,
  `AEStreamingChannel` and `AESmoothFadeThread` on a DirectSound subset over OpenAL, with Android's mapping and PC's
  numbers (audio items 40-46; see [Audio](#audio-portlinuxaudio)). Was: bring Android's `OALManagement` and its
  OpenAL forms of those classes in under the switch.
- Keep PC's bank and track loaders and the Vorbis decoder.
- EAX becomes EFX, or a documented loss. Done (#4455): PC's EAX properties on EFX; the radio's bass EQ is DirectSound's
  ParamEq on the stream's samples (#4631).
- User tracks get a Vorbis/WAV (optional MP3) decoder and an XDG music folder. Done (#4460), on FFmpeg (the user's
  ruling): PC's own player, scan and tracks files, with QuickTime's and Windows Media's decoders on FFmpeg; the
  folder is `User Tracks/` in the user folder ([User tracks](#user-tracks)).

### Phase 4: input (done, #4461: see [Input](#input))

- SDL2 keyboard and mouse into PC's `CPad` (osw.cpp's DirectInput mouse and keyboard reads).
- SDL joysticks into `DIJOYSTATE2`-shaped state for `CControllerConfigManager`, so PC's bindings and menu work as they
  are.
- Only game controllers offered as pads (#4644); hot-plug with the saved joypad bindings put back (#4641).

### Phase 5: movies (done, #4462: see [Movies](#movies-portlinuxmovie))

`Logo.mpg` and `GTAtitles.mpg` through FFmpeg (the user's choice over pl_mpeg), on a DirectShow subset under osw.cpp's
own player: the frames as a RenderWare texture drawn by the renderer, the sound through the port's DirectSound on
OpenAL, skipped on a key, a click or a pad button as PC's are.

### Phase 6: files, data and configuration (done, #4463: see [Folders](#folders))

- The game folder is `--data`, `GTASA_DATA` or the working directory.
- User files go in `$XDG_DATA_HOME/gtasa-pc`: saves (PC's "GTA San Andreas User Files"), `gta_sa.set`, screenshots and
  user tracks.
- The registry's settings go in an ini file there.
- Paths without case everywhere, including RenderWare's file system and the IMG archives' names.
- Phase 3 reads the user tracks themselves (#4460: `AEUserRadioTrackManager`'s scan of `User Tracks/` and its
  `sa-ufiles.dat`/`sa-utrax.dat`, which it writes there too).

### Phase 7: testing on Linux with the user's game files (done under wine; a real Windows machine's checks are #4735)

- A Linux version of `tools/playtest.py`'s frame checks.
- Screenshots of fixed scenes, compared with the Windows exe under wine, to keep the visuals PC's: done for six
  scenes, then thirteen (#4464, #4624, #4615, #4580: [Side by side with the Windows build](#side-by-side-with-the-windows-build-4464));
  they match under wine. Against a real D3D9 driver: #4735.
- A save made on Windows loads on Linux and back. Both are 32-bit, so the layouts match (#4464: see the same section).

### Risks

1. **RWMBR is War Drum's RenderWare, not 3.6 PC's.** Its driver may assume RWMBR core changes (texdb hooks, `RQ`
   rasters). Check first: compile `driver/mbr` against PC's core headers and diff the device interface
   (`_rwDeviceGetHandle`, raster/texture plugin extensions, `RwStandardFunc` table).
2. **The game's pipelines are written against D3D9's instancing structures** (`RxD3D9ResEntryHeader`,
   `RxD3D9InstanceData`) in the d3d9 `rpworld.h`. The GL path has other ones, so rpworld.h's platform section has to
   be the port's.
3. **Visual faithfulness.** PC's look comes from D3D9's fixed function and PC's shaders. The ES2 shader builder has to
   reproduce it (lighting ×1, fog, alpha ref, no LOD bias), so it needs side-by-side comparisons (phase 7).
4. **Floating point.** cl 13 compiles x87. `-mfpmath=sse` can change physics, timing or replay behaviour at the
   margins; `-mfpmath=387 -ffloat-store` is the fallback to compare.
5. **Undefined behaviour cl tolerated:** aliasing (hence `-fno-strict-aliasing`), uninitialised locals, and MSVC's
   template parsing.
6. **32-bit graphics drivers and distribution support** are shrinking (see Dependencies).
7. **Keeping the matching builds untouched.** Every `src/` change for the port must keep both exes, the normal
   sha256, the count windows and `gen-ide.py --check` as they are. Prefer `port/linux/` over `src/`.
8. **gcc** needs the TaskSeekEntity.h fix or stays unsupported (phase 1).

## Milestone

The proposal: a GitHub milestone **"Linux port (separate)"**, with the tracking issue and one issue per phase, and a
one-line pointer in the README to this page. It isn't one of the IDE milestones 1-3.
