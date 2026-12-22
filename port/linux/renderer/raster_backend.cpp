// Rendering commands only. The reader chooses the copy path and owns texture replacement.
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

static void Clear(const RwRect *clip, const RwRGBA *color)
{
    // Send the color with this command instead of changing the saved clear color.
    float rgba[4] = {};
    if (color) {
        const float scale = 1.0f / 255.0f;
        rgba[0] = color->red * scale;
        rgba[1] = color->green * scale;
        rgba[2] = color->blue * scale;
        rgba[3] = color->alpha * scale;
    }
    if (!color) PortState(RWVK_DEPTH_WRITE, TRUE);
    const PortRect rect = {clip->x, clip->y, clip->w, clip->h};
    PortClear(color ? PORT_CLEAR_COLOR : PORT_CLEAR_DEPTH, rgba, 1.0f, 0, &rect);
    if (!color) PortRestoreRasterState(false);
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

static void Quad(PortTexture *texture, const LibrwRasterQuad *q)
{
    // The state tracker keeps the depth test on and disables it with the compare function.
    PortTexture *old = PortSelectedTexture(0);
    PortSelectTexture(texture, 0);
    PortState(RWVK_DEPTH_WRITE, FALSE);
    PortState(RWVK_DEPTH_TEST, FALSE);
    PortState(RWVK_BLEND, !q->opaque);
    if (!q->opaque) PortState(RWVK_BLEND_FUNC, 4, 5); // Source alpha, one minus it.
    PortScreenQuad(q);
    if (old && old != texture) PortSelectTexture(old, 0);
    PortState(RWVK_DEPTH_TEST, TRUE);
    PortRestoreRasterState(true);
}

RwBool PortBindDisplay(const LibrwDevice *device)
{
    const LibrwDisplay display = {Window, PortInitIm2D, Open, PortRendererClose, PortOpenRenderState,
                                  PortCloseRenderState, PortShowRaster, Clear, Copy, Quad};
    return LibrwBindDisplay(device, &display);
}
