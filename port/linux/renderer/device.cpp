// Device, target, view and texture callbacks for the CPU reader.
#include "device_abi.h"
#include "skin_backend.h"
#include "matfx_backend.h"
#include "RWMBR/SDK/driver/mbr/baintogl.h"
#include "mesh_pipe.h"
#include "render_state.h"
#include "stream.h"
#include "RWMBR/SDK/rq/RQRenderTarget.h"
#include "RWMBR/SDK/rq/RQTexture.h"
#include "RWMBR/SDK/rq/RenderQueue.h"
#include <cstring>

RwBool PortBindDisplay(const LibrwDevice *device);

// RGBA rows of the selected target, from the bottom one. The queue has run before and after.
void PortReadPixels(RwInt32 x, RwInt32 y, RwInt32 width, RwInt32 height, void *pixels)
{
    renderQueue->Flush();
    const RwvkReadback read = {pixels, unsigned(x), unsigned(y), unsigned(width), unsigned(height)};
    if (!LibrwSend(RWVK_READBACK, read)) {
        renderQueue->QueueCommand(rqReadPixels);
        const RwInt32 area[4] = {x, y, width, height};
        renderQueue->QueueData(area, sizeof(area));
        renderQueue->QueueData(&pixels, sizeof(pixels));
        renderQueue->ApplyQueued();
    }
    renderQueue->Flush();
}

