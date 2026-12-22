// Rasters: rw::Raster with the game's pixel layouts, on a librw driver that uploads through the bound device.
#include "native.h"
#include "raster.h"
extern "C" {
#include "../librw/display_internal.h"
}
#include <cstring>

namespace {
rw::int32 recordOffset;
struct Record {
    LibrwRasterState data;
    PortTexture *borrowed; // The render target's own color texture.
};
Record &record(const RwRaster *r) { return *PLUGINOFFSET(Record, const_cast<RwRaster *>(r), recordOffset); }
const LibrwRasterBackend &gpu() { return LibrwActiveDevice()->raster; }

void *attach(void *object, rw::int32 offset, rw::int32 size)
{
    memset(static_cast<char *>(object) + offset, 0, size);
    return object;
}
void *release(void *object, rw::int32, rw::int32)
{
    RwRaster *r = static_cast<RwRaster *>(object);
    RwDevice &driver = RWSRCGLOBAL(dOpenDevice);
    RwRaster *bound = NULL;
    if (driver.fpRenderStateGet && driver.fpRenderStateGet(rwRENDERSTATETEXTURERASTER, &bound) && bound == r)
        driver.fpRenderStateSet(rwRENDERSTATETEXTURERASTER, NULL);
    LibrwRasterSetTexture(r, NULL);
    if (record(r).data.rt) gpu().deleteTarget(record(r).data.rt);
    if (r->originalPixels != r->cpPixels) rwFree(r->originalPixels);
    rwFree(r->cpPixels);
    rwFree(r->palette);
    return object;
}

rw::Raster *fail(RwInt32 code)
{
    native::error(code);
    return NULL;
}
bool palettized(const RwRaster *r) { return RwRasterGetFormat(r) & (rwRASTERFORMATPAL4 | rwRASTERFORMATPAL8); }

// The format and depth PC gives a raster of this type.
bool choose(RwRaster *r)
{
    const RwInt32 pixel = r->cFormat & rwRASTERFORMATPIXELFORMATMASK;
    switch (r->cType) {
    case rwRASTERTYPETEXTURE:
        if (palettized(r)) {
            if (pixel && pixel != rwRASTERFORMAT888 && pixel != rwRASTERFORMAT8888) return false;
            r->cFormat = (r->cFormat & ~rwRASTERFORMATPAL4) | rwRASTERFORMATPAL8;
            if (!pixel) r->cFormat |= rwRASTERFORMAT8888;
            r->depth = 8;
            return true;
        }
        switch (pixel) {
        case rwRASTERFORMATDEFAULT: r->cFormat |= rwRASTERFORMAT8888; // Falls through.
        case rwRASTERFORMAT888: case rwRASTERFORMAT8888: r->depth = 32; return true;
        case rwRASTERFORMAT1555: case rwRASTERFORMAT4444: case rwRASTERFORMAT565: case rwRASTERFORMAT555:
            r->depth = 16;
            return true;
        case rwRASTERFORMATLUM8: r->depth = 8; return true;
        }
        return false;
    case rwRASTERTYPECAMERATEXTURE:
        if (!r->cFormat) r->cFormat = rwRASTERFORMAT888;
        r->depth = 32;
        return r->cFormat == rwRASTERFORMAT888 || r->cFormat == rwRASTERFORMAT8888;
    case rwRASTERTYPENORMAL: case rwRASTERTYPECAMERA:
        if (r->cFormat && r->cFormat != rwRASTERFORMAT8888) return false;
        r->cFormat = rwRASTERFORMAT8888;
        r->depth = 32;
        return true;
    case rwRASTERTYPEZBUFFER:
        r->depth = gpu().zDepth;
        r->cFormat = r->depth == 16 ? rwRASTERFORMAT16 : r->depth == 24 ? rwRASTERFORMAT24 : rwRASTERFORMAT32;
        return true;
    }
    return false;
}

bool allocate(RwRaster *r)
{
    if (!choose(r)) return fail(E_RW_INVRASTERFORMAT);
    record(r).data.alpha = rw::Raster::formatHasAlpha(r->cFormat);
    r->stride = r->width * (r->depth / 8);
    if (!r->width || !r->height) r->cFlags = rwRASTERDONTALLOCATE;
    if (r->cType == rwRASTERTYPEZBUFFER || (r->cFlags & rwRASTERDONTALLOCATE)) return true;
    if (palettized(r)) r->palette = static_cast<RwUInt8 *>(rwMalloc(256 * 4, rw::MEMDUR_EVENT | rwID_RASTERMODULE));
    if (r->cType == rwRASTERTYPECAMERATEXTURE) {
        record(r).data.rt = gpu().createTarget(r->width, r->height, &record(r).borrowed);
        record(r).data.tex = record(r).borrowed;
        return record(r).data.rt != NULL;
    }
    return true;
}
rw::Raster *create(rw::Raster *raster)
{
    if (allocate(game(raster))) return raster;
    raster->destroy();
    return NULL;
}

// Every level on the GPU is RGBA. The raster keeps the game's own base level.
bool upload(RwRaster *r)
{
    int w = r->width, h = r->height, level = record(r).data.lockedMipLevel;
    const int format = RwRasterGetFormat(r);
    RwRGBA *rgba = static_cast<RwRGBA *>(rwMalloc(size_t(w) * h * 4, rw::MEMDUR_FUNCTION | rwID_RASTERMODULE));
    if (!rgba) return fail(E_RW_NOMEM);
    native::readRGBA(r, rgba, w, h, w * 4);
    for (;;) {
        PortTexture *texture = gpu().upload(record(r).data.tex, r->originalWidth, r->originalHeight,
                                            (format & (rwRASTERFORMATMIPMAP | rwRASTERFORMATAUTOMIPMAP)) != 0, level, rgba);
        if (texture) LibrwRasterSetTexture(r, texture);
        if (!texture || record(r).data.lockedMipLevel || !(format & rwRASTERFORMATAUTOMIPMAP) || (w == 1 && h == 1)) break;
        const int nextW = w > 1 ? w / 2 : 1, nextH = h > 1 ? h / 2 : 1;
        for (int y = 0; y < nextH; ++y)
            for (int x = 0; x < nextW; ++x) {
                const RwUInt8 *a = &rgba[y * 2 * w + 2 * x].red, *b = a + (h > 1 ? 4 * w : 0);
                const int right = w > 1 ? 4 : 0;
                for (int c = 0; c < 4; ++c)
                    (&rgba[y * nextW + x].red)[c] = (a[c] + a[c + right] + b[c] + b[c + right] + 2) >> 2;
            }
        w = nextW;
        h = nextH;
        ++level;
    }
    rwFree(rgba);
    return record(r).data.tex != NULL;
}

rw::uint8 *lock(rw::Raster *raster, rw::int32 level, rw::int32 mode)
{
    RwRaster *r = game(raster);
    if ((r->privateFlags & rwRASTERPIXELLOCKED) || r->cType == rwRASTERTYPEZBUFFER || !((r->width | r->height) >> level))
        return NULL;
    const int w = r->width >> level ? r->width >> level : 1, h = r->height >> level ? r->height >> level : 1;
    const int stride = w * (r->depth / 8);
    RwUInt8 *pixels = level ? NULL : r->cpPixels;
    if (!pixels && !(pixels = static_cast<RwUInt8 *>(rwMalloc(size_t(stride) * h, rw::MEMDUR_EVENT | rwID_RASTERMODULE))))
        return NULL;
    if (r->cType == rwRASTERTYPECAMERA)
        for (int y = 0; y < h; ++y) {
            RwUInt8 *row = pixels + size_t(y) * stride;
            gpu().readRow(h - y - 1, w, row);
            for (int x = 0; x < w; ++x, row += 4) {
                const RwUInt8 red = row[0];
                row[0] = row[2];
                row[2] = red;
            }
        }
    r->originalPixels = r->cpPixels;
    r->originalWidth = r->width;
    r->originalHeight = r->height;
    r->originalStride = level ? r->stride : stride;
    record(r).data.lockedMipLevel = level;
    r->width = w;
    r->height = h;
    r->stride = stride;
    r->cpPixels = pixels;
    if (mode & rwRASTERLOCKREAD) r->privateFlags |= rwRASTERPIXELLOCKEDREAD;
    if (mode & rwRASTERLOCKWRITE) r->privateFlags |= rwRASTERPIXELLOCKEDWRITE;
    return pixels;
}
void unlock(rw::Raster *raster, rw::int32)
{
    RwRaster *r = game(raster);
    if (!(r->privateFlags & rwRASTERPIXELLOCKED)) return;
    if (r->cType == rwRASTERTYPECAMERA) gpu().restoreViewport(r->width, r->height);
    else if (r->privateFlags & rwRASTERPIXELLOCKEDWRITE) upload(r);
    r->privateFlags &= ~rwRASTERPIXELLOCKED;
    // A texture keeps its base level, which the game reads back.
    if (record(r).data.lockedMipLevel || r->cType != rwRASTERTYPETEXTURE) {
        rwFree(r->cpPixels);
        r->cpPixels = record(r).data.lockedMipLevel ? r->originalPixels : NULL;
    }
    r->originalPixels = NULL;
    record(r).data.lockedMipLevel = 0;
    r->width = r->originalWidth;
    r->height = r->originalHeight;
    r->stride = r->originalStride;
}
rw::uint8 *lockPalette(rw::Raster *raster, rw::int32 mode)
{
    RwRaster *r = game(raster);
    if (r->palette) r->privateFlags |= mode & rwRASTERLOCKWRITE ? rwRASTERPALETTELOCKED : rwRASTERPALETTELOCKEDREAD;
    return r->palette;
}
void unlockPalette(rw::Raster *raster) { raster->privateFlags &= ~rwRASTERPALETTELOCKED; }
rw::int32 numLevels(rw::Raster *r)
{
    return r->format & rw::Raster::MIPMAP ? rw::Raster::calculateNumLevels(r->width, r->height) : 1;
}

RwRGBA color(const RwImage *image, int x, int y)
{
    const RwUInt8 *row = image->cpPixels + size_t(y) * image->stride;
    if (image->palette) return image->palette[row[x]];
    const RwUInt8 *p = row + x * image->bytesPerPixel;
    const RwRGBA c = {p[0], p[1], p[2], RwUInt8(image->bytesPerPixel == 4 ? p[3] : 255)};
    return c;
}
rw::bool32 findFormat(rw::Image *source, rw::int32 type, rw::int32 *width, rw::int32 *height, rw::int32 *depth,
                      rw::int32 *format)
{
    RwRaster r = {};
    r.cType = type & rwRASTERTYPEMASK;
    r.cFormat = type & rwRASTERFORMATMASK;
    const RwImage *image = game(source);
    r.width = image->width;
    r.height = image->height;
    if (r.cType == rwRASTERTYPETEXTURE) {
        for (r.width = 1; r.width <= image->width / 2 && r.width < 2048;) r.width *= 2;
        for (r.height = 1; r.height <= image->height / 2 && r.height < 2048;) r.height *= 2;
        r.cFormat = (r.cFormat & (rwRASTERFORMATMIPMAP | rwRASTERFORMATAUTOMIPMAP)) | rwRASTERFORMAT888;
        for (int i = 0; i < image->width * image->height; ++i)
            if (color(image, i % image->width, i / image->width).alpha != 255) {
                r.cFormat = (r.cFormat & ~rwRASTERFORMATPIXELFORMATMASK) | rwRASTERFORMAT8888;
                break;
            }
    }
    if (!choose(&r)) return FALSE;
    *width = r.width;
    *height = r.height;
    *depth = r.depth;
    *format = r.cFormat | r.cType;
    return TRUE;
}

rw::bool32 fromImage(rw::Raster *raster, rw::Image *source)
{
    RwRaster *r = game(raster);
    RwImage *image = game(source);
    const bool scale = r->width != image->width || r->height != image->height;
    if (scale && !(image = native::resample(image, r->width, r->height))) return FALSE;
    const bool locked = r->privateFlags & rwRASTERPIXELLOCKEDWRITE;
    const bool ok = locked || raster->lock(0, rw::Raster::LOCKWRITE | rw::Raster::LOCKNOFETCH);
    if (ok) {
        if (r->palette && image->palette) {
            memcpy(r->palette, image->palette, size_t(4) << image->depth);
            for (int y = 0; y < r->height; ++y)
                memcpy(r->cpPixels + size_t(y) * r->stride, image->cpPixels + size_t(y) * image->stride, r->width);
        } else if (r->palette) {
            rw::ColorQuant quant;
            quant.init();
            quant.addImage(lib(image));
            memset(r->palette, 0, 256 * 4);
            quant.makePalette(256, reinterpret_cast<rw::RGBA *>(r->palette));
            quant.matchImage(r->cpPixels, r->stride, lib(image));
            quant.destroy();
        } else
            for (int y = 0; y < r->height; ++y)
                for (int x = 0; x < r->width; ++x) {
                    RwRGBA c = color(image, x, y);
                    const RwUInt32 pixel = RwRGBAToPixel(&c, RwRasterGetFormat(r));
                    memcpy(r->cpPixels + size_t(y) * r->stride + x * (r->depth / 8), &pixel, r->depth / 8);
                }
        if (!locked) raster->unlock(0);
    }
    if (scale) lib(image)->destroy();
    return ok;
}
rw::Image *toImage(rw::Raster *raster)
{
    rw::Image *image = rw::Image::create(raster->width, raster->height, 32);
    image->allocate();
    if (RwImageSetFromRaster(game(image), game(raster))) return image;
    image->destroy();
    return NULL;
}

bool plain(const RwRaster *r) { return RwRasterGetFormat(r) == rwRASTERFORMAT888 || RwRasterGetFormat(r) == rwRASTERFORMAT8888; }

// Copy the frame buffer into the texture on top of the raster stack.
rw::bool32 renderFast(rw::Raster *raster, rw::int32, rw::int32)
{
    RwRaster *from = game(raster), *to = game(rw::Raster::getCurrentContext());
    if (!to || from->cType != rwRASTERTYPECAMERA || !plain(from) || !plain(to) || to->cpPixels) return FALSE;
    const int w = from->width < to->width ? from->width : to->width, h = from->height < to->height ? from->height : to->height;
    const RwInt32 area[8] = {0, from->height - h, w, from->height, 0, h, w, 0};
    PortTexture *texture = LibrwActiveDisplay()->copy(record(to).data.rt, record(to).data.tex, to->width, to->height, area);
    if (texture) LibrwRasterSetTexture(to, texture);
    return texture != NULL;
}
void show(rw::Raster *raster, rw::uint32 flags) { LibrwActiveDisplay()->show(raster, NULL, flags); }
}

