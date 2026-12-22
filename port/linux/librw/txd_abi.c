#include "txd_abi.h"
#include "registry.h"
#include "streams_abi.h"
#include <limits.h>
#include <string.h>
#include "RenderWare/src/plcore/badevice.h"

TXD_ABI RwInt32 RwTextureSetStreamAlwaysCallBack(RwUInt32 id, RwPluginDataChunkAlwaysCallBack cb)
{
    return _rwPluginRegistryAddPlgnStrmlwysCB(LibrwRwTextureRegistry(), id, cb);
}

TXD_ABI RwInt32 RwTexDictionarySetStreamAlwaysCallBack(RwUInt32 id, RwPluginDataChunkAlwaysCallBack cb)
{
    return _rwPluginRegistryAddPlgnStrmlwysCB(LibrwRwTexDictionaryRegistry(), id, cb);
}

/* A non-native texture reference contains its sampling word, two padded
 * names and a registry extension. It does not own the device raster. */
TXD_ABI RwUInt32 RwTextureStreamGetSize(const RwTexture *texture)
{
    if (!texture) return 0;
    const RwInt32 extra = _rwPluginRegistryGetSize(LibrwRwTextureRegistry(), texture);
    const RwUInt32 fixed = 4 * rwCHUNKHEADERSIZE + sizeof(RwUInt32) +
                           _rwStringStreamGetSize(texture->name) + _rwStringStreamGetSize(texture->mask);
    return extra < 0 || (RwUInt32)extra > INT_MAX - fixed ? 0 : fixed + extra;
}
TXD_ABI const RwTexture *RwTextureStreamWrite(const RwTexture *texture, RwStream *stream)
{
    RwUInt32 size = RwTextureStreamGetSize(texture);
    if (!size || !stream) return NULL;
    RwInt32 word = texture->filterAddressing & (rwTEXTUREFILTERMODEMASK | rwTEXTUREADDRESSINGMASK);
    if (texture->raster && !(RwRasterGetFormat(texture->raster) & rwRASTERFORMATAUTOMIPMAP))
        word |= rwTEXTURESTREAMFLAGSUSERMIPMAPS << 16;
    if (!RwStreamWriteChunkHeader(stream, rwID_TEXTURE, size) ||
        !RwStreamWriteChunkHeader(stream, rwID_STRUCT, sizeof(word)) || !RwStreamWriteInt32(stream, &word, sizeof(word)) ||
        !_rwStringStreamWrite(texture->name, stream) || !_rwStringStreamWrite(texture->mask, stream) ||
        !_rwPluginRegistryWriteDataChunks(LibrwRwTextureRegistry(), stream, texture)) return NULL;
    return texture;
}

/* The former backend serialized a zeroed descriptor (including a host pointer).
 * Emit a D3D9 STRUCT only for a complete, retained, single-level PC raster. */
static RwUInt32 nativeSize(const RwTexture *texture)
{
    const RwRaster *r = texture->raster;
    if (!r || r->parent != r || r->cType != rwRASTERTYPETEXTURE || !r->cpPixels || r->depth != 32 ||
        r->width <= 0 || r->width > 65535 || r->height <= 0 || r->height > 65535 ||
        r->stride != r->width * 4 || r->height > (INT_MAX - 104) / r->stride ||
        (r->privateFlags & rwRASTERPIXELLOCKED) || !memchr(texture->name, 0, sizeof(texture->name)) ||
        !memchr(texture->mask, 0, sizeof(texture->mask))) return 0;
    int format = RwRasterGetFormat(r);
    if (format != rwRASTERFORMAT888 && format != rwRASTERFORMAT8888) return 0;
    return rwCHUNKHEADERSIZE + 92 + r->stride * r->height;
}

static RwBool writeNative(RwStream *stream, const RwTexture *texture)
{
    const RwRaster *r = texture->raster;
    RwUInt32 desc[23] = {rwID_PCD3D9, texture->filterAddressing};
    memcpy(&desc[2], texture->name, strlen(texture->name));
    memcpy(&desc[10], texture->mask, strlen(texture->mask));
    desc[18] = RwRasterGetFormat(r);
    RwBool alpha = desc[18] == rwRASTERFORMAT8888;
    desc[19] = alpha ? 21 : 22;
    desc[20] = (RwUInt32)r->width | ((RwUInt32)r->height << 16);
    desc[21] = 32 | (1 << 8) | (rwRASTERTYPETEXTURE << 16) | (alpha << 24);
    desc[22] = r->stride * r->height;
    return RwStreamWriteChunkHeader(stream, rwID_STRUCT, sizeof(desc) + desc[22]) &&
           RwStreamWrite(stream, desc, sizeof(desc)) && RwStreamWrite(stream, r->cpPixels, desc[22]);
}

