#include "textures_abi.h"
#include "images_abi.h"
#include <string.h>

enum { nameCapacity = 256, maxLevels = 16 };

RwBool LibrwMipName(RwChar *name, RwChar *mask, RwUInt8 level, RwInt32 format)
{
    if (!name) return FALSE;
    if (!level || level >= maxLevels) return TRUE;
    const char suffix[] = {'m', "0123456789abcdef"[level], 0};
    if (strlen(name) > nameCapacity - sizeof(suffix) ||
        (mask && strlen(mask) > nameCapacity - sizeof(suffix))) return FALSE;
    strcat(name, suffix);
    if (mask && *mask) strcat(mask, suffix);
    return TRUE;
}

static RwBool appendExtension(char *name)
{
    if (!memchr(name, 0, nameCapacity)) return FALSE;
    const char *ext = *name ? RwImageFindFileType(name) : NULL;
    if (!ext) return TRUE;
    if (strlen(name) + strlen(ext) >= nameCapacity) return FALSE;
    strcat(name, ext);
    return TRUE;
}

static RwImage *readLevel(const char *name, const char *mask, int level, RwInt32 format)
{
    char file[nameCapacity], alpha[nameCapacity] = {0};
    if (!name || strlen(name) >= sizeof(file) || (mask && strlen(mask) >= sizeof(alpha))) return NULL;
    strcpy(file, name);
    if (mask) strcpy(alpha, mask);
    if (!RwTextureGenerateMipmapName(file, alpha, level, format) ||
        !appendExtension(file) || !appendExtension(alpha)) return NULL;
    return RwImageReadMaskedImage(file, alpha);
}

static void dropLevels(RwImage **images, int count)
{
    while (count) {
        RwImage *image = images[--count];
        if (image) RwImageDestroy(image);
    }
}

/* All palette levels must use the same indices; only level zero supplies the palette. */
static RwBool quantize(RwImage **images, int count, int depth)
{
    RwPalQuant q;
    RwRGBA palette[256] = {0};
    if (!RwPalQuantInit(&q)) return FALSE;
    for (int i = 0; i < count; ++i) RwPalQuantAddImage(&q, images[i], 1.0f);
    RwBool ok = RwPalQuantResolvePalette(palette, 1 << depth, &q) > 0;
    for (int i = 0; ok && i < count; ++i) {
        RwImage *src = images[i];
        RwImage *dst = RwImageCreate(src->width, src->height, depth);
        if (!dst || !RwImageAllocatePixels(dst)) {
            if (dst) RwImageDestroy(dst);
            ok = FALSE;
            break;
        }
        RwPalQuantMatchImage(dst->cpPixels, dst->stride, depth, FALSE, &q, src);
        memcpy(dst->palette, palette, (1u << depth) * sizeof(RwRGBA));
        images[i] = dst;
        RwImageDestroy(src);
    }
    RwPalQuantTerm(&q);
    return ok;
}

static RwBool uploadLevels(RwRaster *raster, RwImage **images, int count)
{
    int format = RwRasterGetFormat(raster);
    if ((format & (rwRASTERFORMATPAL4 | rwRASTERFORMATPAL8)) &&
        !quantize(images, count, (format & rwRASTERFORMATPAL4) ? 4 : 8)) return FALSE;
    for (int i = 0; i < count; ++i) {
        if (!RwImageGammaCorrect(images[i]) ||
            !RwRasterLock(raster, i, rwRASTERLOCKWRITE | rwRASTERLOCKNOFETCH)) return FALSE;
        RwBool ok = RwRasterSetFromImage(raster, images[i]) != NULL;
        if (!ok) raster->privateFlags = (raster->privateFlags & ~rwRASTERPIXELLOCKEDWRITE) | rwRASTERPIXELLOCKEDREAD;
        if (!RwRasterUnlock(raster) || !ok) return FALSE;
    }
    return TRUE;
}

static int extent(int value, int level) { return value >> level ? value >> level : 1; }

RwRaster *LibrwBuildMipmaps(RwRaster *raster, RwImage *source)
{
    RwImage *images[maxLevels] = {0};
    int count = RwRasterGetNumLevels(raster);
    if (count < 1 || count > maxLevels || (raster->privateFlags & rwRASTERPIXELLOCKED)) return NULL;
    int w = raster->width, h = raster->height;
    RwBool ok = FALSE;
    /* Do not gamma-correct a borrowed source in place. */
    images[0] = RwImageCreate(w, h, 32);
    if (!images[0] || !RwImageAllocatePixels(images[0])) goto done;
    if (source ? !RwImageCopy(images[0], source) : !RwImageSetFromRaster(images[0], raster)) goto done;
    for (int i = 1; i < count; ++i) {
        images[i] = RwImageCreateResample(images[i-1], extent(w, i), extent(h, i));
        if (!images[i]) goto done;
    }
    RwUInt8 saved = raster->cFormat;
    raster->cFormat &= ~(rwRASTERFORMATAUTOMIPMAP >> 8);
    ok = uploadLevels(raster, images, count);
    raster->cFormat = saved;
done:
    dropLevels(images, count);
    return ok ? raster : NULL;
}

RwTexture *LibrwReadTextureImages(const RwChar *name, const RwChar *mask)
{
    RwImage *images[maxLevels] = {0};
    RwRaster *raster = NULL;
    RwTexture *texture = NULL;
    RwInt32 w, h, depth, flags, format = rwRASTERTYPETEXTURE;
    if (RwTextureGetMipmapping()) {
        format |= rwRASTERFORMATMIPMAP;
        if (RwTextureGetAutoMipmapping()) format |= rwRASTERFORMATAUTOMIPMAP;
    }
    images[0] = readLevel(name, mask, 0, format);
    if (!images[0] || !RwImageFindRasterFormat(images[0], format, &w, &h, &depth, &flags)) goto done;
    raster = RwRasterCreate(w, h, depth, flags);
    if (!raster) goto done;
    int count = (flags & rwRASTERFORMATAUTOMIPMAP) ? 1 : RwRasterGetNumLevels(raster);
    if (count < 1 || count > maxLevels) goto done;
    for (int i = 0; i < count; ++i) {
        if (i) images[i] = readLevel(name, mask, i, format);
        if (!images[i] || !LibrwImageReadable(images[i])) goto done;
        int width = extent(w, i), height = extent(h, i);
        if (images[i]->width != width || images[i]->height != height) {
            RwImage *scaled = RwImageCreateResample(images[i], width, height);
            if (!scaled) goto done;
            RwImageDestroy(images[i]);
            images[i] = scaled;
        }
    }
    /* Auto generation runs in the raster upload, with the uncorrected base. */
    if (flags & rwRASTERFORMATAUTOMIPMAP) {
        if (!RwRasterSetFromImage(raster, images[0])) goto done;
    } else if (!uploadLevels(raster, images, count)) goto done;
    texture = RwTextureCreate(raster);
    if (texture) {
        RwTextureSetName(texture, name);
        RwTextureSetMaskName(texture, mask ? mask : "");
    }
done:
    dropLevels(images, maxLevels);
    if (!texture && raster) RwRasterDestroy(raster);
    return texture;
}
