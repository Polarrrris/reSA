#include "graph_abi.h"
#include <stdint.h>
#include <limits.h>
#include <string.h>

static const RwUInt32 listHint = rwMEMHINTFLAG_RESIZABLE | rwMEMHINTDUR_EVENT | rwID_MATLIST;

GRAPH_ABI RpMaterialList *_rpMaterialListInitialize(RpMaterialList *list)
{
    if (list) *list = (RpMaterialList){0};
    return list;
}

GRAPH_ABI RpMaterial **_rpMaterialListAlloc(RwUInt32 count)
{
    if (!count || count > UINT32_MAX / sizeof(RpMaterial *)) return NULL;
    return RwMalloc(count * sizeof(RpMaterial *), listHint);
}

GRAPH_ABI RpMaterialList *_rpMaterialListSetSize(RpMaterialList *list, RwInt32 size)
{
    if (!list || size < 0 || (RwUInt32)size > UINT32_MAX / sizeof(RpMaterial *)) return NULL;
    if (size <= list->space) return list;
    RpMaterial **items = list->materials ? RwRealloc(list->materials, size * sizeof(*items), listHint) :
                                          _rpMaterialListAlloc(size);
    if (!items) {
        RwError error = {rwID_WORLDPLUGIN, E_RW_NOMEM};
        RwErrorSet(&error);
        return NULL;
    }
    list->materials = items;
    list->space = size;
    return list;
}

GRAPH_ABI RpMaterial *_rpMaterialListGetMaterial(const RpMaterialList *list, RwInt32 index)
{
    return list && list->materials && index >= 0 && index < list->numMaterials ? list->materials[index] : NULL;
}

GRAPH_ABI RpMaterialList *_rpMaterialListDeinitialize(RpMaterialList *list)
{
    for (int i = 0; list->materials && i < list->numMaterials; ++i) {
        RpMaterialDestroy(list->materials[i]);
        list->materials[i] = NULL;
    }
    if (list->materials) RwFree(list->materials);
    *list = (RpMaterialList){0};
    return list;
}

GRAPH_ABI RwInt32 _rpMaterialListFindMaterialIndex(const RpMaterialList *list, const RpMaterial *m)
{
    for (int i = list->numMaterials; i > 0; --i)
        if (list->materials[i - 1] == m) return i - 1;
    return -1;
}

GRAPH_ABI RwInt32 _rpMaterialListAppendMaterial(RpMaterialList *list, RpMaterial *m)
{
    if (!list || !m || m->refCount == INT16_MAX || list->numMaterials < 0 ||
        list->space < list->numMaterials || (list->space && !list->materials)) return -1;
    /* Preserve the SDK's growth step and the allocator used by stream reads. */
    if (list->numMaterials == list->space &&
        (list->space > INT_MAX - 20 || !_rpMaterialListSetSize(list, list->space + 20))) return -1;
    list->materials[list->numMaterials] = m;
    ++m->refCount;
    return list->numMaterials++;
}

/* The destination is uninitialized. Publish only after acquiring all references. */
GRAPH_ABI RpMaterialList *_rpMaterialListCopy(RpMaterialList *dst, const RpMaterialList *src)
{
    RpMaterialList copy = {0};
    if (!dst || !src || dst == src || src->numMaterials < 0 || src->space < src->numMaterials ||
        !_rpMaterialListSetSize(&copy, src->space)) return NULL;
    if (copy.space) memset(copy.materials, 0, copy.space * sizeof(*copy.materials));
    for (int i = 0; i < src->numMaterials; ++i) {
        if (_rpMaterialListAppendMaterial(&copy, _rpMaterialListGetMaterial(src, i)) < 0) {
            _rpMaterialListDeinitialize(&copy);
            return NULL;
        }
    }
    *dst = copy;
    return dst;
}

/* Each alias refers to its nearest preceding occurrence. Only first
 * occurrences carry a material chunk after the complete index array. */
static RwInt32 previous(const RpMaterialList *list, RwInt32 index)
{
    for (RwInt32 i = index - 1; i >= 0; --i)
        if (list->materials[i] == list->materials[index]) return i;
    return -1;
}

GRAPH_ABI RwUInt32 _rpMaterialListStreamGetSize(const RpMaterialList *list)
{
    if (!list || list->numMaterials < 0 || (list->numMaterials && !list->materials)) return 0;
    uint64_t total = rwCHUNKHEADERSIZE + (1u + (uint64_t)list->numMaterials) * sizeof(RwInt32);
    if (total > INT_MAX) return 0;
    for (int i = 0; i < list->numMaterials; ++i) {
        if (previous(list, i) >= 0) continue;
        RwUInt32 size = RpMaterialStreamGetSize(list->materials[i]);
        if (!size) return 0;
        total += (uint64_t)rwCHUNKHEADERSIZE + size;
        if (total > INT_MAX) return 0;
    }
    return (RwUInt32)total;
}

GRAPH_ABI const RpMaterialList *_rpMaterialListStreamWrite(const RpMaterialList *list, RwStream *stream)
{
    RwUInt32 size = _rpMaterialListStreamGetSize(list);
    if (!stream || !size || !RwStreamWriteChunkHeader(stream, rwID_MATLIST, size) ||
        !RwStreamWriteChunkHeader(stream, rwID_STRUCT, sizeof(RwInt32) * (1u + list->numMaterials)) ||
        !RwStreamWriteInt32(stream, &list->numMaterials, sizeof(RwInt32))) return NULL;
    for (int i = 0; i < list->numMaterials; ++i) {
        RwInt32 index = previous(list, i);
        if (!RwStreamWriteInt32(stream, &index, sizeof(index))) return NULL;
    }
    for (int i = 0; i < list->numMaterials; ++i)
        if (previous(list, i) < 0 && !RpMaterialStreamWrite(list->materials[i], stream)) return NULL;
    return list;
}