void native::readRGBA(const RwRaster *r, RwRGBA *out, int width, int height, int stride)
{
    const RwInt32 format = RwRasterGetFormat(r);
    const int bytes = r->depth / 8;
    for (int y = 0; y < height; ++y) {
        const RwUInt8 *in = r->cpPixels + size_t(y) * r->stride;
        RwRGBA *row = reinterpret_cast<RwRGBA *>(reinterpret_cast<RwUInt8 *>(out) + size_t(y) * stride);
        for (int x = 0; x < width; ++x) {
            if (r->palette) {
                memcpy(&row[x], r->palette + 4 * in[x], 4);
                if ((format & rwRASTERFORMATPIXELFORMATMASK) == rwRASTERFORMAT888) row[x].alpha = 255;
                continue;
            }
            RwUInt32 pixel = 0;
            memcpy(&pixel, in + x * bytes, bytes);
            RwRGBASetFromPixel(&row[x], pixel, format);
        }
    }
}

void native::registerRasters() { recordOffset = rw::Raster::registerPlugin(sizeof(Record), 0x1000F, attach, release, NULL); }
void native::bindRasters()
{
    rw::Driver &driver = *rw::engine->driver[rw::platform];
    driver.rasterCreate = create;
    driver.rasterLock = lock;
    driver.rasterUnlock = unlock;
    driver.rasterLockPalette = lockPalette;
    driver.rasterUnlockPalette = unlockPalette;
    driver.rasterNumLevels = numLevels;
    driver.imageFindRasterFormat = findFormat;
    driver.rasterFromImage = fromImage;
    driver.rasterToImage = toImage;
    rw::engine->device.showRaster = show;
    rw::engine->device.rasterRenderFast = renderFast;
}

