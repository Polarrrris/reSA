#include "images_abi.h"
#include "registry.h"
#include <limits.h>
#include <stdint.h>
#include <string.h>

#include "engine_abi.h"
#include "host_objects.h"
#include <math.h>

static RwPluginRegistry plugins = {sizeof(RwImage), sizeof(RwImage)};
static LibrwObjectStore *store;
static RwFreeList *pool;
static RwLinkList pooled;
static RwInt32 blockSize = 128, preallocate = 1;
static RwBool closing;
static RwReal gammaValue;
static RwUInt8 forward[256], inverse[256];

IMAGE_ABI void RwImageSetFreeListCreateParams(RwInt32 count, RwInt32 blocks)
{
    blockSize = count;
    preallocate = blocks;
}

static void destroyImage(void *image, void *unused) { RwImageDestroy(image); }

static void *closeImages(void *instance, RwInt32 offset, RwInt32 size)
{
    closing = TRUE;
    if (store) {
        LibrwObjectsClose(store, destroyImage);
        store = NULL;
    } else if (pool) {
        while (!rwLinkListEmpty(&pooled)) {
            RwLLLink *link = rwLinkListGetFirstLLLink(&pooled);
            RwImageDestroy((RwImage *)(link + 1));
        }
        RwFreeListDestroy(pool);
        pool = NULL;
    }
    LibrwImageIOClose();
    closing = FALSE;
    return instance;
}

static void *openImages(void *instance, RwInt32 offset, RwInt32 size)
{
    RwInt32 bytes = plugins.sizeOfStruct;
    if (bytes < (RwInt32)sizeof(RwImage) || bytes > INT_MAX - (RwInt32)sizeof(RwLLLink)) return NULL;
    if (LibrwUseObjectStores()) {
        store = LibrwObjectsOpen(LIBRW_IMAGE, bytes);
        if (!store) return NULL;
    } else {
        rwLinkListInitialize(&pooled);
        pool = RwFreeListCreateAndPreallocateSpace(bytes + sizeof(RwLLLink), blockSize, sizeof(void *),
                                                  preallocate, NULL, rwID_IMAGE | rwMEMHINTDUR_GLOBAL);
        if (!pool) return NULL;
    }
    if (!LibrwImageIOOpen()) {
        closeImages(instance, offset, size);
        return NULL;
    }
    RwImageSetGamma(1);
    return instance;
}

RwBool LibrwRegisterImages(void)
{
    return RwEngineRegisterPlugin(0, 0x10000 | rwID_IMAGEMODULE, openImages, closeImages) >= 0;
}

IMAGE_ABI RwInt32 RwImageRegisterPlugin(RwInt32 bytes, RwUInt32 id, RwPluginObjectConstructor init,
                                        RwPluginObjectDestructor fini, RwPluginObjectCopy copy)
{
    if (pool || store) return -1;
    return _rwPluginRegistryAddPlugin(&plugins, bytes, id, init, fini, copy);
}

IMAGE_ABI RwInt32 RwImageGetPluginOffset(RwUInt32 id)
{
    return _rwPluginRegistryGetPluginOffset(&plugins, id);
}

IMAGE_ABI RwBool RwImageValidatePlugins(const RwImage *image) { return image != NULL; }

/* The legacy no-freelist mode cannot enumerate outstanding allocations. */
static RwImage *allocateImage(void)
{
    if (closing) return NULL;
    if (store) return LibrwObjectNew(store);
    if (!pool) return NULL;
    RwLLLink *link = RwFreeListAlloc(pool, rwID_IMAGE | rwMEMHINTDUR_EVENT);
    if (!link) return NULL;
    rwLinkListAddLLLink(&pooled, link);
    return (RwImage *)(link + 1);
}

static void releaseImage(RwImage *image)
{
    if (store) LibrwObjectFree(store, image);
    else {
        RwLLLink *link = (RwLLLink *)image - 1;
        rwLinkListRemoveLLLink(link);
        RwFreeListFree(pool, link);
    }
}

static RwBool depthOK(RwInt32 depth)
{
    return depth == 4 || depth == 8 || depth == 32;
}

