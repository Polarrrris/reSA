#include "txd_abi.h"
#include "device_abi.h"
#include "native_import.h"
#include <stdio.h>
#include <stdlib.h>
#include "registry.h"
#include <limits.h>
#include <string.h>

/* PC wire data is little endian and may be unaligned. */
static RwUInt32 word(const RwUInt8 *data)
{
    RwUInt32 value;
    memcpy(&value, data, sizeof(value));
    return value;
}

static RwBool versionOK(RwUInt32 version)
{
    return version >= rwLIBRARYBASEVERSION && version <= rwLIBRARYCURRENTVERSION;
}

static RwTexture *finish(RwRaster *raster, const RwUInt8 *names, RwUInt32 sampler)
{
    RwTexture *tex = RwTextureCreate(raster);
    if (!tex) {
        RwRasterDestroy(raster);
        return NULL;
    }
    RwTextureSetName(tex, (const char *)names);
    RwTextureSetMaskName(tex, (const char *)names + 32);
    tex->filterAddressing = sampler & (rwTEXTUREFILTERMODEMASK | rwTEXTUREADDRESSINGMASK);
    return tex;
}

/* Uncompressed PC rows use the game's BGRX/BGRA layout. Only the raster
 * upload path converts to RGBA, and retains an independent CPU base. */
static RwTexture *readBGRA(const RwUInt8 *data, RwUInt32 length)
{
    RwUInt32 wh = word(data + 80), w = wh & 65535, h = wh >> 16;
    RwBool alpha = word(data + 76) == nativeA8R8G8B8;
    if (!w || !h || h > INT_MAX / 4 / w || length < 92 || length - 92 != w * h * 4 ||
        word(data + 88) != length - 92 || data[86] != rwRASTERTYPETEXTURE) return NULL;
    RwRaster *r = RwRasterCreate(w, h, 32, rwRASTERTYPETEXTURE |
                                 (alpha ? rwRASTERFORMAT8888 : rwRASTERFORMAT888));
    if (!r) return NULL;
    RwUInt8 *dst = RwRasterLock(r, 0, rwRASTERLOCKWRITE | rwRASTERLOCKNOFETCH);
    if (!dst) { RwRasterDestroy(r); return NULL; }
    memcpy(dst, data + 92, length - 92);
    if (!RwRasterUnlock(r)) { RwRasterDestroy(r); return NULL; }
    return finish(r, data + 8, word(data + 4));
}

/* The ES2 descriptor is always 20 bytes, not sizeof a pointer-bearing host struct.
 * Only consume layouts that actually contain the 16-bit rows used by the adapter. */
static RwTexture *readMobile(const RwUInt8 *data, RwUInt32 length)
{
    if (length < 116) return NULL;
    const RwUInt8 *info = data + 96;
    unsigned count = info[0], wh = word(info + 4), w = wh & 65535, h = wh >> 16;
    RwUInt32 table = word(info + 8) ? count * 4 : 0, bytes = word(info + 12);
    if (!count || count > 16 || info[1] || !w || !h || length - 116 != bytes || table > bytes) return NULL;
    const RwUInt8 *levels = info + 20;
    RwUInt32 pos = table;
    for (unsigned i = 0; i < count; ++i) {
        if (!((w | h) >> i)) return NULL;
        unsigned x = (w >> i) ? w >> i : 1, y = (h >> i) ? h >> i : 1;
        if (y > (bytes - pos) / 2 / x || (table && word(levels + 4*i) != x*y*2)) return NULL;
        pos += x*y*2;
    }
    if (pos != bytes) return NULL;
    int format = !table && info[2] ? rwRASTERFORMAT4444 : rwRASTERFORMAT565;
    RwRaster *r = RwRasterCreate(w, h, 16, rwRASTERTYPETEXTURE | format | (count > 1 ? rwRASTERFORMATMIPMAP : 0));
    if (!r) return NULL;
    pos = table;
    for (unsigned i = 0; i < count; ++i) {
        RwUInt8 *dst = RwRasterLock(r, i, rwRASTERLOCKWRITE | rwRASTERLOCKNOFETCH);
        if (!dst) goto fail;
        unsigned size = r->stride * r->height;
        memcpy(dst, levels + pos, size);
        pos += size;
        if (!RwRasterUnlock(r)) goto fail;
    }
    return finish(r, data + 32, rwFILTERLINEARMIPLINEAR | ((word(data+8) & 15) << 8) |
                                ((word(data+12) & 15) << 12));
fail:
    RwRasterDestroy(r);
    return NULL;
}

