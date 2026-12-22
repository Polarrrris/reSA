#include "raster_abi.h"
#include <string.h>

/* Game memory uses BGRX/BGRA words, little-endian 16-bit colors or byte
 * indices. The reader and the upload interface use RwRGBA channels. */
RASTER_ABI RwUInt32 RwRGBAToPixel(RwRGBA *color, RwInt32 format)
{
    RwUInt32 r = color->red, g = color->green, b = color->blue, a = color->alpha;
    switch (format & rwRASTERFORMATPIXELFORMATMASK) {
    case rwRASTERFORMATDEFAULT: case rwRASTERFORMAT8888: return a << 24 | r << 16 | g << 8 | b;
    case rwRASTERFORMAT888: return 0xff000000u | r << 16 | g << 8 | b;
    case rwRASTERFORMAT1555: return (a >> 7) << 15 | (r >> 3) << 10 | (g >> 3) << 5 | b >> 3;
    case rwRASTERFORMAT555: return (r >> 3) << 10 | (g >> 3) << 5 | b >> 3;
    case rwRASTERFORMAT565: return (r >> 3) << 11 | (g >> 2) << 5 | b >> 3;
    case rwRASTERFORMAT4444: return (a >> 4) << 12 | (r >> 4) << 8 | (g >> 4) << 4 | b >> 4;
    case rwRASTERFORMATLUM8: return ((r * 30 + g * 59 + b * 11) / 100) * a / 255;
    default: return 0;
    }
}

RASTER_ABI RwRGBA *RwRGBASetFromPixel(RwRGBA *out, RwUInt32 p, RwInt32 format)
{
    if (format & rwRASTERFORMATPAL8) {
        memcpy(out, &p, sizeof(p));
        return out;
    }
    RwInt32 pixel = format & rwRASTERFORMATPIXELFORMATMASK;
    switch (pixel) {
    case rwRASTERFORMAT1555: case rwRASTERFORMAT555:
        *out = (RwRGBA){(p >> 7) & 248, (p >> 2) & 248, p << 3,
                         pixel == rwRASTERFORMAT555 || (p & 0x8000) ? 255 : 0};
        break;
    case rwRASTERFORMAT565:
        *out = (RwRGBA){(p >> 8) & 248, (p >> 3) & 252, p << 3, 255};
        break;
    case rwRASTERFORMAT4444:
        *out = (RwRGBA){(p >> 4) & 240, p & 240, p << 4, (p >> 12) == 15 ? 255 : (p >> 8) & 240};
        break;
    case rwRASTERFORMATLUM8: *out = (RwRGBA){p, p, p, 255}; break;
    case rwRASTERFORMAT888: *out = (RwRGBA){p >> 16, p >> 8, p, 255}; break;
    default: *out = (RwRGBA){p >> 16, p >> 8, p, p >> 24}; break;
    }
    return out;
}

void LibrwRasterReadRGBA(const RwRaster *raster, RwRGBA *out, RwInt32 width, RwInt32 height, size_t stride)
{
    RwInt32 format = RwRasterGetFormat(raster);
    size_t bytes = raster->depth / 8;
    for (RwInt32 y = 0; y < height; ++y) {
        const RwUInt8 *row = raster->cpPixels + (size_t)y * raster->stride;
        RwRGBA *dst = (RwRGBA *)((RwUInt8 *)out + (size_t)y * stride);
        for (RwInt32 x = 0; x < width; ++x) {
            if (raster->palette) {
                dst[x] = ((const RwRGBA *)raster->palette)[row[x]];
                if ((format & rwRASTERFORMATPIXELFORMATMASK) == rwRASTERFORMAT888) dst[x].alpha = 255;
            } else {
                RwUInt32 value = 0;
                memcpy(&value, row + x * bytes, bytes);
                RwRGBASetFromPixel(&dst[x], value, format);
            }
        }
    }
}

static RwBool validImage(const RwImage *image)
{
    if (!image || image->width <= 0 || image->height <= 0 || !image->cpPixels) return FALSE;
    if (image->depth == 32) return image->stride / 4 >= image->width;
    return (image->depth == 4 || image->depth == 8) && image->palette && image->stride >= image->width;
}

RASTER_ABI RwImage *RwImageSetFromRaster(RwImage *image, RwRaster *raster)
{
    if (!validImage(image) || !raster || LibrwRasterData(raster)->dxtFormat ||
        (image->depth != 32 && !(image->depth == 8 && raster->palette))) return NULL;
    RwBool locked = raster->privateFlags & rwRASTERPIXELLOCKED;
    if (!locked && !RwRasterLock(raster, 0, rwRASTERLOCKREAD)) return NULL;
    RwInt32 w = image->width < raster->width ? image->width : raster->width;
    RwInt32 h = image->height < raster->height ? image->height : raster->height;
    if (image->depth == 32) {
        LibrwRasterReadRGBA(raster, (RwRGBA *)image->cpPixels, w, h, image->stride);
    } else {
        for (RwInt32 y = 0; y < h; ++y)
            memcpy(image->cpPixels + (size_t)y * image->stride, raster->cpPixels + (size_t)y * raster->stride, w);
        memcpy(image->palette, raster->palette, 256 * sizeof(RwRGBA));
        if ((RwRasterGetFormat(raster) & rwRASTERFORMATPIXELFORMATMASK) == rwRASTERFORMAT888)
            for (int i = 0; i < 256; ++i) image->palette[i].alpha = 255;
    }
    if (!locked) RwRasterUnlock(raster);
    if (raster->privateFlags & rwRASTERGAMMACORRECTED) image->flags |= rwIMAGEGAMMACORRECTED;
    return image;
}