/* PC stores even 4-bit palette indices in whole bytes, not packed nibbles. */
static RwBool layout(RwInt32 width, RwInt32 height, RwInt32 depth,
                     RwInt32 *stride, RwUInt32 *pixels, RwUInt32 *total)
{
    if (width <= 0 || height <= 0 || !depthOK(depth)) return FALSE;
    uint64_t row = ((uint64_t)width * (depth == 32 ? 4 : 1) + 3) & ~UINT64_C(3);
    uint64_t bytes = row * (uint64_t)height;
    uint64_t palette = depth == 32 ? 0 : (UINT64_C(1) << depth) * sizeof(RwRGBA);
    if (row > INT_MAX || bytes + palette > INT_MAX) return FALSE;
    *stride = (RwInt32)row;
    *pixels = (RwUInt32)bytes;
    *total = (RwUInt32)(bytes + palette);
    return TRUE;
}

RwBool LibrwImageReadable(const RwImage *image)
{
    RwInt32 stride;
    RwUInt32 pixels, total;
    if (!image || !layout(image->width, image->height, image->depth, &stride, &pixels, &total) ||
        !image->cpPixels || image->stride < image->width * (image->depth == 32 ? 4 : 1)) return FALSE;
    if ((uint64_t)image->stride * image->height > SIZE_MAX) return FALSE;
    if (image->depth != 32) {
        if (!image->palette) return FALSE;
        if (image->depth == 4) {
            for (RwInt32 y = 0; y < image->height; ++y)
                for (RwInt32 x = 0; x < image->width; ++x)
                    if (image->cpPixels[(size_t)y * image->stride + x] >= 16) return FALSE;
        }
    }
    return TRUE;
}

IMAGE_ABI RwImage *RwImageCreate(RwInt32 width, RwInt32 height, RwInt32 depth)
{
    RwInt32 stride;
    RwUInt32 pixels, total;
    if (!layout(width, height, depth, &stride, &pixels, &total)) return NULL;
    RwImage *image = allocateImage();
    if (!image) return NULL;
    *image = (RwImage){.width = width, .height = height, .depth = depth, .stride = stride};
    if (!LibrwRegistryInit(&plugins, image)) {
        /* Init unwinds plugin constructors; release any remaining owned pixels. */
        RwImageFreePixels(image);
        releaseImage(image);
        return NULL;
    }
    return image;
}

IMAGE_ABI RwImage *RwImageFreePixels(RwImage *image)
{
    if (!image) return NULL;
    /* Borrowed buffers installed through the public setters are not ours. */
    if (image->flags & rwIMAGEALLOCATED) RwFree(image->cpPixels);
    image->cpPixels = NULL;
    image->palette = NULL;
    image->flags &= ~rwIMAGEALLOCATED;
    return image;
}

IMAGE_ABI RwBool RwImageDestroy(RwImage *image)
{
    if (!image || (!store && !pool)) return FALSE;
    RwImageFreePixels(image);
    LibrwRegistryDestroy(&plugins, image);
    releaseImage(image);
    return TRUE;
}

IMAGE_ABI RwImage *RwImageAllocatePixels(RwImage *image)
{
    RwInt32 stride;
    RwUInt32 pixels, total;
    if (!image || (!store && !pool) ||
        !layout(image->width, image->height, image->depth, &stride, &pixels, &total)) return NULL;
    if (image->cpPixels || (image->flags & rwIMAGEALLOCATED)) return NULL;
    RwUInt8 *data = RwMalloc(total, rwID_IMAGE | rwMEMHINTDUR_EVENT);
    if (!data) return NULL;
    image->cpPixels = data;
    image->palette = image->depth == 32 ? NULL : (RwRGBA *)(data + pixels);
    image->stride = stride;
    image->flags |= rwIMAGEALLOCATED;
    return image;
}

