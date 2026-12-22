#include "materials_abi.h"
#include "registry.h"
#include "RenderWare/src/plcore/batkreg.h"
#include <limits.h>
#include <stdint.h>
#include <string.h>

#define MATERIAL_ABI __attribute__((visibility("default")))
static _Thread_local RwSurfaceProperties defaultSurface = {1.0f, 1.0f, 1.0f};

const RwSurfaceProperties *LibrwMaterialDefaultSurface(void)
{
    return &defaultSurface;
}

MATERIAL_ABI void _rpMaterialSetDefaultSurfaceProperties(const RwSurfaceProperties *surface)
{
    defaultSurface = surface ? *surface : (RwSurfaceProperties){1.0f, 1.0f, 1.0f};
}

/* Stack the rights state so plugin callbacks may recursively import materials. */
typedef struct MaterialRights {
    RwUInt32 plugin, value;
    struct MaterialRights *previous;
} MaterialRights;
static _Thread_local MaterialRights *activeRights;

MATERIAL_ABI RwStream *_rpReadMaterialRights(RwStream *stream, RwInt32 length,
                                            void *object, RwInt32 offset, RwInt32 size)
{
    RwInt32 words[2] = {0, 0};
    (void)object; (void)offset; (void)size;
    if (!activeRights || (length != 4 && length != 8) ||
        !RwStreamReadInt32(stream, words, (RwUInt32)length)) return NULL;
    activeRights->plugin = (RwUInt32)words[0];
    activeRights->value = (RwUInt32)words[1];
    return stream;
}

static RwBool chunk(RwStream *stream, RwUInt32 type, RwUInt32 *bytes)
{
    RwUInt32 version;
    return RwStreamFindChunk(stream, type, bytes, &version) &&
        version >= rwLIBRARYBASEVERSION && version <= rwLIBRARYCURRENTVERSION;
}

static RwBool readInfo(RwStream *stream, RpMaterialChunkInfo *wire, RwInt32 *consumed,
                       const RwSurfaceProperties *legacy)
{
    RwUInt32 bytes;
    const RwUInt32 prefix = offsetof(RpMaterialChunkInfo, surfaceProps);
    if (!stream || !wire || !chunk(stream, rwID_STRUCT, &bytes) ||
        (bytes != prefix && bytes != sizeof(*wire))) return FALSE;
    *wire = (RpMaterialChunkInfo){0};
    if (RwStreamRead(stream, wire, bytes) != bytes) return FALSE;
    RwRGBA color = wire->color;
    (void)RwMemNative32(wire, bytes);
    wire->color = color;
    if (bytes == prefix) wire->surfaceProps = *legacy;
    else (void)RwMemFloat32ToReal(&wire->surfaceProps, sizeof(wire->surfaceProps));
    if (consumed) *consumed = rwCHUNKHEADERSIZE + bytes;
    return TRUE;
}

MATERIAL_ABI RpMaterialChunkInfo *_rpMaterialChunkInfoRead(RwStream *stream, RpMaterialChunkInfo *info,
                                                          RwInt32 *consumed)
{
    const RwSurfaceProperties legacy = {1, 1, 1};
    return readInfo(stream, info, consumed, &legacy) ? info : NULL;
}

MATERIAL_ABI RpMaterial *RpMaterialStreamRead(RwStream *stream)
{
    RpMaterialChunkInfo wire;
    if (!readInfo(stream, &wire, NULL, &defaultSurface)) return NULL;
    RpMaterial *material = RpMaterialCreate();
    if (!material) return NULL;
    material->color = wire.color;
    material->surfaceProps = wire.surfaceProps;
    if (wire.textured) {
        if (!chunk(stream, rwID_TEXTURE, NULL)) goto fail;
        /* A missing texture is permitted by the original material reader. */
        material->texture = RwTextureStreamRead(stream);
    }
    MaterialRights rights = {0, 0, activeRights};
    activeRights = &rights;
    RwBool ok = _rwPluginRegistryReadDataChunks(LibrwMaterialRegistry(), stream, material) != NULL;
    activeRights = rights.previous;
    if (!ok) goto fail;
    if (rights.plugin)
        _rwPluginRegistryInvokeRights(LibrwMaterialRegistry(), rights.plugin, material, rights.value);
    return material;
fail:
    RpMaterialDestroy(material);
    return NULL;
}