NATIVE LibrwRasterState *LibrwRasterData(const RwRaster *r) { return r ? &record(r).data : NULL; }
NATIVE void LibrwRasterSetTexture(RwRaster *r, PortTexture *texture)
{
    PortTexture *old = record(r).data.tex;
    record(r).data.tex = texture;
    if (old && old != texture && old != record(r).borrowed) gpu().deleteTexture(old);
}
NATIVE RwBool LibrwRasterKeepBase(RwRaster *r, const void *pixels, size_t bytes)
{
    if (!r->cpPixels) r->cpPixels = static_cast<RwUInt8 *>(rwMalloc(bytes, rw::MEMDUR_EVENT | rwID_RASTERMODULE));
    if (r->cpPixels) memcpy(r->cpPixels, pixels, bytes);
    return r->cpPixels != NULL;
}

NATIVE RwRaster *RwRasterCreate(RwInt32 width, RwInt32 height, RwInt32 depth, RwInt32 flags)
{
    return game(rw::Raster::create(width, height, depth, flags));
}
NATIVE RwBool RwRasterDestroy(RwRaster *r)
{
    lib(r)->destroy();
    return TRUE;
}
NATIVE RwUInt8 *RwRasterLock(RwRaster *r, RwUInt8 level, RwInt32 mode) { return lib(r)->lock(level, mode); }
NATIVE RwRaster *RwRasterUnlock(RwRaster *r)
{
    lib(r)->unlock(record(r).data.lockedMipLevel);
    return r;
}
NATIVE RwUInt8 *RwRasterLockPalette(RwRaster *r, RwInt32 mode) { return lib(r)->lockPalette(mode); }
NATIVE RwRaster *RwRasterUnlockPalette(RwRaster *r)
{
    lib(r)->unlockPalette();
    return r;
}
NATIVE RwInt32 RwRasterGetNumLevels(RwRaster *r) { return lib(r)->getNumLevels(); }
NATIVE RwRaster *RwRasterPushContext(RwRaster *r) { return game(rw::Raster::pushContext(lib(r))); }
NATIVE RwRaster *RwRasterPopContext(void) { return game(rw::Raster::popContext()); }
NATIVE RwRaster *RwRasterRenderFast(RwRaster *r, RwInt32 x, RwInt32 y) { return lib(r)->renderFast(x, y) ? r : NULL; }
NATIVE RwRaster *RwRasterShowRaster(RwRaster *r, void *, RwUInt32 flags)
{
    lib(r)->show(flags);
    return r;
}
NATIVE RwRaster *RwRasterSetFromImage(RwRaster *r, RwImage *image) { return game(lib(r)->setFromImage(lib(image))); }

