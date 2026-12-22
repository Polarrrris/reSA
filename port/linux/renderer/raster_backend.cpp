// The window and the back buffer.
#include "device_abi.h"
#include "mesh_pipe.h"
#include "render_state.h"
#include "screen.h"
#include "vulkan/queue.h"
#include "vulkan/texture.h"
#include "glue/renderer_glue.h"
#include <cstdlib>

static RwBool Window(RwInt32 op, void *out, void *in, RwInt32 value)
{
    RwBool result = FALSE;
    return PortDeviceSystem(op, out, in, value, &result) && result;
}

static RwBool Open() { return PortRendererOpen(); }
static void Stop()
{
    PortReleaseMeshes();
    PortCloseRenderState();
}

static PortTexture *Copy(PortTarget *target, PortTexture *texture, RwInt32 w, RwInt32 h, const RwInt32 rect[8])
{
    if (target)
        texture = &target->color;
    else if (!texture || texture->format != PORT_RGBA8 || texture->width != (unsigned)w || texture->height != (unsigned)h) {
        if ((unsigned)w > UINT32_MAX / 4 / (unsigned)h) return NULL;
        void *pixels = calloc((size_t)w * h, 4);
        if (!pixels) return NULL;
        texture = PortCreateTexture(PORT_RGBA8, w, h, false);
        PortSetWrap(texture, true, true);
        PortUploadMip(texture, 0, pixels);
        free(pixels);
    }
    PortCopyBackBuffer(texture, rect);
    return texture;
}

void PortBindDisplay(LibrwDevice &device)
{
    PortInitIm2D(&device.driver);
    device.display.window = Window;
    device.display.open = Open;
    device.display.close = PortRendererClose;
    device.display.start = PortOpenRenderState;
    device.display.stop = Stop;
    device.display.show = PortShowRaster;
    device.display.copy = Copy;
}
