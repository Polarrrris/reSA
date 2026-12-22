// What the renderers share with the game's side of the port, whichever draws: the back buffer's size, the screenshots'
// frames, the swap's pacing, the gamma ramp, Smooth Gradients, antialiasing, and why a renderer didn't start.
#include <rwcore.h>

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#include "../OSWrapper/OS_BASE/OS/OSSemaphore.h"
#else
#include <pthread.h>
#include "../../platform/port_semaphore.h"
#endif

#include "../../platform/platform.h"
#include "renderer_glue.h"

namespace {

// Posted once for each paced swap. The window system's events are read during a long wait (#4742)
class PresentSignal
{
#if defined(_WIN32)
    OSSemaphore semaphore;
public:
    PresentSignal() : semaphore(OS_SemaphoreCreate()) {}
    void Post() { OS_SemaphorePost(semaphore); }
    void Wait() { OS_SemaphoreWait(semaphore); }
#else
    PortSemaphore semaphore;
public:
    PresentSignal() : semaphore(0) {}
    void Post() { semaphore.Post(); }
    void Wait()
    {
        PortWaitNote("the last frame on screen (Frame Pacing)");
        while (!semaphore.WaitFor(100))
            PortWindowKeepAlive("a wait for the last frame on screen");
        PortWaitNote(NULL);
    }
#endif
};

}  // namespace

namespace {

volatile int wantedWidth = 640, wantedHeight = 480;

}  // namespace

void PortRendererSetBackBufferSize(int width, int height)
{
    wantedWidth = width;
    wantedHeight = height;
}

unsigned PortRendererBackBufferWidth() { return wantedWidth; }
unsigned PortRendererBackBufferHeight() { return wantedHeight; }

// $GTASA_PORT_SCREENSHOT: the back buffer of those frames (counted in swaps) as binary PPMs, "<frame>:<file.ppm>",
// or "<frame>,<frame>...:<file>" with a %d in the file's name for the frame; and the next frame after a test pad file's
// "screenshot <file>" (window_sdl2.cpp). The back buffer as the game drew it, or with $GTASA_PORT_SCREENSHOT_WINDOW
// the window as it's shown, scaled and through the gamma ramp
bool PortRendererScreenshotName(int frame, char *name, unsigned size)
{
    static const int MAX_SHOTS = 32;
    static int wanted[MAX_SHOTS];
    static int numWanted = -1;
    static const char *path;
    if (numWanted < 0) {
        const char *setting = getenv("GTASA_PORT_SCREENSHOT");
        numWanted = 0;
        if (setting) {
            const char *colon = strchr(setting, ':');
            for (const char *at = setting; numWanted < MAX_SHOTS && *at && at != colon;) {
                wanted[numWanted++] = atoi(at);
                at = strchr(at, ',');
                if (!at || (colon && at > colon))
                    break;
                at++;
            }
            path = colon ? colon + 1 : "gtasa-screenshot.ppm";
        }
    }
    int shot = 0;
    while (shot < numWanted && wanted[shot] != frame)
        shot++;
    if (shot < numWanted) {
        snprintf(name, size, path, frame);
        return true;
    }
    return PortTakeScreenshotRequest(name, size);  // a test pad file's "screenshot <file>"
}

namespace {

// the folder a test file's relative name is from. The ports': the folder the game was started in, before main changed
// to the data folder (PortStartDirectory, #4427 roA: the data folder may be read-only, a package's). The Windows exe's:
// its working folder, the game's. Taken on the game's thread when RenderWare first opens (PortRendererOpen), before
// the render queue's thread starts
char startFolder[4096];

}  // namespace

void PortRendererFullPath(const char *name, char *path, unsigned size)
{
    bool full = name[0] == '/' || name[0] == '\\' || (name[0] && name[1] == ':');
    if (full || !startFolder[0])
        snprintf(path, size, "%s", name);
    else
        snprintf(path, size, "%s/%s", startFolder, name);
}

void PortRendererWriteScreenshot(const char *name, int frame, const char *what, int width, int height,
                                 const unsigned char *pixels)
{
    char path[sizeof(startFolder) + 256];
    PortRendererFullPath(name, path, sizeof(path));
    FILE *file = fopen(path, "wb");
    if (!file)
        fprintf(stderr, "renderer: frame %d's %s not written to %s: %s\n", frame, what, path, strerror(errno));
    if (file) {
        fprintf(file, "P6\n%d %d\n255\n", width, height);
        for (int y = height - 1; y >= 0; y--)
            for (int x = 0; x < width; x++)
                fwrite(pixels + ((size_t)y * width + x) * 4, 1, 3, file);
        fclose(file);
        fprintf(stderr, "renderer: frame %d's %s written to %s\n", frame, what, path);
    }
}

