#include "raster_abi.h"
#include "camera_abi.h"
#include "registry.h"
#include "device_abi.h"
#include "engine_abi.h"
#include "host_objects.h"
#include <limits.h>
#include <stdint.h>
#include <string.h>

enum { keepBasePixels = 0x40 };
/* The game and its plugins see only the payload after this prefix. Neither
 * their offsets nor the allocation size depend on the renderer's struct. */
typedef struct RasterRecord {
    LibrwRasterState data;
    PortTexture *borrowed;
    RwUInt8 *keptPixels;
    RwLLLink link, viewLink;
    unsigned views;
    RwBool viewLock;
    RwBool destroying;
} RasterRecord;

static struct {
    LibrwObjectStore *store;
    RwFreeList *pool;
    RwLinkList live, views;
    RwStandardFunc *services;
    LibrwRasterBackend gpu;
    RwRaster dummy, *stack[rwRASTERCONTEXTSTACKSIZE];
    RwInt32 sp;
    RwBool closing;
} rasters;
static RwInt32 blockSize = 128, preallocate = 1;

static RwBool fail(RwInt32 code)
{
    RwError error = {rwID_COREPLUGIN, code};
    RwErrorSet(&error);
    return FALSE;
}

LibrwRasterState *LibrwRasterData(const RwRaster *raster)
{
    if (!raster || raster == &rasters.dummy) return NULL;
    return &((RasterRecord *)raster - 1)->data;
}

RASTER_ABI RwInt32 RwRasterGetPluginOffset(RwUInt32 id)
{
    const RwPluginRegEntry *entry = LibrwRegistryFind(LibrwRwRasterRegistry(), id);
    return entry ? entry->offset : -1;
}

RASTER_ABI void RwRasterSetFreeListCreateParams(RwInt32 count, RwInt32 blocks)
{
    blockSize = count;
    preallocate = blocks;
}

static void *openRasters(void *instance, RwInt32 offset, RwInt32 size)
{
    const LibrwDevice *device = LibrwActiveDevice();
    RwInt32 bytes = LibrwRwRasterRegistry()->sizeOfStruct;
    if (!device || bytes < (RwInt32)sizeof(RwRaster) || bytes > INT_MAX - (RwInt32)sizeof(RasterRecord))
        return NULL;
    bytes += sizeof(RasterRecord);
    if (LibrwUseObjectStores()) {
        rasters.store = LibrwObjectsOpen(LIBRW_RASTER, bytes);
        if (!rasters.store) return NULL;
    } else {
        rasters.pool = RwFreeListCreateAndPreallocateSpace(bytes, blockSize, sizeof(void *), preallocate,
                                                           NULL, rwMEMHINTDUR_GLOBAL | rwID_RASTERMODULE);
        if (!rasters.pool) return NULL;
        rwLinkListInitialize(&rasters.live);
    }
    rwLinkListInitialize(&rasters.views);
    rasters.services = RWSRCGLOBAL(stdFunc);
    rasters.gpu = device->raster;
    rasters.dummy.cFlags = rwRASTERDONTALLOCATE;
    rasters.stack[0] = &rasters.dummy;
    return instance;
}

static void destroyRecord(void *record, void *unused)
{
    RwRasterDestroy((RwRaster *)((RasterRecord *)record + 1));
}

static void *closeRasters(void *instance, RwInt32 offset, RwInt32 size)
{
    /* Destructors can release other objects. Re-read the head after each one.
     * The direct malloc mode cannot be enumerated through a free list. */
    LibrwCameraStopView();
    rasters.closing = TRUE;
    rasters.sp = 0;
    while (!rwLinkListEmpty(&rasters.views)) {
        RwLLLink *head = rwLinkListGetFirstLLLink(&rasters.views);
        destroyRecord(rwLLLinkGetData(head, RasterRecord, viewLink), NULL);
    }
    if (rasters.store) {
        LibrwObjectsClose(rasters.store, destroyRecord);
    } else {
        while (!rwLinkListEmpty(&rasters.live)) {
            RwLLLink *head = rwLinkListGetFirstLLLink(&rasters.live);
            destroyRecord(rwLLLinkGetData(head, RasterRecord, link), NULL);
        }
        RwFreeListDestroy(rasters.pool);
    }
    memset(&rasters, 0, sizeof(rasters));
    return instance;
}