static RwUInt32 levelSize(LibrwNativeFormat format, unsigned w, unsigned h)
{
    if (format == LIBRW_RGBA8) return w * h * 4;
    return LibrwDxtBytes(format, w, h);
}

RwBool LibrwUploadLevel(RwRaster *raster, const LibrwNativeMip *mip)
{
    const LibrwDevice *device = LibrwActiveDevice();
    LibrwRasterState *state = LibrwRasterData(raster);
    if (!device || !device->raster.uploadNative || !state || !mip->pixels || !mip->bytes ||
        mip->level >= mip->levels || !!state->tex != !!mip->level ||
        levelSize(mip->format, mip->width, mip->height) != mip->bytes) return FALSE;
    PortTexture *handle = device->raster.uploadNative(state->tex, mip);
    if (!handle) return FALSE;
    LibrwRasterSetTexture(raster, handle);
    return TRUE;
}

static LibrwNativeFormat blockFormat(unsigned dxt, RwBool alpha)
{
    if (dxt == 1) return alpha ? LIBRW_DXT1A : LIBRW_DXT1;
    return dxt == 3 ? LIBRW_DXT3 : LIBRW_DXT5;
}

/* The Xbox header gives a total payload, not per-level lengths. As in the
 * original adapter only the compressed base is uploaded. The remaining bytes
 * may include padding. Raw/swizzled data has no linear unlock interpretation. */
static RwRaster *readXbox(const RwUInt8 *data, unsigned length, unsigned w, unsigned h)
{
    if (length < 92) return NULL;
    unsigned flags = word(data + 72), alpha = word(data + 76) & 65535, cube = word(data + 76) >> 16;
    unsigned palette = flags & rwRASTERFORMATPAL4 ? 128 : flags & rwRASTERFORMATPAL8 ? 1024 : 0;
    unsigned size = word(data + 88), dxt = data[87];
    if ((flags & ~rwRASTERFORMATMASK) || alpha > 1 || cube > 1) return NULL;
    if (palette > length - 92 || size != length - 92 - palette || (cube && size)) return NULL;
    if (dxt == 0x0c) dxt = 1;
    else if (dxt == 0x0f) dxt = flags == (rwRASTERFORMAT8888 | rwRASTERFORMATMIPMAP) ? 5 : 3;
    else if (dxt > 1) dxt = 5;
    RwRaster *r = RwRasterCreate(w, h, data[84], rwRASTERTYPETEXTURE | flags);
    if (!r) return NULL;
    LibrwRasterState *state = LibrwRasterData(r);
    state->alpha = alpha;
    state->cube = cube;
    state->dxtFormat = dxt;
    if (palette) {
        RwUInt8 *dst = RwRasterLockPalette(r, rwRASTERLOCKWRITE);
        if (!dst) goto fail;
        memcpy(dst, data + 92, palette);
        if (!RwRasterUnlockPalette(r)) goto fail;
    }
    if (!cube && dxt) {
        LibrwNativeFormat format = blockFormat(dxt, alpha);
        LibrwNativeMip mip = {format, w, h, 0, 1, levelSize(format, w, h), data + 92 + palette};
        if (mip.bytes > size || !LibrwUploadLevel(r, &mip)) goto fail;
    } else if (!cube && size < (size_t)r->stride * h) goto fail;
    return r;
fail:
    RwRasterDestroy(r);
    return NULL;
}

/* D3D8 uses the raster's normal pixel conversion. Luminance is promoted to
 * opaque RGB. Supply stored levels explicitly, never generate over them. */
static RwBool writeLevel(RwRaster *r, unsigned level, const RwUInt8 *src, unsigned bytes, RwBool luminance)
{
    RwUInt8 *dst = RwRasterLock(r, level, rwRASTERLOCKWRITE | rwRASTERLOCKNOFETCH);
    if (!dst) return FALSE;
    if (luminance) {
        if ((size_t)r->stride * r->height != bytes * 4u) return FALSE;
        for (unsigned i = 0; i < bytes; ++i) {
            memset(dst + i * 4, src[i], 3);
            dst[i * 4 + 3] = 255;
        }
    } else {
        if ((size_t)r->stride * r->height != bytes) return FALSE;
        memcpy(dst, src, bytes);
    }
    return RwRasterUnlock(r) != NULL;
}