namespace {

// the flip's rwRASTERFLIPWAITVSYNC (#4654) and PORT_RASTERFLIPMAILBOX (platform.h), set by the main thread between
// the render queue's finish and its rqSwapBuffers: the next finish waits for that swap, so they're never set again
// while a swap reads them
bool swapVsync;
bool swapMailbox;

// Frame Pacing (#5588): whether the backend can tell when a present is on screen (Vulkan's VK_KHR_present_wait, set
// on its thread, read on the main one), the setting as the main thread last gave it, whether this swap is a paced
// one (set with swapVsync), and on the main thread the paced swaps queued that it hasn't waited for. The backend posts
// presentShown once for each paced swap, after its wait, with whether the frame was seen on screen (written before the
// post, so the wait that takes the post reads it). A stale read of presentWaitSupported paces one swap more or less.
// The frame limit the main thread keeps (0 none) goes with each paced swap (swapLimit), for a backend that can
// schedule the present on the display's refresh (Vulkan's VK_EXT_present_timing); presentTimed says it did, and
// presentSeenAt is when the backend saw the frame it waited for on screen (RQ_Nanoseconds)
volatile int presentWaitSupported;
bool pacing;
int frameLimit;
bool swapPaced;
int swapLimit;
int pacedPending;
PresentSignal presentShown;
volatile int presentSeen;
volatile int presentTimed;
volatile unsigned long long presentSeenAt;
// Frame Pacing's lag (#5588): 0, each frame starts once the one before it is on screen; 1, once the one before
// that is, with the one before it queued (swapLag goes with each paced swap, for the backend's wait). The main thread
// keeps it: lagSeenAt is the last paced frame seen on screen (0 none yet), lagFrames and lagMisses count the paced
// frames since the last change and those shown later than their slot, lagHold is the paced swaps left at lag 1 before
// lag 0 is tried again, lagHoldNext the hold after the next miss (doubled each time lag 0 fails again), and lagLimit
// and lagRefresh what the counts were for
int pacedLag;
int swapLag;
unsigned long long lagSeenAt;
int lagFrames, lagMisses, lagHold, lagHoldNext = 1024;
int lagLimit = -1, lagRefresh = -1;

}  // namespace

void PortRendererSetSwapFlags(RwInt32 flags)
{
    swapVsync = (flags & rwRASTERFLIPWAITVSYNC) != 0;
    swapMailbox = swapVsync && (flags & PORT_RASTERFLIPMAILBOX) != 0;
    // paced: the present waits for the refresh in a queue (FIFO, FIFO_RELAXED), where frames can pile up ahead of the
    // display; a mailbox or a flip without vsync shows the newest frame and never holds the game back
    swapPaced = pacing && swapVsync && !swapMailbox && presentWaitSupported != 0;
    swapLimit = swapPaced ? frameLimit : 0;
    swapLag = swapPaced ? pacedLag : 0;
    if (swapPaced)
        pacedPending++;
}
bool PortRendererSwapVsync() { return swapVsync; }
bool PortRendererSwapMailbox() { return swapMailbox; }

void PortRendererSetPresentWait(bool supported)
{
    presentWaitSupported = supported ? 1 : 0;
}
bool PortRendererSwapPaced() { return swapPaced; }
int PortRendererSwapLimit() { return swapLimit; }
int PortRendererSwapLag() { return swapLag; }

void PortRendererPresentShown(bool seen, bool timed, unsigned long long seenAt)
{
    presentSeen = seen ? 1 : 0;
    presentTimed = seen && timed ? 1 : 0;
    presentSeenAt = seenAt;
    presentShown.Post();
}

