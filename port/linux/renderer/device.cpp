// What librw's device does with this renderer: targets, views, textures, pipelines and Im3D.
#include "device_abi.h"
#include "mesh_pipe.h"
#include "render_state.h"
#include "vkrenderer.h"
#include <cstddef>
#include <cstring>

void PortBindDisplay(LibrwDevice &);

namespace {
RwvkTarget *CreateTarget(RwInt32 width, RwInt32 height, RwvkTexture **borrowed)
{
    RwvkTarget *target = rwvkCreateTarget(width, height);
    *borrowed = &target->color;
    return target;
}

RwvkTexture *CreateTexture(RwvkTextureFormat format, unsigned width, unsigned height, bool mips)
{
    RwvkTexture *texture = rwvkCreateTexture(format, width, height, mips);
    rwvkSetWrap(texture, true, true);
    return texture;
}

RwvkTexture *UploadPixels(RwvkTexture *texture, RwInt32 width, RwInt32 height, RwBool mips, RwUInt8 level,
                          const RwRGBA *rgba)
{
    if (!texture || texture->format != RWVK_RGBA8 || texture->width != unsigned(width) || texture->height != unsigned(height))
        texture = CreateTexture(RWVK_RGBA8, width, height, mips);
    rwvkUploadMip(texture, level, rgba);
    return texture;
}

RwvkTexture *UploadNative(RwvkTexture *texture, const LibrwNativeMip *mip)
{
    RwvkTextureFormat format;
    switch (mip->format) {
    case LIBRW_RGBA8: format = RWVK_RGBA8; break;
    case LIBRW_DXT1: format = RWVK_DXT1; break;
    case LIBRW_DXT1A: format = RWVK_DXT1A; break;
    case LIBRW_DXT3: format = RWVK_DXT3; break;
    case LIBRW_DXT5: format = RWVK_DXT5; break;
    default: return NULL;
    }
    if (rwvkTextureBytes(format, mip->width, mip->height) != mip->bytes) return NULL;
    if (!mip->level)
        texture = CreateTexture(format, mip->width, mip->height, mip->levels > 1);
    else if (!texture || texture->format != format || (texture->width >> mip->level ? texture->width >> mip->level : 1) != mip->width ||
             (texture->height >> mip->level ? texture->height >> mip->level : 1) != mip->height)
        return NULL;
    rwvkUploadMip(texture, mip->level, mip->pixels);
    if (mip->level + 1 == mip->levels) rwvkSetFilter(texture, mip->levels == 1 ? RWVK_BASE_LEVEL : RWVK_LINEAR_LEVELS);
    return texture;
}

RwBool ReadRow(RwInt32 y, RwInt32 width, RwUInt8 *pixels)
{
    rwvkReadTarget(0, y, width, 1, pixels);
    return TRUE;
}

void RestoreViewport(RwInt32 width, RwInt32 height)
{
    rwvkSetViewport(0, 0, width, height);
    // Pixel coordinates from the bottom left, depth -1 to 1.
    const float projection[16] = {2.0f / width, 0, 0, 0, 0, 2.0f / height, 0, 0, 0, 0, -1, 0, -1, -1, 0, 1};
    static const float view[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    PortSetView(projection, view);
}

void SelectTarget(RwvkTarget *target, RwInt32 width, RwInt32 height)
{
    rwvkSelectTarget(target);
    if (width > 0) rwvkSetViewport(0, 0, width, height);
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
    if (view->inverted) rwvkState(RWVK_WINDING, 1);
    PortSetView(projection, view->view);
}

void ResetWinding() { rwvkState(RWVK_WINDING, 0); }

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
        flags |= RWVK_CLEAR_COLOR;
    }
    if (mask & rwCAMERACLEARZ) flags |= RWVK_CLEAR_DEPTH;
    // D3D9 clears the stencil with the depth.
    if (mask & (rwCAMERACLEARSTENCIL | rwCAMERACLEARZ)) flags |= RWVK_CLEAR_STENCIL;
    if (!flags) return;

    // Clears ignore the stencil test, not the depth write mask.
    RwBool depthWrite = TRUE;
    if (mask & rwCAMERACLEARZ) PortGetRenderState(rwRENDERSTATEZWRITEENABLE, &depthWrite);
    const int stencil = RwOpenGLGetStencilClear();
    if (!depthWrite) rwvkState(RWVK_DEPTH_WRITE, TRUE);
    const RwvkClearRect rect = clip ? RwvkClearRect{clip->x, clip->y, clip->w, clip->h} : RwvkClearRect();
    rwvkClear(flags, rgba, 1.0f, stencil, clip ? &rect : NULL);
    if (!depthWrite) rwvkState(RWVK_DEPTH_WRITE, FALSE);
}

// The game's colours are ARGB words.
void Draw3D(RwUInt32 primitive, const RwIm3DVertex *vertices, RwUInt32 count, const RwUInt16 *indices,
            RwUInt32 numIndices, const RwMatrix *world, RwUInt32 flags)
{
    RwvkMeshLayout layout = {};
    layout.stride = sizeof(RwIm3DVertex);
    PortSetInput(layout, RWVK_IN_POSITION, VK_FORMAT_R32G32B32_SFLOAT, offsetof(RwIm3DVertex, objVertex));
    PortSetInput(layout, RWVK_IN_COLOR, VK_FORMAT_B8G8R8A8_UNORM, offsetof(RwIm3DVertex, color));
    if (flags & rwIM3D_VERTEXUV)
        PortSetInput(layout, RWVK_IN_TEXCOORD0, VK_FORMAT_R32G32_SFLOAT, offsetof(RwIm3DVertex, u));
    PortSetState(rwRENDERSTATEVERTEXALPHAENABLE, !(flags & rwIM3D_ALLOPAQUE));
    if (world) PortSetWorld(world);
    PortDrawVertices(primitive, vertices, count, indices, numIndices, layout);
    if (world) PortSetWorld(NULL);
}
} // namespace

void PortBindLibrwDevice(rwFnFopen openFile)
{
    LibrwDevice device = {};
    device.driver.gammaCorrection = 1.0f;
    device.driver.zBufferNear = 0.0f;
    device.driver.zBufferFar = 1.0f;
    device.driver.fpRenderStateSet = PortSetRenderState;
    device.driver.fpRenderStateGet = PortGetRenderState;
    // Compatibility raster depth, independent of the actual GPU depth attachment.
    device.raster.zDepth = 16;
    device.raster.createTarget = CreateTarget;
    device.raster.deleteTarget = rwvkDeleteTarget;
    device.raster.deleteTexture = rwvkDeleteTexture;
    device.raster.upload = UploadPixels;
    device.raster.readRow = ReadRow;
    device.raster.restoreViewport = RestoreViewport;
    device.raster.uploadNative = UploadNative;
    device.atomic = PortDefaultPipe();
    device.skin = PortSkinPipe();
    device.matFX = PortMatFXPipe();
    device.draw3D = Draw3D;
    device.camera.selected = rwvkSelectedTarget;
    device.camera.select = SelectTarget;
    device.camera.view = ApplyView;
    device.camera.resetWinding = ResetWinding;
    device.camera.clear = Clear;
    PortBindDisplay(device);
    LibrwBindDevice(&device, openFile);
}

extern "C" void PortLibrwTextureAniso(RwRaster *raster, int level)
{
    RwvkTexture *texture = raster ? LibrwRasterData(raster)->tex : NULL;
    if (texture) rwvkSetAniso(texture, level >= 4 ? RWVK_ANISO_4 : level >= 2 ? RWVK_ANISO_2 : RWVK_ANISO_OFF);
}
