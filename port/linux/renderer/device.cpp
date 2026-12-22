// Device, target, view and texture callbacks for the CPU reader. Matrices and clears go
// straight to the queue: do not add gl2toes2 calls here. The three left are listed below.
#include "device_abi.h"
#include "skin_backend.h"
#include "matfx_backend.h"
#include "RWMBR/SDK/driver/mbr/baintogl.h"
#include "RWMBR/SDK/driver/mbr/barstate.h"
#include "RWMBR/SDK/gl2toes2/emuinternal.h"
#include "RWMBR/SDK/rq/RQMatrix.h"
#include "RWMBR/SDK/rq/RQRenderTarget.h"
#include "RWMBR/SDK/rq/RQTexture.h"
#include "RWMBR/SDK/rq/RenderQueue.h"
#include "RWMBR/SDK/world/pipe/p2/mbr/nodeOpenGLAtomicAllInOne.h"
#include "RWMBR/SDK/world/pipe/p2/mbr/nodeOpenGLWorldSectorAllInOne.h"
#include <cstring>

#define GL_UNSIGNED_BYTE 0x1401
#define GL_RGBA 0x1908

// Scales to the alternate back buffer that present.cpp swaps.
void emu_glViewport(GLint x, GLint y, GLint width, GLint height);
// Resolves the alternate back buffer and waits for the queue.
void emu_glReadPixels(GLint x, GLint y, GLint width, GLint height, GLenum format, GLenum type, GLvoid *pixels);
// The shaders' fog and environment map origin.
void emu_SetCameraPosition(GLfloat *position);

RwUInt32 RwOpenGLGetStencilClear();
RwBool PortBindDisplay(const LibrwDevice *device);

namespace {
RQMatrix Load(const RwReal *values)
{
    RQMatrix m;
    memcpy(m.arr, values, sizeof(m.arr));
    return m;
}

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
    emu_glReadPixels(0, y, width, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    return TRUE;
}

void RestoreViewport(RwInt32 width, RwInt32 height)
{
    emu_glViewport(0, 0, width, height);
    // Pixel coordinates from the bottom left, depth -1 to 1.
    *GetCurrentProjectionMatrix() = RQMatrix(2.0f / width, 0.0f, 0.0f, 0.0f, 0.0f, 2.0f / height, 0.0f, 0.0f,
                                             0.0f, 0.0f, -1.0f, 0.0f, -1.0f, -1.0f, 0.0f, 1.0f);
    *GetCurrentViewMatrix() = RQMatrix::Identity;
    *GetCurrentObjectMatrix() = RQMatrix::Identity;
}

void SelectTarget(RQRenderTarget *target, RwInt32 width, RwInt32 height)
{
    RQRenderTarget::Select(target, false);
    if (width > 0) RQRenderTarget::Viewport(0, 0, width, height);
}

void ApplyView(const LibrwView *view)
{
    RQMatrix projection;
    if (view->inverted) {
        // Camera textures hold their first row at the top, so the front faces turn too.
        projection.Scale3D(1.0f, -1.0f, 1.0f);
        RQ_QueueState(rqSetWindingOrder, unsigned(WO_CW));
    }
    projection.Translate3D(view->shiftX, view->shiftY, 0.0f);
    projection *= Load(view->projection);
    *GetCurrentProjectionMatrix() = projection;
    *GetCurrentViewMatrix() = Load(view->view);
    *GetCurrentObjectMatrix() = RQMatrix::Identity;
    GLfloat eye[] = {view->eye[0], view->eye[1], view->eye[2]};
    emu_SetCameraPosition(eye);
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
    if (mask & rwCAMERACLEARZ) _rwOpenGLGetRenderState(rwRENDERSTATEZWRITEENABLE, &depthWrite);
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
    device.driver.fpRenderStateSet = _rwOpenGLSetRenderState;
    device.driver.fpRenderStateGet = _rwOpenGLGetRenderState;
    // Compatibility raster depth, independent of the actual GPU depth attachment.
    device.raster.zDepth = 16;
    device.raster.createTarget = CreateTarget;
    device.raster.deleteTarget = DeleteTarget;
    device.raster.deleteTexture = DeleteTexture;
    device.raster.upload = UploadPixels;
    device.raster.readRow = ReadRow;
    device.raster.restoreViewport = RestoreViewport;
    device.raster.uploadNative = UploadNative;
    device.atomic = RxNodeDefinitionGetOpenGLAtomicAllInOne();
    device.sector = RxNodeDefinitionGetOpenGLWorldSectorAllInOne();
    device.camera.selected = RQRenderTarget::GetSelectedTarget;
    device.camera.select = SelectTarget;
    device.camera.view = ApplyView;
    device.camera.resetWinding = ResetWinding;
    device.camera.clear = Clear;
    return PortBindDisplay(&device) && LibrwBindSkinBackend(LibrwSkinConfigureOpenGLNode) &&
           LibrwBindMatFXBackend(LibrwMatFXConfigureNode);
}

#ifdef GTASA_RWVK_STATES
extern "C" void PortLibrwTextureAniso(RwRaster *raster, int level)
{
    RQTexture *texture = raster && RQHasCap(RQC_Aniso) ? LibrwRasterData(raster)->tex : NULL;
    if (texture) texture->SetAniso(level >= 4 ? AM_High : level >= 2 ? AM_Normal : AM_Disabled);
}
#endif