MATERIAL_ABI RpMaterialList *_rpMaterialListStreamRead(RwStream *stream, RpMaterialList *list)
{
    RwUInt32 bytes;
    RwInt32 count, *indices = NULL;
    if (!stream || !list || list->materials || list->numMaterials || !chunk(stream, rwID_STRUCT, &bytes) || bytes < sizeof(count) ||
        !RwStreamReadInt32(stream, &count, sizeof(count)) || count < 0 ||
        (RwUInt32)count > (bytes - sizeof(count)) / sizeof(*indices) ||
        (size_t)count > UINT32_MAX / sizeof(RpMaterial *)) return NULL;
    /* Own the complete list allocation here; do not import PC reserve helpers. */
    *list = (RpMaterialList){0};
    if (count) {
        indices = RwMalloc((RwUInt32)count * sizeof(*indices), rwMEMHINTDUR_FUNCTION | rwID_MATERIALMODULE);
        if (!indices) return NULL;
        if (!RwStreamReadInt32(stream, indices, (RwUInt32)count * sizeof(*indices))) goto fail;
        if (!_rpMaterialListSetSize(list, count)) goto fail;
    }
    bytes -= sizeof(count) + (RwUInt32)count * sizeof(*indices);
    if (bytes && !RwStreamSkip(stream, bytes)) goto fail;
    for (RwInt32 i = 0; i < count; ++i) {
        RpMaterial *material;
        if (indices[i] < 0) {
            if (!chunk(stream, rwID_MATERIAL, NULL) || !(material = RpMaterialStreamRead(stream))) goto fail;
        } else {
            if (indices[i] >= i) goto fail;
            material = list->materials[indices[i]];
            if (material->refCount == INT16_MAX) goto fail;
            ++material->refCount;
        }
        /* Transfer one owned reference into each slot, including aliases. */
        list->materials[list->numMaterials++] = material;
    }
    if (indices) RwFree(indices);
    return list;
fail:
    if (indices) RwFree(indices);
    _rpMaterialListDeinitialize(list);
    return NULL;
}

MATERIAL_ABI RwInt32 RpMaterialGetPluginOffset(RwUInt32 id)
{
    const RwPluginRegEntry *entry = LibrwRegistryFind(LibrwMaterialRegistry(), id);
    return entry ? entry->offset : -1;
}

MATERIAL_ABI RwInt32 RpMaterialSetStreamAlwaysCallBack(RwUInt32 id, RwPluginDataChunkAlwaysCallBack cb)
{
    return _rwPluginRegistryAddPlgnStrmlwysCB(LibrwMaterialRegistry(), id, cb);
}

MATERIAL_ABI RwInt32 RpMaterialSetStreamRightsCallBack(RwUInt32 id, RwPluginDataChunkRightsCallBack cb)
{
    return _rwPluginRegistryAddPlgnStrmRightsCB(LibrwMaterialRegistry(), id, cb);
}

MATERIAL_ABI RwBool RpMaterialValidatePlugins(const RpMaterial *m)
{
    /* No debug guard words are stored in release plugin payloads. */
    return m != NULL;
}

MATERIAL_ABI RwInt32 _rpSizeMaterialRights(const void *object, RwInt32 offset, RwInt32 size)
{
    const RpMaterial *m = object;
    return m && m->pipeline && m->pipeline->pluginId ? 2 * sizeof(RwInt32) : 0;
}

MATERIAL_ABI RwStream *_rpWriteMaterialRights(RwStream *stream, RwInt32 length,
                                              const void *object, RwInt32 offset, RwInt32 size)
{
    const RpMaterial *m = object;
    if (!stream || length != 8 || !_rpSizeMaterialRights(object, offset, size)) return NULL;
    const RwInt32 words[] = {(RwInt32)m->pipeline->pluginId, (RwInt32)m->pipeline->pluginData};
    return RwStreamWriteInt32(stream, words, sizeof(words));
}

MATERIAL_ABI RwUInt32 RpMaterialStreamGetSize(const RpMaterial *m)
{
    if (!m) return 0;
    RwInt32 extra = _rwPluginRegistryGetSize(LibrwMaterialRegistry(), m);
    if (extra < 0) return 0;
    uint64_t total = 2 * rwCHUNKHEADERSIZE + sizeof(RpMaterialChunkInfo) + (uint64_t)extra;
    if (m->texture) {
        RwUInt32 texture = RwTextureStreamGetSize(m->texture);
        if (!texture) return 0;
        total += (uint64_t)rwCHUNKHEADERSIZE + texture;
    }
    return total <= INT_MAX ? (RwUInt32)total : 0;
}

MATERIAL_ABI const RpMaterial *RpMaterialStreamWrite(const RpMaterial *m, RwStream *stream)
{
    RwUInt32 size = RpMaterialStreamGetSize(m);
    if (!stream || !size) return NULL;
    /* Initialize both unused words, not just the visible color and surface. */
    RpMaterialChunkInfo wire = {.textured = m->texture != NULL, .surfaceProps = m->surfaceProps};
    (void)RwMemRealToFloat32(&wire.surfaceProps, sizeof(wire.surfaceProps));
    (void)RwMemLittleEndian32(&wire, sizeof(wire));
    wire.color = m->color;
    if (!RwStreamWriteChunkHeader(stream, rwID_MATERIAL, size) ||
        !RwStreamWriteChunkHeader(stream, rwID_STRUCT, sizeof(wire)) ||
        !RwStreamWrite(stream, &wire, sizeof(wire)) ||
        (m->texture && !RwTextureStreamWrite(m->texture, stream)) ||
        !_rwPluginRegistryWriteDataChunks(LibrwMaterialRegistry(), stream, m)) return NULL;
    return m;
}