static RwUInt16 deviceId(void)
{
    RwUInt32 id = 0;
    _rwDeviceSystemRequest(&RWSRCGLOBAL(dOpenDevice), rwDEVICESYSTEMGETID, &id, NULL, 0);
    return id & 255;
}

/* Traverse reader-owned PC registries without importing executable adapters. */
static RwInt32 pluginSize(const RwPluginRegistry *reg, const void *object)
{
    RwInt32 total = 0;
    for (const RwPluginRegEntry *e = LibrwFirstEntry(reg); e; e = LibrwNextEntry(e)) {
        if (!e->getSizeCB) continue;
        RwInt32 bytes = e->getSizeCB(object, e->offset, e->size);
        if (bytes <= 0) continue;
        if (bytes > INT_MAX - (RwInt32)rwCHUNKHEADERSIZE - total) return -1;
        total += rwCHUNKHEADERSIZE + bytes;
    }
    return total;
}

static RwBool writePlugins(const RwPluginRegistry *reg, RwStream *stream, const void *object)
{
    RwInt32 remaining = pluginSize(reg, object);
    if (remaining < 0 || !RwStreamWriteChunkHeader(stream, rwID_EXTENSION, remaining)) return FALSE;
    for (const RwPluginRegEntry *e = LibrwFirstEntry(reg); e; e = LibrwNextEntry(e)) {
        if (!e->getSizeCB) continue;
        RwInt32 bytes = e->getSizeCB(object, e->offset, e->size);
        if (bytes <= 0) continue;
        if (!e->writeCB || bytes > remaining - (RwInt32)rwCHUNKHEADERSIZE ||
            !RwStreamWriteChunkHeader(stream, e->pluginID, bytes) ||
            !e->writeCB(stream, bytes, object, e->offset, e->size)) return FALSE;
        remaining -= rwCHUNKHEADERSIZE + bytes;
    }
    return remaining == 0;
}

#define textureTKList (*LibrwRwTextureRegistry())
#define texDictTKList (*LibrwRwTexDictionaryRegistry())
#define rwTEXDICTIONARYSTREAMMAXTEXTURES 0x10000

typedef struct rwStreamTexDictionary {
    RwUInt16 numTextures;
    RwUInt16 deviceId;
} rwStreamTexDictionary;

typedef struct nativeTextureWriteInfo {
    union { RwStream *stream; RwUInt32 size; } u;
    RwBool allOK;
    RwUInt32 count;
} nativeTextureWriteInfo;

/* Include the native and extension headers, rejecting stream-size overflow. */
static RwBool textureSize(const RwTexture *texture, RwUInt32 *size)
{
    RwUInt32 native = nativeSize(texture);
    RwInt32 plugins = pluginSize(&textureTKList, texture);
    if (!native || plugins < 0 ||
        (RwUInt32)plugins > (RwUInt32)INT_MAX - 2 * rwCHUNKHEADERSIZE ||
        native > (RwUInt32)INT_MAX - 2 * rwCHUNKHEADERSIZE - (RwUInt32)plugins) return FALSE;
    *size = native + 2 * rwCHUNKHEADERSIZE + (RwUInt32)plugins;
    return TRUE;
}

static RwTexture *addNativeTextureSize(RwTexture *texture, void *data)
{
    nativeTextureWriteInfo *info = data;
    RwUInt32 length;
    if (++info->count >= rwTEXDICTIONARYSTREAMMAXTEXTURES ||
        !textureSize(texture, &length) || info->u.size > (RwUInt32)INT_MAX - length) {
        info->allOK = FALSE;
        return NULL;
    }
    info->u.size += length;
    return texture;
}

TXD_ABI RwUInt32 RwTexDictionaryStreamGetSize(const RwTexDictionary *texDict)
{
    if (!texDict) return 0;
    nativeTextureWriteInfo info;

    info.count = 0;
    info.u.size = rwCHUNKHEADERSIZE + sizeof(rwStreamTexDictionary);

    info.allOK = TRUE;
    RwTexDictionaryForAllTextures(texDict, addNativeTextureSize, &info);

    if (!info.allOK)
    {
        return 0;
    }

    RwInt32 plugins = pluginSize(&texDictTKList, texDict);
    if (plugins < 0 || (RwUInt32)plugins > (RwUInt32)INT_MAX - rwCHUNKHEADERSIZE ||
        info.u.size > (RwUInt32)INT_MAX - rwCHUNKHEADERSIZE - (RwUInt32)plugins)
        return 0;
    info.u.size += rwCHUNKHEADERSIZE + (RwUInt32)plugins;

    return info.u.size;
}