RwBool LibrwRegisterRasters(void)
{
    return RwEngineRegisterPlugin(0, rwID_RASTERMODULE, openRasters, closeRasters) >= 0;
}

/* Native texture readers supply a borrowed level in game byte order. The
 * driver and the game need not use the same heap for temporary buffers. */
RwBool LibrwRasterKeepBase(RwRaster *raster, const void *pixels, size_t bytes)
{
    if (!raster || !pixels || !bytes || raster->parent != raster || raster->cType != rwRASTERTYPETEXTURE ||
        (raster->privateFlags & rwRASTERPIXELLOCKED) || raster->stride <= 0 || raster->height <= 0 ||
        bytes != (size_t)raster->stride * raster->height) return FALSE;
    if (!raster->cpPixels) {
        raster->cpPixels = RwMalloc(bytes, rwMEMHINTDUR_EVENT | rwID_DRIVERMODULE);
        if (!raster->cpPixels) return FALSE;
    }
    memmove(raster->cpPixels, pixels, bytes);
    return TRUE;
}

void LibrwRasterSetTexture(RwRaster *raster, PortTexture *texture)
{
    RasterRecord *record = (RasterRecord *)raster - 1;
    PortTexture *old = record->data.tex;
    record->data.tex = texture;
    if (old && old != texture && old != record->borrowed) rasters.gpu.deleteTexture(old);
}

static void releaseRaster(RwRaster *raster)
{
    RasterRecord *record = (RasterRecord *)raster - 1;
    LibrwRasterState *data = &record->data;
    /* The target owns its color texture. A replacement upload can instead
     * leave the raster holding a standalone texture alongside the target. */
    LibrwRasterSetTexture(raster, NULL);
    if (data->rt) rasters.gpu.deleteTarget(data->rt);
    if (raster->parent == raster) {
        if (record->keptPixels && record->keptPixels != raster->cpPixels) RwFree(record->keptPixels);
        if (raster->cpPixels) RwFree(raster->cpPixels);
        if (raster->palette) RwFree(raster->palette);
    } else {
        --((RasterRecord *)raster->parent - 1)->views;
        rwLinkListRemoveLLLink(&record->viewLink);
    }
    if (rasters.store) LibrwObjectFree(rasters.store, record);
    else {
        rwLinkListRemoveLLLink(&record->link);
        RwFreeListFree(rasters.pool, record);
    }
}

RASTER_ABI RwRaster *RwRasterGetCurrentContext(void)
{
    return rasters.stack[rasters.sp];
}

RASTER_ABI RwRaster *RwRasterRenderScaled(RwRaster *raster, RwRect *rect)
{
    rasters.services[rwSTANDARDRASTERRENDERSCALED](raster, rect, 0);

    return raster;
}

RASTER_ABI RwRaster *RwRasterGetOffset(RwRaster *raster, RwInt16 *xOffset, RwInt16 *yOffset)
{
    *xOffset = raster->nOffsetX;
    *yOffset = raster->nOffsetY;

    return raster;
}

RASTER_ABI RwBool RwRasterClear(RwInt32 pixelValue)
{
    RwBool result;

    result = rasters.sp > 0;

    if (result)
    {
        rasters.services[rwSTANDARDRASTERCLEAR](NULL, NULL, pixelValue);
    }
    else
    {
        fail(E_RW_RASTERSTACKEMPTY);
    }

    return result;
}

RASTER_ABI RwBool RwRasterValidatePlugins(const RwRaster *raster)
{
    RwBool ret = TRUE;

    return ret;
}

RASTER_ABI RwRaster *RwRasterRenderFast(RwRaster *raster, RwInt32 x, RwInt32 y)
{
    RwRect rRect;

    rRect.x = x;
    rRect.y = y;

    rasters.services[rwSTANDARDRASTERRENDERFAST](raster, &rRect, 0);

    return raster;
}

RASTER_ABI RwBool RwRasterClearRect(RwRect *rect, RwInt32 pixelValue)
{
    RwStandardFunc RasterClearRectFunc = rasters.services[rwSTANDARDRASTERCLEARRECT];

    RasterClearRectFunc(NULL, rect, pixelValue);

    return TRUE;
}

RASTER_ABI RwRaster *RwRasterRender(RwRaster *raster, RwInt32 x, RwInt32 y)
{
    RwRect rRect;

    rRect.x = x;
    rRect.y = y;

    rasters.services[rwSTANDARDRASTERRENDER](raster, &rRect, 0);

    return raster;
}