IMAGE_ABI RwImage *RwImageResize(RwImage *image, RwInt32 width, RwInt32 height)
{
    RwInt32 stride;
    RwUInt32 pixels, total;
    if (!image || !layout(width, height, image->depth, &stride, &pixels, &total)) return NULL;
    if ((image->flags & rwIMAGEALLOCATED) && image->cpPixels) {
        if (!LibrwImageReadable(image)) return NULL;
        RwUInt8 *data = RwMalloc(total, rwID_IMAGE | rwMEMHINTDUR_EVENT);
        if (!data) return NULL;
        RwRGBA *palette = image->depth == 32 ? NULL : (RwRGBA *)(data + pixels);
        if (palette) memcpy(palette, image->palette, (1u << image->depth) * sizeof(RwRGBA));
        RwInt32 rows = height < image->height ? height : image->height;
        RwInt32 cols = width < image->width ? width : image->width;
        for (RwInt32 y = 0; y < rows; ++y)
            memcpy(data + (size_t)y * stride, image->cpPixels + (size_t)y * image->stride,
                   (size_t)cols * (image->depth == 32 ? 4 : 1));
        RwFree(image->cpPixels);
        image->cpPixels = data;
        image->palette = palette;
        image->stride = stride;
    }
    image->width = width;
    image->height = height;
    return image;
}

IMAGE_ABI RwImage *RwImageCopy(RwImage *dst, const RwImage *src)
{
    if (!LibrwImageReadable(src) || !dst || !dst->cpPixels || !depthOK(dst->depth) ||
        dst->width <= 0 || dst->height <= 0 || dst->width > src->width || dst->height > src->height ||
        (uint64_t)dst->width * (dst->depth == 32 ? 4 : 1) > (uint64_t)(RwUInt32)dst->stride ||
        dst->stride <= 0 || (uint64_t)dst->stride * dst->height > SIZE_MAX) return NULL;
    if (dst->depth != src->depth && !(src->depth == 4 && dst->depth == 8) &&
        !(src->depth != 32 && dst->depth == 32)) return NULL;
    if (dst->depth != 32) {
        if (!dst->palette) return NULL;
        /* Promotion must carry the source palette as well as its indices. */
        memmove(dst->palette, src->palette, (1u << src->depth) * sizeof(RwRGBA));
    }
    for (RwInt32 y = 0; y < dst->height; ++y) {
        const RwUInt8 *in = src->cpPixels + (size_t)y * src->stride;
        RwUInt8 *out = dst->cpPixels + (size_t)y * dst->stride;
        if (src->depth == dst->depth || dst->depth == 8)
            memmove(out, in, (size_t)dst->width * (dst->depth == 32 ? 4 : 1));
        else
            for (RwInt32 x = 0; x < dst->width; ++x) ((RwRGBA *)out)[x] = src->palette[in[x]];
    }
    dst->flags = (dst->flags & ~rwIMAGEGAMMACORRECTED) | (src->flags & rwIMAGEGAMMACORRECTED);
    return dst;
}

static void makeAlpha(RwRGBA *color)
{
    RwUInt8 alpha = color->red > color->green ? color->red : color->green;
    color->alpha = alpha > color->blue ? alpha : color->blue;
}

IMAGE_ABI RwImage *RwImageMakeMask(RwImage *image)
{
    if (!LibrwImageReadable(image)) return NULL;
    if (image->depth != 32) {
        for (RwInt32 i = 0; i < (1 << image->depth); ++i) makeAlpha(&image->palette[i]);
    } else {
        for (RwInt32 y = 0; y < image->height; ++y)
            for (RwInt32 x = 0; x < image->width; ++x)
                makeAlpha(&((RwRGBA *)(image->cpPixels + (size_t)y * image->stride))[x]);
    }
    return image;
}

IMAGE_ABI RwImage *RwImageApplyMask(RwImage *image, const RwImage *mask)
{
    if (!LibrwImageReadable(image) || !LibrwImageReadable(mask) || image->width != mask->width || image->height != mask->height)
        return NULL;
    if (image->depth != 32) {
        /* Allocate and convert before changing the original: failure is atomic.
         * Use a payload-only temporary; image plugins must not be reconstructed. */
        RwImage converted = {.width = image->width, .height = image->height, .depth = 32};
        if (!RwImageAllocatePixels(&converted)) return NULL;
        if (!RwImageCopy(&converted, image)) {
            RwImageFreePixels(&converted);
            return NULL;
        }
        RwImageFreePixels(image);
        image->depth = 32;
        image->stride = converted.stride;
        image->cpPixels = converted.cpPixels;
        image->palette = NULL;
        image->flags |= rwIMAGEALLOCATED;
    }
    for (RwInt32 y = 0; y < image->height; ++y) {
        const RwUInt8 *in = mask->cpPixels + (size_t)y * mask->stride;
        RwRGBA *out = (RwRGBA *)(image->cpPixels + (size_t)y * image->stride);
        for (RwInt32 x = 0; x < image->width; ++x)
            out[x].alpha = mask->depth == 32 ? ((const RwRGBA *)in)[x].alpha : mask->palette[in[x]].alpha;
    }
    return image;
}