static RwTexture *countTexturesInDictionary(RwTexture *texture, void *data)
{
    RwUInt32 *countPtr = (RwUInt32 *)data;
    RwUInt32 count = *countPtr;

    *countPtr = count + 1;

    return texture;
}

static RwTexture *writeNativeTexture(RwTexture *texture, void *data)
{
    nativeTextureWriteInfo *info = (nativeTextureWriteInfo *)data;
    RwUInt32 length;

    if (!textureSize(texture, &length))
    {
        info->allOK = FALSE;
        return NULL;
    }

    length -= rwCHUNKHEADERSIZE;

    if (!RwStreamWriteChunkHeader(info->u.stream, rwID_TEXTURENATIVE, length))
    {
        info->allOK = FALSE;
        return NULL;
    }

    if (!writeNative(info->u.stream, texture))
    {
        info->allOK = FALSE;
        return NULL;
    }

    if (!writePlugins(&textureTKList, info->u.stream, texture))
    {
        info->allOK = FALSE;
        return NULL;
    }

    return texture;
}

/* Preserve the PC TXD chunk layout and device callback failure semantics. */
TXD_ABI const RwTexDictionary *RwTexDictionaryStreamWrite(const RwTexDictionary *texDict, RwStream *stream)
{
    rwStreamTexDictionary binTexDict;
    nativeTextureWriteInfo info;
    RwUInt32 length;
    RwUInt32 count;
    if (!texDict || !stream) return NULL;

    count = 0;
    binTexDict.numTextures = 0;
    RwTexDictionaryForAllTextures(texDict, countTexturesInDictionary, &count);

    /* not in Android's source, but in this binary: the count has to fit in the stream's 16 bits */
    if (count >= rwTEXDICTIONARYSTREAMMAXTEXTURES)
    {
        return NULL;
    }

    length = RwTexDictionaryStreamGetSize(texDict);
    if (!length)
    {
        return NULL;
    }

    if (!RwStreamWriteChunkHeader(stream, rwID_TEXDICTIONARY, length))
    {
        return NULL;
    }

    if (!RwStreamWriteChunkHeader(stream, rwID_STRUCT, sizeof(binTexDict)))
    {
        return NULL;
    }

    binTexDict.numTextures = (RwUInt16)count;
    binTexDict.deviceId = deviceId();

    (void)RwMemLittleEndian32(&binTexDict, sizeof(binTexDict));
    if (!RwStreamWrite(stream, &binTexDict, sizeof(binTexDict)))
    {
        return NULL;
    }

    info.u.stream = stream;
    info.allOK = TRUE;
    RwTexDictionaryForAllTextures(texDict, writeNativeTexture, &info);

    if (!info.allOK || !writePlugins(&texDictTKList, stream, texDict))
    {
        info.allOK = FALSE;
    }

    if (!info.allOK)
    {
        return NULL;
    }

    return texDict;
}

TXD_ABI RwTexDictionary *RwTexDictionaryStreamRead(RwStream *stream)
{
    rwStreamTexDictionary header;
    RwUInt32 size, version;
    if (!stream || !RwStreamFindChunk(stream, rwID_STRUCT, &size, &version) ||
        size != sizeof(header) || version < rwLIBRARYBASEVERSION || version > rwLIBRARYCURRENTVERSION ||
        RwStreamRead(stream, &header, sizeof(header)) != sizeof(header)) return NULL;
    RwUInt16 id = deviceId();
    if (id && header.deviceId && id != header.deviceId) return NULL;
    RwTexDictionary *dict = RwTexDictionaryCreate();
    if (!dict) return NULL;
    for (unsigned i = 0; i < header.numTextures; ++i) {
        RwChunkHeaderInfo h;
        if (!RwStreamReadChunkHeaderInfo(stream, &h) || h.type != rwID_TEXTURENATIVE ||
            h.version < rwLIBRARYBASEVERSION || h.version > rwLIBRARYCURRENTVERSION) goto fail;
        RwTexture *texture = LibrwReadNativeTexture(stream, h.length, TRUE);
        if (!texture) goto fail;
        RwTexDictionaryAddTexture(dict, texture);
    }
    if (stream->type == rwSTREAMMEMORY) {
        /* A missing extension must not match a later dictionary's plugin chunk. */
        RwChunkHeaderInfo h;
        if (RwStreamReadChunkHeaderInfo(stream, &h) && h.type == rwID_EXTENSION &&
            h.version >= rwLIBRARYBASEVERSION && h.version <= rwLIBRARYCURRENTVERSION &&
            LibrwRegistryReadMemory(&texDictTKList, stream, h.length, dict)) return dict;
    } else if (_rwPluginRegistryReadDataChunks(&texDictTKList, stream, dict)) return dict;
fail:
    RwTexDictionaryDestroy(dict);
    return NULL;
}