RASTER_ABI RwRaster *RwRasterUnlockPalette(RwRaster *raster)
{
    raster->privateFlags &= ~rwRASTERPALETTELOCKED;

    return raster;
}

RASTER_ABI RwBool RwRasterDestroy(RwRaster *raster)
{
    if (!raster || !rasters.services || raster == &rasters.dummy) return FALSE;
    RasterRecord *record = (RasterRecord *)raster - 1;
    if (record->destroying || record->views || LibrwCameraUsesRaster(raster)) return FALSE;
    if (record->viewLock) RwRasterUnlock(raster);
    record->destroying = TRUE;
    LibrwRegistryDestroy(LibrwRwRasterRegistry(), raster);
    RwDevice *driver = &RWSRCGLOBAL(dOpenDevice);
    RwRaster *bound = NULL;
    if (driver->fpRenderStateGet && driver->fpRenderStateSet &&
        driver->fpRenderStateGet(rwRENDERSTATETEXTURERASTER, &bound) && bound == raster)
        driver->fpRenderStateSet(rwRENDERSTATETEXTURERASTER, NULL);
    RwInt32 kept = 0;
    for (RwInt32 i = 1; i <= rasters.sp; ++i)
        if (rasters.stack[i] != raster) rasters.stack[++kept] = rasters.stack[i];
    while (rasters.sp > kept) rasters.stack[rasters.sp--] = NULL;
    releaseRaster(raster);
    return TRUE;
}

RASTER_ABI RwRaster *RwRasterPushContext(RwRaster *raster)
{
    if (!raster || !rasters.services || rasters.closing || rasters.sp >= rwRASTERCONTEXTSTACKSIZE - 1) return NULL;
    rasters.stack[++rasters.sp] = raster;
    return raster;
}

RASTER_ABI RwUInt8 *RwRasterLockPalette(RwRaster *raster, RwInt32 mode)
{
    if (!raster || !raster->parent->palette) return NULL;
    raster->privateFlags |= rwRASTERPALETTELOCKEDREAD;
    if (mode & rwRASTERLOCKWRITE) raster->privateFlags |= rwRASTERPALETTELOCKEDWRITE;
    return raster->parent->palette;
}

RASTER_ABI RwRaster *RwRasterPopContext(void)
{
    if (!rasters.sp) { fail(E_RW_RASTERSTACKEMPTY); return NULL; }
    RwRaster *raster = rasters.stack[rasters.sp];
    rasters.stack[rasters.sp--] = NULL;
    return raster;
}

RASTER_ABI RwInt32 RwRasterGetNumLevels(RwRaster *raster)
{
    if (!(RwRasterGetFormat(raster) & rwRASTERFORMATMIPMAP)) return 1;
    RwInt32 count = 0;
    for (RwInt32 n = raster->width | raster->height; n > 0; n >>= 1) ++count;
    return count;
}

RASTER_ABI RwRaster *RwRasterShowRaster(RwRaster *raster, void *dev, RwUInt32 flags)
{
    RwStandardFunc RasterShowRasterFunc;

    RasterShowRasterFunc = rasters.services[rwSTANDARDRASTERSHOWRASTER];

    _rwResourcesPurge();

    if (RasterShowRasterFunc(raster, dev, flags))
    {
        return raster;
    }

    return NULL;
}

RASTER_ABI RwRaster *RwRasterSubRaster(RwRaster *subRaster, RwRaster *raster, RwRect *rect)
{
    if (!subRaster || !raster || !rect || !(subRaster->cFlags & rwRASTERDONTALLOCATE) ||
        subRaster->parent != subRaster || subRaster == raster->parent || subRaster->cpPixels ||
        subRaster->palette || LibrwRasterData(subRaster)->tex || ((RasterRecord *)subRaster - 1)->views ||
        rect->x < 0 || rect->y < 0 || rect->w <= 0 || rect->h <= 0 ||
        rect->x > raster->width - rect->w || rect->y > raster->height - rect->h ||
        rect->x > SHRT_MAX - raster->nOffsetX || rect->y > SHRT_MAX - raster->nOffsetY) return NULL;
    subRaster->width = rect->w;
    subRaster->height = rect->h;
    subRaster->nOffsetX = raster->nOffsetX + rect->x;
    subRaster->nOffsetY = raster->nOffsetY + rect->y;
    subRaster->stride = raster->stride;
    subRaster->depth = raster->depth;
    subRaster->cType = raster->cType;
    subRaster->cFormat = raster->cFormat;
    subRaster->parent = raster->parent;
    subRaster->palette = raster->parent->palette;
    LibrwRasterData(subRaster)->alpha = LibrwRasterData(raster)->alpha;
    LibrwRasterData(subRaster)->dxtFormat = LibrwRasterData(raster)->dxtFormat;
    ++((RasterRecord *)raster->parent - 1)->views;
    rwLinkListAddLLLink(&rasters.views, &((RasterRecord *)subRaster - 1)->viewLink);
    return subRaster;
}