static RwBool uploadD3D9(RwRaster *r, LibrwNativeMip mip, RwBool swap)
{
    if (mip.format != LIBRW_RGBA8) return LibrwUploadLevel(r, &mip);
    /* Preserve the exact lock image, including the X byte. Swap only the
     * temporary upload; memory streams may be read-only or reused. */
    if (!mip.level && !LibrwRasterKeepBase(r, mip.pixels, mip.bytes)) return FALSE;
    if (!swap) return LibrwUploadLevel(r, &mip);
    RwUInt8 *rgba = RwMalloc(mip.bytes, rwID_TEXTURE | rwMEMHINTDUR_FUNCTION);
    if (!rgba) return FALSE;
    const RwUInt8 *src = mip.pixels;
    for (unsigned i = 0; i < mip.bytes; i += 4) {
        rgba[i] = src[i + 2];
        rgba[i + 1] = src[i + 1];
        rgba[i + 2] = src[i];
        rgba[i + 3] = src[i + 3];
    }
    mip.pixels = rgba;
    RwBool ok = LibrwUploadLevel(r, &mip);
    RwFree(rgba);
    return ok;
}

static RwRaster *readD3D(const RwUInt8 *data, unsigned length, unsigned w, unsigned h)
{
    unsigned flags = word(data + 72), code = word(data + 76), levels = data[85];
    RwBool pc9 = word(data) == rwID_PCD3D9, cube = pc9 && (data[87] & 2);
    RwBool luminance = FALSE, alpha = (data[87] & 1) || code == nativeA8R8G8B8 || code == nativeDXT3 || code == nativeDXT5;
    LibrwNativeFormat format = LIBRW_RGBA8;
    unsigned pixel = alpha ? rwRASTERFORMAT8888 : rwRASTERFORMAT888;
    unsigned bits = levels > 1 ? rwRASTERFORMATMIPMAP : 0, bytes = 4;
    if (!pc9) {
        /* The D3D8 driver did not decode DXT or consume a palette. */
        if (data[87] || (flags & (rwRASTERFORMATPAL4 | rwRASTERFORMATPAL8))) return NULL;
        pixel = flags & rwRASTERFORMATPIXELFORMATMASK;
        switch (pixel) {
        case rwRASTERFORMATDEFAULT: pixel = rwRASTERFORMAT8888; break;
        case rwRASTERFORMATLUM8: luminance = TRUE; pixel = rwRASTERFORMAT888; bytes = 1; break;
        case rwRASTERFORMAT1555: case rwRASTERFORMAT555:
        case rwRASTERFORMAT565: case rwRASTERFORMAT4444: bytes = 2; break;
        case rwRASTERFORMAT888: case rwRASTERFORMAT8888: break;
        default: return NULL;
        }
        bits = rwRASTERFORMATMIPMAP;
    } else if (cube) {
        /* The compatibility path accepted only one raster-sized face. */
        if (flags != (pixel | bits)) return NULL;
    } else if (code == nativeDXT1 || code == nativeDXT3 || code == nativeDXT5) {
        format = blockFormat(code == nativeDXT1 ? 1 : code == nativeDXT3 ? 3 : 5, alpha);
    } else if (code != nativeA8R8G8B8 && code != nativeX8R8G8B8 && data[84] != 32) return NULL;

    LibrwNativeMip mips[16];
    unsigned pos = 88;
    for (unsigned i = 0; i < levels; ++i) {
        unsigned x = w >> i, y = h >> i;
        if ((!x && !y) || length - pos < 4) return NULL;
        if (!x) x = 1;
        if (!y) y = 1;
        unsigned size = pc9 ? levelSize(format, x, y) : x*y*bytes;
        if (!size || word(data + pos) != size || size > length - pos - 4) return NULL;
        mips[i] = (LibrwNativeMip){format, x, y, i, levels, size, data + pos + 4};
        pos += size + 4;
    }
    if (pos != length) return NULL;
    RwRaster *r = RwRasterCreate(w, h, data[84], rwRASTERTYPETEXTURE | pixel | bits);
    if (!r) return NULL;
    if (pc9 && !cube) LibrwRasterData(r)->dxtFormat = (RwUInt8)code;
    for (unsigned i = 0; i < levels; ++i) {
        RwBool ok = pc9 && !cube ? uploadD3D9(r, mips[i], code == nativeA8R8G8B8 || code == nativeX8R8G8B8) :
                                   writeLevel(r, i, mips[i].pixels, mips[i].bytes, luminance);
        if (!ok) { RwRasterDestroy(r); return NULL; }
    }
    if (!pc9) r->cFormat |= rwRASTERFORMATAUTOMIPMAP >> 8;
    return r;
}

