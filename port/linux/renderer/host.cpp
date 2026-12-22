// Opening and closing the renderer, and what the port asks of whichever one is linked.
#include "draw_state.h"
#include "glue/renderer_glue.h"
#include "vulkan/host.h"
#include "vulkan/queue.h"
#include <string.h>

// Frames not to swap. PC never skips one.
extern "C" { int skipFrame; }
// Android turns it off at its lowest quality setting.
bool AllowDistanceFog() { return true; }

bool PortRendererOpen()
{
    // Opened again after a close: the commands already run on this thread.
    if (PortQueueIsOpen()) return true;
    PortRendererReadSettings();
    if (!vk::Open()) return false;
    PortPrepareMeshes();
    return true;
}

// The device lives on until the window goes (PortVulkanReleaseWindow): RenderWare still deletes textures.
void PortRendererClose() { PortQueueClose(); }

// The selection window's list of renderers.
bool RQHasBackend(const char *name) { return !strcmp(name, "vulkan"); }
bool RQSelectBackend(const char *name) { return RQHasBackend(name); }
const char *RQSelectedBackend() { return "vulkan"; }
bool RQBackendWantsVulkanWindow() { return true; }
bool RQBackendWantsMetalWindow() { return false; }