/* Format queries also operate on stack-only RwRaster values. Never access
 * the private prefix until an actual raster has been allocated. */
RwBool LibrwRasterFormat(RwRaster *raster, RwInt32 flags)
{
    RwInt32 format = flags & rwRASTERFORMATMASK;
    RwInt32 pixel = format & rwRASTERFORMATPIXELFORMATMASK;
    raster->cType = flags & rwRASTERTYPEMASK;
    raster->cFlags = (RwUInt8)(flags & ~rwRASTERTYPEMASK);
    switch (raster->cType) {
    case rwRASTERTYPETEXTURE:
        if (!pixel) {
            format |= rwRASTERFORMAT8888;
            raster->depth = (format & (rwRASTERFORMATPAL4 | rwRASTERFORMATPAL8)) ? 8 : 32;
        } else if (format & (rwRASTERFORMATPAL4 | rwRASTERFORMATPAL8)) {
            if (pixel != rwRASTERFORMAT888 && pixel != rwRASTERFORMAT8888) return fail(E_RW_INVRASTERFORMAT);
            format = (format & ~rwRASTERFORMATPAL4) | rwRASTERFORMATPAL8;
            raster->depth = 8;
        } else {
            switch (pixel) {
            case rwRASTERFORMAT888: case rwRASTERFORMAT8888: raster->depth = 32; break;
            case rwRASTERFORMAT1555: case rwRASTERFORMAT4444:
            case rwRASTERFORMAT565: case rwRASTERFORMAT555: raster->depth = 16; break;
            case rwRASTERFORMATLUM8: raster->depth = 8; break;
            default: return fail(E_RW_INVRASTERFORMAT);
            }
        }
        break;
    case rwRASTERTYPECAMERATEXTURE:
        if (!format) format = rwRASTERFORMAT888;
        if (format != rwRASTERFORMAT888 && format != rwRASTERFORMAT8888) return fail(E_RW_INVRASTERFORMAT);
        raster->depth = 32;
        break;
    case rwRASTERTYPENORMAL: case rwRASTERTYPECAMERA:
        if (format && format != rwRASTERFORMAT8888) return fail(E_RW_INVRASTERFORMAT);
        format = rwRASTERFORMAT8888;
        raster->depth = 32;
        break;
    case rwRASTERTYPEZBUFFER:
        raster->depth = rasters.gpu.zDepth;
        if (format && !(format == rwRASTERFORMAT16 && raster->depth == 16)) return fail(E_RW_INVRASTERFORMAT);
        switch (raster->depth) {
        case 16: format = rwRASTERFORMAT16; break;
        case 24: format = rwRASTERFORMAT24; break;
        case 32: format = rwRASTERFORMAT32; break;
        default: return fail(E_RW_INVRASTERFORMAT);
        }
        break;
    default: return fail(E_RW_INVRASTERFORMAT);
    }
    raster->cFormat = format >> 8;
    return TRUE;
}