namespace {

// Frame Pacing's limits (#5588): a limit the display can keep frame for frame, that is the refresh or above it
// (or uncapped) where a FIFO queue fills, or the refresh over a whole number (72 at 144 Hz, 30 at 60: within 2%, for a
// refresh a little off or rounded, 59 Hz for 59.94), where each frame waits for a whole number of refreshes. Any other
// limit below the refresh (140 at 144 or 165 Hz, 120 or 100 at 144, 45 at 60) isn't paced, as with the setting off:
// its frames never queue up (the game makes fewer than the display shows), so a wait for the last one gains nothing,
// and it costs refreshes: the next frame then starts only once the last one is on screen and has to be drawn, flipped
// and composited within one refresh, and one that isn't shows a refresh later (#5588's report: 140 at 143.88 Hz on a
// private KWin gave 84 fps with 2 ms more work a frame, and 128 at 164.83 Hz with none, against 140 with it off)
bool PacedLimit(int limit, int refresh)
{
    if (limit <= 0 || limit >= refresh)
        return true;
    double ratio = (double)refresh / limit;
    int whole = (int)(ratio + 0.5);
    return whole >= 2 && (ratio - whole < 0 ? whole - ratio : ratio - whole) < 0.02 * ratio;
}

// Frame Pacing's lag (#5588), after each wait at lag 0: a paced frame shown one refresh after its slot (one refresh
// after the last frame, or the limit's period below the refresh) missed it; one shown later still is the game's own
// hitch (a streaming stall of 30 ms and more), which lag 1 wouldn't help, and isn't counted. Four misses in the 64
// frames since the last change mean this machine can't draw a frame within its slot: the next frames start once the
// frame before last is on screen (lag 1), so one is drawn while the last waits for its refresh, as with the setting
// off, and each is still shown at most a refresh later than at lag 0 rather than after the swapchain's whole queue.
// Lag 0 is tried again after lagHold paced swaps (1024 the first time, about 7 s at 144 Hz; doubled, to 16384 at
// most, about 2 minutes, each time it fails again within its first 64 frames: a machine that can't keep it then
// loses four frames' refresh every 2 minutes). A new limit or refresh starts again at lag 0. A short hitch (one
// refresh late) is one miss; it takes four close together to change the lag
void KeepLag(int limit, int refresh, bool seen, bool timed, unsigned long long seenAt)
{
    if (limit != lagLimit || refresh != lagRefresh) {
        lagLimit = limit;
        lagRefresh = refresh;
        pacedLag = 0;
        lagHoldNext = 1024;
        lagSeenAt = 0;
        lagFrames = lagMisses = 0;
    }
    if (pacedLag != 0) {
        if (--lagHold <= 0) {
            pacedLag = 0;
            lagSeenAt = 0;
            lagFrames = lagMisses = 0;
        }
        return;
    }
    if (!seen || timed) {
        // a frame given up on (the next is counted from the one after it), or one shown at its slot by the display
        lagSeenAt = 0;
        return;
    }
    unsigned long long refreshNs = 1000000000ull / refresh;
    unsigned long long slot = limit > 0 && limit < refresh ? 1000000000ull / limit : refreshNs;
    if (lagSeenAt != 0 && seenAt > lagSeenAt) {
        lagFrames++;
        unsigned long long interval = seenAt - lagSeenAt;
        if (interval > slot + refreshNs / 2 && interval <= slot + refreshNs + refreshNs / 2)
            lagMisses++;
    }
    lagSeenAt = seenAt;
    if (lagMisses >= 4) {
        pacedLag = 1;
        lagHold = lagHoldNext;
        lagHoldNext = lagHoldNext < 16384 ? lagHoldNext * 2 : 16384;
        if (getenv("GTASA_PORT_TRACE"))
            fprintf(stderr, "port: Frame Pacing: %d of %d frames missed their slot at %d fps, %d Hz: one frame queued for "
                            "the next %d\n", lagMisses, lagFrames, limit, refresh, lagHold);
    } else if (lagFrames >= 64) {
        // 64 frames with lag 0 kept: the count starts again, and the next change holds lag 1 for the first hold
        lagHoldNext = 1024;
        lagFrames = lagMisses = 0;
    }
}

}  // namespace

int PortRendererWaitForPresent(bool on, int limit, int refresh)
{
    if (refresh <= 0)
        refresh = 60;
    limit = limit > 0 ? limit : 0;
    pacing = on && PacedLimit(limit, refresh);
    frameLimit = limit;
    if (pacedPending == 0)
        return 0;
    // every paced swap queued: the frame it waited for is then on screen (its backend's wait came back) or given up on
    for (; pacedPending > 0; pacedPending--)
        presentShown.Wait();
    KeepLag(limit, refresh, presentSeen != 0, presentTimed != 0, presentSeenAt);
    return presentSeen == 0 ? 0 : presentTimed != 0 ? 2 : 1;
}

// ---- PC's gamma ramp (docs/linux-port.md#gamma) ----
//
// PC's brightness is the D3D9 device's gamma ramp (CGamma::setGamma: each entry pow((i + 1) / 256, 1.2 - 0.7 *
// brightness), the slider's middle giving 0.85), which the adapter applies to what it scans out. The backends apply
// it as the back buffer goes to the window, through this table: set on the main thread (render_null.cpp's device),
// read on the render queue's.

