// Opening and closing the renderer (the librw fork's vkrenderer.h), what it needs from the port, and what the port asks
// of whichever renderer is linked.
#include "draw_state.h"
#include "glue/renderer_glue.h"
#include "pipeline_defaults.h"
#include "vkrenderer.h"
#include "Renderer/Ps2Picture.h"
#include "../platform/platform.h"
#include <stdlib.h>
#include <string>
#include <string.h>

// Frames not to swap. PC never skips one.
extern "C" { int skipFrame; }
// Android turns it off at its lowest quality setting.
bool AllowDistanceFog() { return true; }

namespace {
RwvkPs2 ps2; // Written on the main thread while the render thread has nothing to do.
void Picture(int begin)
{
    if (begin) rwvkBeginPicture();
    else rwvkEndPicture();
}
void Pass(const CPs2Pass *pass)
{
    RwvkConsolePass p = {};
    p.kind = pass->Kind == PS2_PASS_FILTER ? RWVK_CONSOLE_FILTER : pass->Kind == PS2_PASS_GLOW ? RWVK_CONSOLE_GLOW : RWVK_CONSOLE_HAZE;
    memcpy(p.color1, pass->Colour1, sizeof(p.color1));
    memcpy(p.color2, pass->Colour2, sizeof(p.color2));
    p.limit = pass->Limit;
    p.strength = pass->Strength;
    p.size[0] = p.size[1] = pass->RenderSize;
    p.size[2] = p.size[3] = pass->ScanSize;
    p.count = pass->NumParticles;
    memcpy(p.sprites, pass->Particles, sizeof(pass->Particles));
    rwvkConsolePass(p);
}

void Settings(RwvkSettings *now)
{
    now->ps2 = ps2;
    now->width = PortRendererBackBufferWidth();
    now->height = PortRendererBackBufferHeight();
    now->samples = PortRendererSamples();
    now->fxaa = PortRendererFxaa();
    now->smoothGradients = PortRendererSmoothGradients();
    now->vsync = PortRendererSwapVsync();
    now->mailbox = PortRendererSwapMailbox();
    now->paced = PortRendererSwapPaced();
    now->limit = PortRendererSwapLimit();
    now->lag = PortRendererSwapLag() > 0;
}

bool CreateSurface(VkInstance instance, VkSurfaceKHR *surface) { return PortWindowCreateVulkanSurface(instance, surface); }
void KeepAlive() { PortWindowKeepAlive("a wait on the render thread"); }
void Failed(const char *reason) { PortRendererFailed("%s", reason); }
void Description(const char *text) { PortRendererSetDescription("%s", text); }
void Waiting(const char *what) { PortWaitNote(what); }

// $GTASA_PORT_VULKAN_CACHE=0 keeps nothing on disk.
const char *CacheFolder()
{
    static std::string folder;
    const char *setting = getenv("GTASA_PORT_VULKAN_CACHE");
    if (setting && !atoi(setting)) return NULL;
    folder = std::string(PortCacheDirectory()) + "/vulkan";
    return folder.c_str();
}

// $GTASA_PORT_RATE's counters.
void Waited(RwvkWait what, unsigned long long nanoseconds)
{
    if (what == RWVK_WAIT_PIPELINE) {
        PortRateAdd(portRatePipelines, 1u);
        PortRateAdd(portRatePipelineTime, nanoseconds);
        return;
    }
    (what == RWVK_WAIT_FLUSH ? portRateQueueFlushes : portRateQueueFinishes)++;
    portRateQueueWait += nanoseconds;
}

int Number(const char *name)
{
    const char *setting = getenv(name);
    return setting ? atoi(setting) : -1;
}

bool OpenRenderer()
{
    const char *worker = getenv("GTASA_LIBRW_WORKER");
    RwvkHost host = {};
    host.application = "gta_sa";
    host.trace = getenv("GTASA_PORT_TRACE") != NULL;
    host.rate = getenv("GTASA_PORT_RATE") != NULL;
    host.worker = !worker || strcmp(worker, "0") != 0;
    host.windowScreenshots = getenv("GTASA_PORT_SCREENSHOT_WINDOW") != NULL;
    host.device = Number("GTASA_PORT_VULKAN_DEVICE");
    host.staging = Number("GTASA_PORT_VULKAN_STAGING");
    host.missing = getenv("GTASA_PORT_VULKAN_TEST_MASK");
    host.softwareHelp = " (docs/linux-port.md#troubleshooting)";
    // In every player's programs.txt: another text throws the lists away.
    host.listHeader = "gtasa-pc rwvk pipelines 1";
    host.pipelines = defaultPipelines;
    host.pipelineCount = sizeof(defaultPipelines) / sizeof(*defaultPipelines);
    host.instanceExtensions = PortWindowVulkanInstanceExtensions;
    host.createSurface = CreateSurface;
    host.windowSize = PortWindowGetDrawableSize;
    host.deviceExtension = PortWindowVulkanDeviceExtension;
    host.swapchainNext = PortWindowVulkanSwapchainNext;
    host.keepAlive = KeepAlive;
    host.cacheFolder = CacheFolder;
    host.failed = Failed;
    host.description = Description;
    host.waiting = Waiting;
    host.waited = Waited;
    host.settings = Settings;
    host.sampleCounts = PortRendererSetSampleCounts;
    host.smoothGradients = PortRendererSetSmoothGradientsSupport;
    host.presentWait = PortRendererSetPresentWait;
    host.presentShown = PortRendererPresentShown;
    host.gammaRamp = PortRendererGetGammaRamp;
    host.gammaRamp16 = PortRendererGetGammaRamp16;
    host.screenshotName = PortRendererScreenshotName;
    host.writeScreenshot = PortRendererWriteScreenshot;
    return rwvkRendererOpen(&host);
}
} // namespace

// The menu's PS2 Graphics page.
void PortTakePs2Options()
{
    CPs2PictureOptions options;
    PortGetPs2Options(&options);
    portConsoleLight = options.Light;
    ps2.enabled = options.Enabled;
    ps2.width = options.Width;
    ps2.height = options.Height;
    ps2.flicker = options.Softening;
    ps2.colors16 = options.Colours16;
    ps2.hard = options.SharpScaling;
    ps2.alphaTest = options.AlphaTest;
    ps2.aspect = options.Aspect;
}

bool PortRendererOpen()
{
    // Opened again after a close: the commands already run on this thread.
    if (rwvkRendererIsOpen()) return true;
    PortRendererReadSettings();
    PortSetPs2Picture(Picture, Pass, [](int console) { portConsoleColors = console != 0; });
    PortTakePs2Options();
    if (!OpenRenderer()) return false;
    PortPrepareMeshes();
    return true;
}

// The device lives on until the window goes (PortVulkanReleaseWindow): RenderWare still deletes textures.
void PortRendererClose() { rwvkRendererClose(); }
void PortVulkanReleaseWindow() { rwvkRendererRelease(); }
extern "C" int PortLibrwAnisoLimit() { return rwvkRendererAniso(); }

// The selection window's list of renderers.
bool RQHasBackend(const char *name) { return !strcmp(name, "vulkan"); }
bool RQSelectBackend(const char *name) { return RQHasBackend(name); }
const char *RQSelectedBackend() { return "vulkan"; }
bool RQBackendWantsVulkanWindow() { return true; }
bool RQBackendWantsMetalWindow() { return false; }