// Pixels in memory are BGRA words or little-endian 16-bit colors.
NATIVE RwUInt32 RwRGBAToPixel(RwRGBA *c, RwInt32 format)
{
    const RwUInt32 r = c->red, g = c->green, b = c->blue, a = c->alpha;
    switch (format & rwRASTERFORMATPIXELFORMATMASK) {
    case rwRASTERFORMATDEFAULT: case rwRASTERFORMAT8888: return a << 24 | r << 16 | g << 8 | b;
    case rwRASTERFORMAT888: return 0xff000000u | r << 16 | g << 8 | b;
    case rwRASTERFORMAT1555: return (a >> 7) << 15 | (r >> 3) << 10 | (g >> 3) << 5 | b >> 3;
    case rwRASTERFORMAT555: return (r >> 3) << 10 | (g >> 3) << 5 | b >> 3;
    case rwRASTERFORMAT565: return (r >> 3) << 11 | (g >> 2) << 5 | b >> 3;
    case rwRASTERFORMAT4444: return (a >> 4) << 12 | (r >> 4) << 8 | (g >> 4) << 4 | b >> 4;
    case rwRASTERFORMATLUM8: return (r * 30 + g * 59 + b * 11) / 100 * a / 255;
    }
    return 0;
}
NATIVE RwRGBA *RwRGBASetFromPixel(RwRGBA *out, RwUInt32 p, RwInt32 format)
{
    RwRGBA c = {RwUInt8(p >> 16), RwUInt8(p >> 8), RwUInt8(p), RwUInt8(p >> 24)};
    switch (format & rwRASTERFORMATPIXELFORMATMASK) {
    case rwRASTERFORMAT1555: case rwRASTERFORMAT555:
        c.red = (p >> 7) & 248;
        c.green = (p >> 2) & 248;
        c.blue = p << 3;
        c.alpha = (format & rwRASTERFORMATPIXELFORMATMASK) == rwRASTERFORMAT555 || (p & 0x8000) ? 255 : 0;
        break;
    case rwRASTERFORMAT565:
        c.red = (p >> 8) & 248;
        c.green = (p >> 3) & 252;
        c.blue = p << 3;
        c.alpha = 255;
        break;
    case rwRASTERFORMAT4444:
        c.red = (p >> 4) & 240;
        c.green = p & 240;
        c.blue = p << 4;
        c.alpha = p >> 12 == 15 ? 255 : (p >> 8) & 240;
        break;
    case rwRASTERFORMATLUM8: c.red = c.green = c.blue = p; c.alpha = 255; break;
    case rwRASTERFORMAT888: c.alpha = 255; break;
    }
    *out = c;
    return out;
}