namespace {

#if defined(_WIN32)
struct GammaMutex
{
    CRITICAL_SECTION section;
    GammaMutex() { InitializeCriticalSection(&section); }
} gammaMutex;
void LockGamma() { EnterCriticalSection(&gammaMutex.section); }
void UnlockGamma() { LeaveCriticalSection(&gammaMutex.section); }
#else
pthread_mutex_t gammaMutex = PTHREAD_MUTEX_INITIALIZER;
void LockGamma() { pthread_mutex_lock(&gammaMutex); }
void UnlockGamma() { pthread_mutex_unlock(&gammaMutex); }
#endif
unsigned char gammaTable[256 * 3];  // red, green and blue of each entry, 8 bits as they're scanned out
unsigned short gammaTable16[256 * 3];  // the same at D3DGAMMARAMP's 16 bits, for Smooth Gradients (#5614)
unsigned gammaVersion;
bool gammaIdentity = true;

}  // namespace

void PortRendererSetGammaRamp(const unsigned short *red, const unsigned short *green, const unsigned short *blue)
{
    unsigned char table[256 * 3];
    bool identity = true;
    for (int i = 0; i < 256; i++) {
        table[i * 3 + 0] = (unsigned char)((red[i] * 255u + 32767u) / 65535u);
        table[i * 3 + 1] = (unsigned char)((green[i] * 255u + 32767u) / 65535u);
        table[i * 3 + 2] = (unsigned char)((blue[i] * 255u + 32767u) / 65535u);
        if (table[i * 3] != i || table[i * 3 + 1] != i || table[i * 3 + 2] != i)
            identity = false;
    }
    LockGamma();
    memcpy(gammaTable, table, sizeof(table));
    for (int i = 0; i < 256; i++) {
        gammaTable16[i * 3 + 0] = red[i];
        gammaTable16[i * 3 + 1] = green[i];
        gammaTable16[i * 3 + 2] = blue[i];
    }
    gammaIdentity = identity;
    gammaVersion++;
    UnlockGamma();
    if (getenv("GTASA_PORT_TRACE"))
        fprintf(stderr, "renderer: gamma ramp %s (entry 64: %d)\n", identity ? "the identity" : "set", table[64 * 3]);
}

unsigned PortRendererGetGammaRamp(unsigned char *table, bool *identity)
{
    LockGamma();
    unsigned version = gammaVersion;
    *identity = gammaIdentity;
    memcpy(table, gammaTable, sizeof(gammaTable));
    UnlockGamma();
    return version;
}

// the ramp at its 16 bits as Smooth Gradients' swap reads it (smooth_glsl.h): a 256x2 RGBA8 texture's texels, each
// entry's high byte in the first row and its low byte in the second (alpha 255). The identity's is i * 257, as
// D3D9's own identity ramp is
unsigned PortRendererGetGammaRamp16(unsigned char *texels)
{
    unsigned short table[256 * 3];
    LockGamma();
    unsigned version = gammaVersion;
    bool identity = gammaIdentity;
    memcpy(table, gammaTable16, sizeof(table));
    UnlockGamma();
    for (int i = 0; i < 256; i++)
        for (int c = 0; c < 4; c++) {
            unsigned value = c == 3 ? 0xffff : identity ? i * 257u : table[i * 3 + c];
            texels[i * 4 + c] = (unsigned char)(value >> 8);
            texels[(256 + i) * 4 + c] = (unsigned char)(value & 0xff);
        }
    return version;
}

// ---- Smooth Gradients (#5614, docs/linux-port.md#smooth-gradients) ----
//
// Display Setup > Advanced's row (Frontend_PC.cpp's GetSmoothGradients), read on the main thread at each flip
// that submits a swap and taken by the backend at that swap, as a new video mode is

namespace {
bool smoothGradients;
}  // namespace

void PortRendererSetSmoothGradients(bool on)
{
    if (__atomic_exchange_n(&smoothGradients, on, __ATOMIC_SEQ_CST) != on && getenv("GTASA_PORT_TRACE"))
        fprintf(stderr, "renderer: smooth gradients %s\n", on ? "on" : "off");
}

bool PortRendererSmoothGradients() { return __atomic_load_n(&smoothGradients, __ATOMIC_SEQ_CST); }

namespace {
char smoothGradientsSupport[160];
}  // namespace

void PortRendererSetSmoothGradientsSupport(bool highPrecision, const char *missing)
{
    if (highPrecision)
        snprintf(smoothGradientsSupport, sizeof(smoothGradientsSupport), "16-bit targets and dither");
    else
        snprintf(smoothGradientsSupport, sizeof(smoothGradientsSupport), "dither only (%s)", missing);
    if (getenv("GTASA_PORT_TRACE"))
        fprintf(stderr, "renderer: smooth gradients can have %s\n", smoothGradientsSupport);
}