static RwBool prepareRaster(RasterRecord *record, RwRaster *raster, RwInt32 flags)
{
    if (!LibrwRasterFormat(raster, flags)) return FALSE;
    RwInt32 format = RwRasterGetFormat(raster);
    RwInt32 pixel = format & rwRASTERFORMATPIXELFORMATMASK;
    record->data.alpha = pixel == rwRASTERFORMAT8888 || pixel == rwRASTERFORMAT1555 || pixel == rwRASTERFORMAT4444;
    /* Managed textures retain their base level across mip locks. */
    if (raster->cType == rwRASTERTYPETEXTURE) raster->privateFlags |= keepBasePixels;
    if (!raster->width || !raster->height) {
        raster->cFlags = rwRASTERDONTALLOCATE;
        raster->stride = raster->width * 4;
        return TRUE;
    }
    if (raster->cType == rwRASTERTYPEZBUFFER) return TRUE;
    if (format & (rwRASTERFORMATPAL4 | rwRASTERFORMATPAL8)) {
        raster->stride = raster->width;
        raster->palette = RwMalloc(256 * sizeof(RwRGBA), rwMEMHINTDUR_EVENT | rwID_DRIVERMODULE);
        if (!raster->palette) return fail(E_RW_NOMEM);
        memset(raster->palette, 0, 256 * sizeof(RwRGBA));
    } else {
        raster->stride = raster->width * (raster->depth / 8);
    }
    if (raster->cType == rwRASTERTYPECAMERATEXTURE) {
        record->data.rt = rasters.gpu.createTarget(raster->width, raster->height, &record->borrowed);
        if (!record->data.rt || !record->borrowed) return FALSE;
        record->data.tex = record->borrowed;
    }
    return TRUE;
}

RASTER_ABI RwRaster *RwRasterCreate(RwInt32 width, RwInt32 height, RwInt32 depth, RwInt32 flags)
{
    if (!rasters.services || rasters.closing || width < 0 || height < 0 || width > INT_MAX / 4) return NULL;
    RasterRecord *record = rasters.store ? LibrwObjectNew(rasters.store) :
        RwFreeListAlloc(rasters.pool, rwMEMHINTDUR_EVENT | rwID_RASTERMODULE);
    if (!record) return NULL;
    *record = (RasterRecord){0};
    if (!rasters.store) rwLinkListAddLLLink(&rasters.live, &record->link);
    RwRaster *raster = (RwRaster *)(record + 1);
    *raster = (RwRaster){.width = width, .height = height, .depth = depth, .parent = raster};
    if (!prepareRaster(record, raster, flags) || !LibrwRegistryInit(LibrwRwRasterRegistry(), raster)) {
        releaseRaster(raster);
        return NULL;
    }
    return raster;
}

static RwBool upload(RwRaster *raster)
{
    RwInt32 w = raster->width, h = raster->height;
    RwUInt8 level = LibrwRasterData(raster)->lockedMipLevel;
    RwInt32 format = RwRasterGetFormat(raster);
    RwBool mips = (format & (rwRASTERFORMATMIPMAP | rwRASTERFORMATAUTOMIPMAP)) != 0;
    RwBool generate = !level && (format & rwRASTERFORMATAUTOMIPMAP);
    RwRGBA *rgba = RwMalloc((size_t)w * h * sizeof(*rgba), rwMEMHINTDUR_FUNCTION | rwID_RASTERMODULE);
    if (!rgba) return fail(E_RW_NOMEM);
    LibrwRasterReadRGBA(raster, rgba, w, h, (size_t)w * sizeof(*rgba));
    for (;;) {
        PortTexture *texture = rasters.gpu.upload(LibrwRasterData(raster)->tex, raster->originalWidth,
                                                raster->originalHeight, mips, level, rgba);
        if (!texture) { RwFree(rgba); return FALSE; }
        LibrwRasterSetTexture(raster, texture);
        if (!generate || (w == 1 && h == 1)) break;
        /* The upload consumes its source before returning. Downsample the
         * temporary RGBA copy, never the game's retained level zero. */
        RwInt32 nw = w > 1 ? w / 2 : 1, nh = h > 1 ? h / 2 : 1;
        for (RwInt32 y = 0; y < nh; ++y) {
            for (RwInt32 x = 0; x < nw; ++x) {
                const RwRGBA *a = rgba + (size_t)y * 2 * w + 2 * x;
                const RwRGBA *b = a + (h > 1 ? w : 0);
                RwRGBA *dest = rgba + (size_t)y * nw + x;
                for (int c = 0; c < 4; ++c) {
                    unsigned sum = ((const RwUInt8 *)a)[c] + ((const RwUInt8 *)&a[w > 1])[c] +
                                   ((const RwUInt8 *)b)[c] + ((const RwUInt8 *)&b[w > 1])[c];
                    ((RwUInt8 *)dest)[c] = (sum + 2) >> 2;
                }
            }
        }
        w = nw; h = nh; ++level;
    }
    RwFree(rgba);
    return TRUE;
}

