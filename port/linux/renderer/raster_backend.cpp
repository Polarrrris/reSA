// Rendering commands only. The reader chooses the copy path and owns texture replacement.
#include "screen.h"
#include "RWMBR/SDK/driver/mbr/baintogl.h"
#include "RWMBR/SDK/rq/RQEnums.h"
#include "RWMBR/SDK/rq/RQRenderTarget.h"
#include "RWMBR/SDK/rq/RenderQueue.h"
#include "glue/renderer_glue.h"
#include <cstdlib>

void _rwOpenGLSetInitialRenderState();
void _rwOpenGLRenderStateClose();
void PortRestoreRasterState(bool blend);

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
    if (!color) RQ_QueueState(rqEnableDepthWrite, 1u);
    RQRenderTarget::ClearRect(color ? CC_Color : CC_Depth, rgba, 1.0f, 0,
                              clip->x, clip->y, clip->w, clip->h);
    if (!color) PortRestoreRasterState(false);
}

static RQTexture *Copy(RQRenderTarget *target, RQTexture *texture, RwInt32 w, RwInt32 h, const RwInt32 rect[8])
{
    if (!PortRendererCanBlit()) return NULL;
    if (target) {
        texture = target->GetTexture();
        if (!texture) return NULL;
    } else if (!texture || texture->GetFormat() != TF_RGBA_8888 || texture->GetWidth() != (unsigned)w ||
               texture->GetHeight() != (unsigned)h) {
        if ((unsigned)w > UINT32_MAX / 4 / (unsigned)h) return NULL;
        void *pixels = calloc((size_t)w * h, 4);
        if (!pixels) return NULL;
        texture = RQTexture::Create(TF_RGBA_8888, w, h, false);
        if (texture) {
            texture->SetWrap(WM_Repeat, WM_Repeat);
            texture->UploadMip(0, pixels);
        }
        free(pixels);
        if (!texture) return NULL;
    }
    RQTexture::CopyFromBackBuffer(texture, rect);
    return texture;
}

static void Quad(RQTexture *texture, const LibrwRasterQuad *q)
{
    // The state tracker keeps the depth test on and disables it with the compare function.
    RQTexture *old = RQTexture::GetSelected(0);
    texture->Select(0);
    RQ_QueueState(rqEnableDepthWrite, 0u);
    RQ_QueueState(rqEnableDepthRead, 0u);
    RQ_QueueState(rqEnableBlend, q->opaque ? 0u : 1u);
    if (!q->opaque) RQ_QueueState(rqBlendFunc, unsigned(RBF_SrcAlpha), unsigned(RBF_InvSrcAlpha));
    PortScreenQuad(q);
    if (old && old != texture) old->Select(0);
    RQ_QueueState(rqEnableDepthRead, 1u);
    PortRestoreRasterState(true);
}

RwBool PortBindDisplay(const LibrwDevice *device)
{
    const LibrwDisplay display = {Window, PortInitIm2D, Open, PortRendererClose, _rwOpenGLSetInitialRenderState,
                                  _rwOpenGLRenderStateClose, PortShowRaster, Clear, Copy, Quad};
    return LibrwBindDisplay(device, &display);
}