static RwTexture *decode(RwStream *view, RwUInt32 length)
{
    RwStreamMemory *mem = &view->Type.memory;
    const RwUInt8 *data = mem->memBlock + mem->position;
    if (length < 4) return NULL;
    RwUInt32 platform = word(data);
    if (platform > rwID_PCD3D9 && platform <= rwID_PCD3D9 + 4) return readMobile(data, length);
    if (platform != rwID_PCD3D9 && platform != rwID_PCD3D8 && platform != rwID_XBOX) return NULL;
    if (length < 88 || !memchr(data + 8, 0, 32) || !memchr(data + 40, 0, 32) ||
        !data[85] || data[85] > 16 || data[86] != rwRASTERTYPETEXTURE) return NULL;
    unsigned wh = word(data + 80), w = wh & 65535, h = wh >> 16;
    if (!w || !h || h > INT_MAX / 4 / w) return NULL;
    RwRaster *raster = NULL;
    if (platform == rwID_PCD3D9) {
        RwUInt32 format = word(data + 76);
        if ((format == nativeA8R8G8B8 || format == nativeX8R8G8B8) && data[84] == 32 && data[85] == 1 && !(data[87] & 2))
            return readBGRA(data, length);
        const char *setting = getenv("GTASA_LIBRW_WORLD");
        if (setting && !strcmp(setting, "1")) {
            int levels = LibrwImportWorld(mem->memBlock, length + rwCHUNKHEADERSIZE, &raster);
            if (levels < 0) return NULL;
            if (levels) {
                RwTexture *texture = finish(raster, data + 8, word(data + 4));
                static RwBool traced[2];
                unsigned chain = levels > 1;
                if (texture && !traced[chain] && getenv("GTASA_PORT_TRACE")) {
                    fprintf(stderr, "librw-world: streamed %s (%s, %d %s)\n", texture->name,
                            chain ? "mip chain" : "single", levels, chain ? "levels" : "level");
                    traced[chain] = TRUE;
                }
                return texture;
            }
        }
    }
    raster = platform == rwID_XBOX ? readXbox(data, length, w, h) : readD3D(data, length, w, h);
    return raster ? finish(raster, data + 8, word(data + 4)) : NULL;
}

RwTexture *LibrwReadNativeTexture(RwStream *stream, RwUInt32 size, RwBool plugins)
{
    if (!stream || size < rwCHUNKHEADERSIZE || size > INT_MAX) return NULL;
    RwStream view = {.type = rwSTREAMMEMORY, .accessType = rwSTREAMREAD};
    RwStreamMemory *mem = &view.Type.memory;
    RwUInt8 *copy = NULL;
    if (stream->type == rwSTREAMMEMORY) {
        RwStreamMemory *src = &stream->Type.memory;
        if (!src->memBlock || src->position > src->nSize || size > src->nSize - src->position) return NULL;
        mem->memBlock = src->memBlock + src->position;
        src->position += size;
    } else {
        copy = RwMalloc(size, rwID_TEXTURE | rwMEMHINTDUR_FUNCTION);
        if (!copy) return NULL;
        if (RwStreamRead(stream, copy, size) != size) { RwFree(copy); return NULL; }
        mem->memBlock = copy;
    }
    mem->nSize = size;
    RwTexture *texture = NULL;
    RwChunkHeaderInfo h;
    if (!RwStreamReadChunkHeaderInfo(&view, &h) || !versionOK(h.version) || h.type != rwID_STRUCT ||
        h.length > size - rwCHUNKHEADERSIZE) goto done;
    texture = decode(&view, h.length);
    if (texture && plugins) {
        mem->position = rwCHUNKHEADERSIZE + h.length;
        mem->nSize = size;
        if (!RwStreamReadChunkHeaderInfo(&view, &h) || !versionOK(h.version) || h.type != rwID_EXTENSION ||
            h.length != size - mem->position ||
            !LibrwRegistryReadMemory(LibrwRwTextureRegistry(), &view, h.length, texture)) {
            RwTextureDestroy(texture);
            texture = NULL;
        }
    }
done:
    if (copy) RwFree(copy);
    return texture;
}