IMAGE_ABI RwBool RwImageSetGamma(RwReal value)
{
    if (!(value > 0) || !isfinite(value)) return FALSE;
    gammaValue = value;
    RwReal reciprocal = 1.0f / value;
    /* Quantize only after rounding pow to RwReal, as in the PC tables. */
    for (int i = 1; i < 256; ++i) {
        RwReal t = i / 255.0f;
        forward[i] = (RwUInt8)((RwReal)pow(t, reciprocal) * 255.0f + 0.5f);
        inverse[i] = (RwUInt8)((RwReal)pow(t, value) * 255.0f + 0.5f);
    }
    return TRUE;
}

IMAGE_ABI RwReal RwImageGetGamma(void) { return gammaValue; }

static void mapColors(RwRGBA *out, const RwRGBA *in, RwInt32 count, const RwUInt8 *table)
{
    if (!out || !in) return;
    for (RwInt32 i = 0; i < count; ++i)
        out[i] = (RwRGBA){table[in[i].red], table[in[i].green], table[in[i].blue], in[i].alpha};
}

void _rwImageGammaCorrectArrayOfRGBA(RwRGBA *out, RwRGBA *in, RwInt32 count)
{
    mapColors(out, in, count, forward);
}

void _rwImageGammaUnCorrectArrayOfRGBA(RwRGBA *out, RwRGBA *in, RwInt32 count)
{
    mapColors(out, in, count, inverse);
}

IMAGE_ABI RwRGBA *RwRGBAGammaCorrect(RwRGBA *color)
{
    mapColors(color, color, 1, forward);
    return color;
}

IMAGE_ABI RwImage *RwImageGammaCorrect(RwImage *image)
{
    if (!image) return NULL;
    if (image->depth == 4 || image->depth == 8) {
        if (!image->palette) return NULL;
        mapColors(image->palette, image->palette, 1 << image->depth, forward);
    } else {
        if (!LibrwImageReadable(image)) return NULL;
        for (RwInt32 y = 0; y < image->height; ++y) {
            RwRGBA *row = (RwRGBA *)(image->cpPixels + (size_t)y * image->stride);
            mapColors(row, row, image->width, forward);
        }
    }
    image->flags |= rwIMAGEGAMMACORRECTED;
    return image;
}

#include <rtbmp.h>
#include <rtpng.h>
#include <stdlib.h>

extern int ReaderPNG(unsigned char **encoded, size_t *size, const unsigned char *rgba,
                     unsigned width, unsigned height);

IMAGE_ABI RwImage *RtPNGImageWrite(RwImage *image, const RwChar *path)
{
    if (!image || !path || !LibrwImageReadable(image)) return NULL;
    size_t count = (size_t)image->width * image->height;
    if (count > UINT32_MAX / sizeof(RwRGBA)) return NULL;
    RwRGBA *rgba = malloc(count * sizeof(*rgba));
    if (!rgba) return NULL;
    for (int y = 0; y < image->height; ++y) {
        const RwUInt8 *src = image->cpPixels + (size_t)y * image->stride;
        RwRGBA *row = rgba + (size_t)y * image->width;
        if (image->depth == 32) memcpy(row, src, (size_t)image->width * sizeof(*row));
        else for (int x = 0; x < image->width; ++x) {
            if (src[x] >= (1u << image->depth)) { free(rgba); return NULL; }
            row[x] = image->palette[src[x]];
        }
    }
    unsigned char *png = NULL;
    size_t size = 0;
    int ok = ReaderPNG(&png, &size, (unsigned char *)rgba, image->width, image->height);
    free(rgba);
    RwStream *s = ok && size <= UINT32_MAX ? RwStreamOpen(rwSTREAMFILENAME, rwSTREAMWRITE, path) : NULL;
    ok = s && RwStreamWrite(s, png, size);
    free(png);
    if (s && !RwStreamClose(s, NULL)) ok = FALSE;
    return ok ? image : NULL;
}