static RwRGBA colorAt(const RwImage *image, const RwUInt8 *row, RwInt32 x)
{
    return image->depth == 32 ? ((const RwRGBA *)row)[x] : image->palette[row[x]];
}

static RwBool writeImage(RwRaster *raster, RwImage *image)
{
    if (raster->palette && image->depth == 32) {
        RwPalQuant q;
        if (!RwPalQuantInit(&q)) return FALSE;
        RwPalQuantAddImage(&q, image, 1.0f);
        RwInt32 colors = RwPalQuantResolvePalette((RwRGBA *)raster->palette, 256, &q);
        if (colors > 0) RwPalQuantMatchImage(raster->cpPixels, raster->stride, 8, FALSE, &q, image);
        RwPalQuantTerm(&q);
        return colors > 0;
    }
    if (raster->palette && !LibrwRasterData(raster)->lockedMipLevel)
        memcpy(raster->palette, image->palette, (1 << image->depth) * sizeof(RwRGBA));
    size_t bytes = raster->depth / 8;
    for (RwInt32 y = 0; y < raster->height; ++y) {
        RwUInt8 *dst = raster->cpPixels + (size_t)y * raster->stride;
        const RwUInt8 *src = image->cpPixels + (size_t)y * image->stride;
        if (raster->palette) memcpy(dst, src, raster->width);
        else for (RwInt32 x = 0; x < raster->width; ++x) {
            RwRGBA color = colorAt(image, src, x);
            RwUInt32 value = RwRGBAToPixel(&color, RwRasterGetFormat(raster));
            memcpy(dst + x * bytes, &value, bytes);
        }
    }
    return TRUE;
}

RASTER_ABI RwRaster *RwRasterSetFromImage(RwRaster *raster, RwImage *source)
{
    if (!validImage(source) || !raster || LibrwRasterData(raster)->dxtFormat) return NULL;
    RwImage *image = source;
    if (raster->width != source->width || raster->height != source->height) {
        image = RwImageCreateResample(source, raster->width, raster->height);
        if (!image) return NULL;
    }
    RwBool locked = raster->privateFlags & rwRASTERPIXELLOCKEDWRITE;
    RwBool ok = FALSE;
    if (locked || RwRasterLock(raster, 0, rwRASTERLOCKWRITE | rwRASTERLOCKNOFETCH)) {
        ok = writeImage(raster, image);
        if (!locked) {
            if (!ok) raster->privateFlags = (raster->privateFlags & ~rwRASTERPIXELLOCKEDWRITE) | rwRASTERPIXELLOCKEDREAD;
            if (!RwRasterUnlock(raster)) ok = FALSE;
        }
    }
    if (image != source) RwImageDestroy(image);
    if (!ok) return NULL;
    if (source->flags & rwIMAGEGAMMACORRECTED) raster->privateFlags |= rwRASTERGAMMACORRECTED;
    return raster;
}

static RwInt32 textureExtent(RwInt32 n)
{
    RwInt32 extent = 1;
    while (extent <= n / 2 && extent < 2048) extent *= 2;
    return extent;
}

static RwInt32 imageFormat(const RwImage *image)
{
    for (RwInt32 y = 0; y < image->height; ++y) {
        const RwUInt8 *row = image->cpPixels + (size_t)y * image->stride;
        for (RwInt32 x = 0; x < image->width; ++x)
            if (colorAt(image, row, x).alpha != 255) return rwRASTERFORMAT8888;
    }
    return rwRASTERFORMAT888;
}

RASTER_ABI RwImage *RwImageFindRasterFormat(RwImage *image, RwInt32 type, RwInt32 *width,
                                           RwInt32 *height, RwInt32 *depth, RwInt32 *format)
{
    RwRaster desc = {0};
    if (!image || !LibrwRasterFormat(&desc, type)) return NULL;
    RwInt32 w = image->width, h = image->height;
    if (desc.cType == rwRASTERTYPETEXTURE) {
        if (!validImage(image)) return NULL;
        w = textureExtent(w);
        h = textureExtent(h);
        desc.cFormat = (imageFormat(image) | (type & (rwRASTERFORMATMIPMAP | rwRASTERFORMATAUTOMIPMAP))) >> 8;
    } else if (desc.cType == rwRASTERTYPENORMAL) {
        if (w > 2048) w = 2048;
        if (h > 2048) h = 2048;
    } else if (desc.cType != rwRASTERTYPEZBUFFER && desc.cType != rwRASTERTYPECAMERA) return NULL;
    *width = w;
    *height = h;
    *depth = desc.depth;
    *format = RwRasterGetFormat(&desc) | desc.cType;
    return image;
}