// for the diagnostics: what the backend can do of it, empty until its device is open
const char *PortRendererSmoothGradientsSupport() { return smoothGradientsSupport; }

// ---- antialiasing (docs/linux-port.md#antialiasing) ----
//
// PC's Antialiasing setting is the D3D9 device's multisampling (d3d9device.c): its levels are sample counts, those the
// device has listed in the menu. The backends give the counts their back buffer can have (set on the render queue's
// thread as the device opens, read on the main thread by render_null.cpp's RwD3D9Engine*MultiSamplingLevels), and
// take the count chosen (set on the main thread) at their next swap, when they make the back buffer again.

namespace {

unsigned sampleCounts = 1;
unsigned samplesChosen = 1;
int samplesOverride = -1;  // $GTASA_PORT_MSAA, read as the renderer opens
bool fxaa;                 // render_null.cpp's (sa.ini's FXAA), or $GTASA_PORT_FXAA

}  // namespace

// As the renderer opens, on the game's thread and before the render thread starts: the start folder and the settings
void PortRendererReadSettings()
{
#if defined(_WIN32)
    if (!startFolder[0] && !GetCurrentDirectoryA(sizeof(startFolder), startFolder))
        startFolder[0] = '\0';
#else
    if (!startFolder[0])
        snprintf(startFolder, sizeof(startFolder), "%s", PortStartDirectory());
#endif
    const char *msaa = getenv("GTASA_PORT_MSAA");
    if (msaa && *msaa)
        samplesOverride = atoi(msaa) > 1 ? atoi(msaa) : 1;
    fxaa = getenv("GTASA_PORT_FXAA") && atoi(getenv("GTASA_PORT_FXAA")) != 0;
}

void PortRendererSetSampleCounts(unsigned counts)
{
    __atomic_store_n(&sampleCounts, counts | 1, __ATOMIC_SEQ_CST);
    if (getenv("GTASA_PORT_TRACE")) {
        char list[64] = "";
        for (unsigned n = 1; n <= 64; n <<= 1)
            if (counts & n)
                snprintf(list + strlen(list), sizeof(list) - strlen(list), "%s%u", list[0] ? "," : "", n);
        fprintf(stderr, "renderer: antialiasing: the back buffer can have %s samples\n", list[0] ? list : "1");
    }
}

unsigned PortRendererSampleCounts() { return __atomic_load_n(&sampleCounts, __ATOMIC_SEQ_CST); }

void PortRendererSetSamples(unsigned samples)
{
    if (samples < 1)
        samples = 1;
    if (__atomic_exchange_n(&samplesChosen, samples, __ATOMIC_SEQ_CST) != samples && getenv("GTASA_PORT_TRACE"))
        fprintf(stderr, "renderer: antialiasing: %u samples chosen\n", samples);
}

// the count the back buffer takes: the chosen one, or $GTASA_PORT_MSAA's, as the largest the backend has that isn't
// more (PC's RwD3D9EngineSetMultiSamplingLevels steps down to one the device has the same way)
unsigned PortRendererSamples()
{
    unsigned samples =
        samplesOverride >= 0 ? (unsigned)samplesOverride : __atomic_load_n(&samplesChosen, __ATOMIC_SEQ_CST);
    unsigned counts = PortRendererSampleCounts();
    while (samples > 1 && !((samples & (samples - 1)) == 0 && (counts & samples)))
        samples--;
    return samples < 1 ? 1 : samples;
}

void PortRendererSetFxaa(bool on)
{
    const char *env = getenv("GTASA_PORT_FXAA");
    if (env && *env)
        on = atoi(env) != 0;
    if (__atomic_exchange_n(&fxaa, on, __ATOMIC_SEQ_CST) != on && getenv("GTASA_PORT_TRACE"))
        fprintf(stderr, "renderer: antialiasing: FXAA %s\n", on ? "on" : "off");
}

bool PortRendererFxaa() { return __atomic_load_n(&fxaa, __ATOMIC_SEQ_CST); }

// ---- why a backend didn't start, and what the started one runs on (#4745) ----

namespace {
char rendererFailure[1024];
char rendererDescription[512];
}  // namespace

void PortRendererFailed(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vsnprintf(rendererFailure, sizeof(rendererFailure), format, args);
    va_end(args);
}

const char *PortRendererFailure() { return rendererFailure; }

void PortRendererSetDescription(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vsnprintf(rendererDescription, sizeof(rendererDescription), format, args);
    va_end(args);
}

const char *PortRendererDescription() { return rendererDescription; }