namespace {
RQTexture *CreateTexture(RQTextureFormat format, unsigned width, unsigned height, bool mips)
{
    RQTexture *texture = RQTexture::Create(format, width, height, mips);
    if (texture) texture->SetWrap(WM_Repeat, WM_Repeat);
    return texture;
}

RQRenderTarget *CreateTarget(RwInt32 width, RwInt32 height, RQTexture **borrowed)
{
    RQRenderTarget *target = RQRenderTarget::Create(width, height, TCT_RGB_565, TDT_LowAcc);
    if (target) *borrowed = target->GetTexture();
    return target;
}
void DeleteTarget(RQRenderTarget *target) { RQRenderTarget::Delete(target); }
void DeleteTexture(RQTexture *texture) { RQTexture::Delete(texture); }

RQTexture *UploadPixels(RQTexture *texture, RwInt32 width, RwInt32 height, RwBool mips, RwUInt8 level,
                        const RwRGBA *rgba)
{
    if (!texture || texture->GetFormat() != TF_RGBA_8888 || texture->GetWidth() != unsigned(width) ||
        texture->GetHeight() != unsigned(height))
        texture = CreateTexture(TF_RGBA_8888, width, height, mips);
    if (texture) texture->UploadMip(level, rgba);
    return texture;
}

RQTexture *UploadNative(RQTexture *texture, const LibrwNativeMip *mip)
{
    RQTextureFormat format;
    switch (mip->format) {
    case LIBRW_RGBA8: format = TF_RGBA_8888; break;
    case LIBRW_DXT1: format = TF_DXT1; break;
    case LIBRW_DXT1A: format = TF_DXT1A; break;
    case LIBRW_DXT3: format = TF_DXT3; break;
    case LIBRW_DXT5: format = TF_DXT5; break;
    default: return NULL;
    }
    if (RQTexture::GetTextureSize(mip->width, mip->height, format) != mip->bytes) return NULL;
    if (!mip->level) {
        texture = CreateTexture(format, mip->width, mip->height, mip->levels > 1);
        if (!texture) return NULL;
    } else if (!texture || texture->GetFormat() != format || texture->GetMipSize(mip->level) != mip->bytes)
        return NULL;
    // Both queues copy the borrowed level or flush before returning.
    texture->UploadMip(mip->level, mip->pixels);
    if (mip->level + 1 == mip->levels) texture->SetMipMode(mip->levels == 1 ? MM_None : MM_LinearLinear);
    return texture;
}

RwBool ReadRow(RwInt32 y, RwInt32 width, RwUInt8 *pixels)
{
    PortReadPixels(0, y, width, 1, pixels);
    return TRUE;
}

void RestoreViewport(RwInt32 width, RwInt32 height)
{
    RQRenderTarget::Viewport(0, 0, width, height);
    // Pixel coordinates from the bottom left, depth -1 to 1.
    const float projection[16] = {2.0f / width, 0, 0, 0, 0, 2.0f / height, 0, 0, 0, 0, -1, 0, -1, -1, 0, 1};
    static const float view[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    PortSetView(projection, view);
}

void SelectTarget(RQRenderTarget *target, RwInt32 width, RwInt32 height)
{
    RQRenderTarget::Select(target, false);
    if (width > 0) RQRenderTarget::Viewport(0, 0, width, height);
}

void ApplyView(const LibrwView *view)
{
    float projection[16];
    memcpy(projection, view->projection, sizeof(projection));
    for (int i = 0; i < 16; i += 4) {
        projection[i] += view->shiftX * projection[i + 3];
        projection[i + 1] += view->shiftY * projection[i + 3];
        if (view->inverted) projection[i + 1] = -projection[i + 1];
    }
    // Camera textures hold their first row at the top, so the front faces turn too.
    if (view->inverted) RQ_QueueState(rqSetWindingOrder, unsigned(WO_CW));
    PortSetView(projection, view->view);
}

void ResetWinding() { RQ_QueueState(rqSetWindingOrder, unsigned(WO_CCW)); }

void Clear(const RwRGBA *color, RwInt32 mask, const RwRect *clip)
{
    float rgba[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    unsigned flags = 0;
    if (mask & rwCAMERACLEARIMAGE) {
        const float scale = 1.0f / 255.0f;
        rgba[0] = color->red * scale;
        rgba[1] = color->green * scale;
        rgba[2] = color->blue * scale;
        rgba[3] = color->alpha * scale;
        flags |= CC_Color;
    }
    if (mask & rwCAMERACLEARZ) flags |= CC_Depth;
    // D3D9 clears the stencil with the depth.
    if (mask & (rwCAMERACLEARSTENCIL | rwCAMERACLEARZ)) flags |= CC_Stencil;
    if (!flags) return;

    // Clears ignore the stencil test, not the depth write mask.
    RwBool depthWrite = TRUE;
    if (mask & rwCAMERACLEARZ) PortGetRenderState(rwRENDERSTATEZWRITEENABLE, &depthWrite);
    const int stencil = RwOpenGLGetStencilClear();
    if (!depthWrite) RQ_QueueState(rqEnableDepthWrite, 1u);
    if (clip)
        RQRenderTarget::ClearRect(flags, rgba, 1.0f, stencil, clip->x, clip->y, clip->w, clip->h);
    else
        RQRenderTarget::Clear(flags, rgba, 1.0f, stencil);
    if (!depthWrite) RQ_QueueState(rqEnableDepthWrite, 0u);
}
} // namespace

extern "C" RwBool PortBindLibrwDevice()
{
    LibrwDevice device = {};
    // The reader installs the system, Im2D and Im3D entries.
    device.driver.gammaCorrection = 1.0f;
    device.driver.zBufferNear = 0.0f;
    device.driver.zBufferFar = 1.0f;
    device.driver.fpRenderStateSet = PortSetRenderState;
    device.driver.fpRenderStateGet = PortGetRenderState;
    // Compatibility raster depth, independent of the actual GPU depth attachment.
    device.raster.zDepth = 16;
    device.raster.createTarget = CreateTarget;
    device.raster.deleteTarget = DeleteTarget;
    device.raster.deleteTexture = DeleteTexture;
    device.raster.upload = UploadPixels;
    device.raster.readRow = ReadRow;
    device.raster.restoreViewport = RestoreViewport;
    device.raster.uploadNative = UploadNative;
    device.atomic = PortAtomicNode();
    device.sector = PortSectorNode();
    device.camera.selected = RQRenderTarget::GetSelectedTarget;
    device.camera.select = SelectTarget;
    device.camera.view = ApplyView;
    device.camera.resetWinding = ResetWinding;
    device.camera.clear = Clear;
    return PortBindDisplay(&device) && LibrwBindSkinBackend(PortConfigureSkinNode) &&
           LibrwBindMatFXBackend(LibrwMatFXConfigureNode);
}

#ifdef GTASA_RWVK_STATES
extern "C" void PortLibrwTextureAniso(RwRaster *raster, int level)
{
    RQTexture *texture = raster && RQHasCap(RQC_Aniso) ? LibrwRasterData(raster)->tex : NULL;
    if (texture) texture->SetAniso(level >= 4 ? AM_High : level >= 2 ? AM_Normal : AM_Disabled);
}
#endif