RASTER_ABI RwUInt8 *RwRasterLock(RwRaster *raster, RwUInt8 level, RwInt32 mode)
{
    if (!raster || !rasters.services || !(mode & rwRASTERLOCKREADWRITE) ||
        (raster->depth != 8 && raster->depth != 16 && raster->depth != 32) ||
        (raster->privateFlags & rwRASTERPIXELLOCKED) || raster->cType == rwRASTERTYPEZBUFFER ||
        raster->width <= 0 || raster->height <= 0 || raster->width > INT_MAX / 4) return NULL;
    RasterRecord *record = (RasterRecord *)raster - 1;
    RwRaster *root = raster->parent;
    if (root != raster) {
        if (level || raster->nOffsetX > root->width - raster->width || raster->nOffsetY > root->height - raster->height ||
            !RwRasterLock(root, 0, mode)) return NULL;
        record->viewLock = TRUE;
        raster->stride = root->stride;
        raster->cpPixels = root->cpPixels + (size_t)raster->nOffsetY * root->stride + raster->nOffsetX * (root->depth / 8);
    } else {
        /* Validate and allocate before changing any level-zero state. */
        if (level >= 31 || !((raster->width | raster->height) >> level) ||
            (level && raster->cType == rwRASTERTYPECAMERA)) return NULL;
        RwInt32 w = raster->width >> level, h = raster->height >> level;
        if (!w) w = 1;
        if (!h) h = 1;
        RwInt32 stride = (RwRasterGetFormat(raster) & (rwRASTERFORMATPAL4 | rwRASTERFORMATPAL8)) ?
            w : w * (raster->depth / 8);
        if (stride <= 0 || (size_t)w * h > SIZE_MAX / 4) return NULL;
        RwUInt8 *pixels = level ? NULL : raster->cpPixels;
        if (!pixels) {
            pixels = RwMalloc((size_t)stride * h, rwMEMHINTDUR_EVENT | rwID_DRIVERMODULE);
            if (!pixels) return NULL;
            if (raster->cType == rwRASTERTYPECAMERA) {
                for (RwInt32 y = 0; y < h; ++y) {
                    RwUInt8 *row = pixels + (size_t)y * stride;
                    if (!rasters.gpu.readRow(h - y - 1, w, row)) { RwFree(pixels); return NULL; }
                    for (RwInt32 x = 0; x < w; ++x, row += 4) {
                        RwUInt8 red = row[0]; row[0] = row[2]; row[2] = red;
                    }
                }
            }
        }
        raster->originalWidth = raster->width;
        raster->originalHeight = raster->height;
        raster->originalStride = level ? raster->stride : stride;
        record->keptPixels = level ? raster->cpPixels : NULL;
        record->data.lockedMipLevel = level;
        raster->width = w;
        raster->height = h;
        raster->stride = stride;
        raster->cpPixels = pixels;
    }
    if (mode & rwRASTERLOCKREAD) raster->privateFlags |= rwRASTERPIXELLOCKEDREAD;
    if (mode & rwRASTERLOCKWRITE) raster->privateFlags |= rwRASTERPIXELLOCKEDWRITE;
    return raster->cpPixels;
}

RASTER_ABI RwRaster *RwRasterUnlock(RwRaster *raster)
{
    if (!raster || !(raster->privateFlags & rwRASTERPIXELLOCKED)) return raster;
    RasterRecord *record = (RasterRecord *)raster - 1;
    RwBool write = raster->privateFlags & rwRASTERPIXELLOCKEDWRITE;
    raster->privateFlags &= ~rwRASTERPIXELLOCKED;
    if (record->viewLock) {
        record->viewLock = FALSE;
        raster->cpPixels = NULL;
        return RwRasterUnlock(raster->parent) ? raster : NULL;
    }
    RwBool ok = TRUE;
    if (raster->cType == rwRASTERTYPECAMERA) rasters.gpu.restoreViewport(raster->width, raster->height);
    else if (write) ok = upload(raster);
    if (record->data.lockedMipLevel || !(raster->privateFlags & keepBasePixels)) {
        RwFree(raster->cpPixels);
        raster->cpPixels = record->keptPixels;
        record->keptPixels = NULL;
    }
    record->data.lockedMipLevel = 0;
    raster->width = raster->originalWidth;
    raster->height = raster->originalHeight;
    raster->stride = raster->originalStride;
    return ok ? raster : NULL;
}