static unsigned le16(const RwUInt8 *p) { return p[0] | (unsigned)p[1] << 8; }
static unsigned le32(const RwUInt8 *p) { return le16(p) | le16(p + 2) << 16; }
static void put32(RwUInt8 *p, unsigned n)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = n >> (8*i);
}
static RwBool readRun(RwStream *s, RwImage *image)
{
    int x = 0, y = image->height - 1;
    unsigned bits = image->depth;
    memset(image->cpPixels, 0, (size_t)image->height * image->stride);
    while (y >= 0) {
        RwUInt8 code[2], data[256];
        if (RwStreamRead(s, code, 2) != 2) return FALSE;
        if (!code[0] && code[1] < 3) {
            if (code[1] == 1) return TRUE;
            if (!code[1]) { --y; x = 0; continue; }
            if (RwStreamRead(s, data, 2) != 2 || data[0] > image->width - x || data[1] > y) return FALSE;
            x += data[0]; y -= data[1];
            continue;
        }
        unsigned n = code[0] ? code[0] : code[1];
        if (n > (unsigned)(image->width - x)) return FALSE;
        if (!code[0]) {
            unsigned bytes = ((n * bits + 15) / 16) * 2;
            if (RwStreamRead(s, data, bytes) != bytes) return FALSE;
        }
        RwUInt8 *row = image->cpPixels + (size_t)y * image->stride;
        for (unsigned i = 0; i < n; ++i) {
            unsigned value = code[0] ? code[1] : data[i*bits/8];
            row[x++] = bits == 8 ? value : ((i & 1) ? value & 15 : value >> 4);
        }
    }
    return TRUE;
}
static RwImage *decodeBitmap(RwStream *s)
{
    RwUInt8 header[54] = {0};
    if (RwStreamRead(s, header, 18) != 18 || le16(header) != 0x4d42) return NULL;
    unsigned offset = le32(header+10), dib = le32(header+14);
    if ((dib != 12 && dib != 40) || RwStreamRead(s, header+18, dib-4) != dib-4) return NULL;
    int w = dib == 12 ? (int)le16(header+18) : (int)le32(header+18);
    int h = dib == 12 ? (int)le16(header+20) : (int)le32(header+22);
    unsigned bits = le16(header + (dib == 12 ? 24 : 28));
    unsigned encoding = le32(header+30), colors = le32(header+46);
    if (w <= 0 || h == INT_MIN || !h || le16(header + (dib == 12 ? 22 : 26)) != 1 ||
        (bits != 1 && bits != 4 && bits != 8 && bits != 15 && bits != 16 && bits != 24 && bits != 32) ||
        (encoding && !(encoding == 1 && bits == 8) && !(encoding == 2 && bits == 4))) return NULL;
    RwImage *image = RwImageCreate(w, h < 0 ? -h : h, bits <= 4 ? 4 : bits == 8 ? 8 : 32);
    if (!image) return NULL;
    RwUInt8 *row = NULL;
    if (!RwImageAllocatePixels(image)) goto fail;
    unsigned pos = 14 + dib;
    if (bits <= 8) {
        unsigned step = dib == 12 ? 3 : 4;
        if (!colors) colors = 1u << bits;
        if (colors > (1u << bits)) goto fail;
        memset(image->palette, 0, (1u << image->depth) * sizeof(RwRGBA));
        for (unsigned i = 0; i < colors; ++i) {
            RwUInt8 c[4];
            if (RwStreamRead(s, c, step) != step) goto fail;
            image->palette[i] = (RwRGBA){c[2], c[1], c[0], 255};
        }
        pos += step * colors;
    }
    if (offset < pos || !RwStreamSkip(s, offset - pos)) goto fail;
    if (encoding) {
        if (h < 0 || !readRun(s, image)) goto fail;
        return image;
    }
    size_t stride = (((size_t)w * (bits == 15 ? 16 : bits) + 31) / 32) * 4;
    if (stride > UINT32_MAX || !(row = malloc(stride))) goto fail;
    for (int y = 0; y < image->height; ++y) {
        if (RwStreamRead(s, row, stride) != stride) goto fail;
        RwUInt8 *dst = image->cpPixels + (size_t)(h < 0 ? y : h - y - 1) * image->stride;
        for (size_t x = 0; x < (size_t)w; ++x) {
            if (bits <= 8) {
                dst[x] = (row[x*bits/8] >> (8 - bits - x*bits%8)) & ((1u << bits)-1);
                continue;
            }
            RwRGBA c;
            if (bits < 24) {
                unsigned v = le16(row+2*x);
                c = (RwRGBA){(v >> (bits-8)) & 248, (v >> (bits-13)) & (bits == 15 ? 248 : 252), v << 3, 255};
            } else {
                const RwUInt8 *p = row + x*(bits/8);
                /* The PC 32-bit path reads RGBX, while 24-bit rows are BGR. */
                c = bits == 32 ? (RwRGBA){p[0], p[1], p[2], 255} : (RwRGBA){p[2], p[1], p[0], 255};
            }
            memcpy(dst + 4*x, &c, 4);
        }
    }
    free(row);
    return image;
fail:
    free(row);
    RwImageDestroy(image);
    return NULL;
}
IMAGE_ABI RwImage *RtBMPImageRead(const RwChar *path)
{
    RwStream *s = path ? RwStreamOpen(rwSTREAMFILENAME, rwSTREAMREAD, path) : NULL;
    if (!s) return NULL;
    RwImage *image = decodeBitmap(s);
    RwStreamClose(s, NULL);
    return image;
}
IMAGE_ABI RwImage *RtBMPImageWrite(RwImage *image, const RwChar *path)
{
    if (!image || !path || !LibrwImageReadable(image)) return NULL;
    unsigned bits = image->depth == 32 ? 24 : image->depth;
    unsigned colors = bits == 24 ? 0 : 1u << bits;
    unsigned offset = 54 + 4*colors;
    size_t stride = (((size_t)image->width * bits + 31) / 32) * 4;
    if (stride > (UINT32_MAX - offset) / image->height) return NULL;
    RwUInt8 *row = calloc(1, stride);
    if (!row) return NULL;
    RwStream *s = RwStreamOpen(rwSTREAMFILENAME, rwSTREAMWRITE, path);
    if (!s) { free(row); return NULL; }
    RwUInt8 header[54] = {'B', 'M'};
    put32(header+2, offset + stride * image->height);
    put32(header+10, offset); put32(header+14, 40);
    put32(header+18, image->width); put32(header+22, image->height);
    put32(header+26, 1 | bits << 16); put32(header+34, stride * image->height); put32(header+46, colors);
    RwBool ok = RwStreamWrite(s, header, sizeof(header)) != NULL;
    for (unsigned i = 0; ok && i < colors; ++i) {
        RwRGBA c = image->palette[i];
        RwUInt8 entry[4] = {c.blue, c.green, c.red, 0};
        ok = RwStreamWrite(s, entry, 4) != NULL;
    }
    for (int y = image->height - 1; ok && y >= 0; --y) {
        const RwUInt8 *src = image->cpPixels + (size_t)y * image->stride;
        for (int x = 0; x < image->width; ++x) {
            if (bits == 4) {
                if (src[x] > 15) { ok = FALSE; break; }
                if (x & 1) row[x/2] |= src[x]; else row[x/2] = src[x] << 4;
            } else if (bits == 8) row[x] = src[x];
            else { row[3*x] = src[4*x+2]; row[3*x+1] = src[4*x+1]; row[3*x+2] = src[4*x]; }
        }
        if (ok) ok = RwStreamWrite(s, row, stride) != NULL;
    }
    free(row);
    return RwStreamClose(s, NULL) && ok ? image : NULL;
}
