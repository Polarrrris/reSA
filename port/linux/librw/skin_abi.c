#include "RenderWare/plugin/skin2/skin.h"
#include "RenderWare/plugin/skin2/bsplit.h"
#include "RenderWare/plugin/skin2/d3d9/skind3d9plain.h"
#include "skin_abi.h"
#include "registry.h"
#include "attach_abi.h"
#include <rpmatfx.h>
#include <stdint.h>
#include <string.h>

#define ABI __attribute__((visibility("default")))
static LibrwSkinObserver observe;
static RwInt32 blockSize = 20, preallocate = 1;
static RwFreeList pool;
void LibrwObserveSkin(LibrwSkinObserver callback) { observe = callback; }
ABI void RpSkinSetFreeListCreateParams(RwInt32 size, RwInt32 count)
{
    blockSize = size;
    preallocate = count;
}
ABI RwMatrix *_rpSkinGetAlignedMatrixCache(void) { return _rpSkinGlobals.matrixCache.aligned; }

static void *openSkin(void *instance, RwInt32 offset, RwInt32 size)
{
    SkinGlobals *g = &_rpSkinGlobals;
    if (!g->module.numInstances) {
        RwUInt32 pipes = rpSKINPIPELINESKINGENERIC;
        if (RwEngineGetPluginOffset(rwID_MATERIALEFFECTSPLUGIN) >= 0) pipes |= rpSKINPIPELINESKINMATFX;
        if (RwEngineGetPluginOffset(rwID_TOONPLUGIN) >= 0) pipes |= rpSKINPIPELINESKINTOON;
        if (!_rpSkinPipelinesCreate(pipes)) return NULL;
        g->freeList = RwFreeListCreateAndPreallocateSpace(sizeof(RpSkin), blockSize, __alignof__(RpSkin),
            preallocate, &pool, rwID_SKINPLUGIN | rwMEMHINTDUR_GLOBAL);
        if (!g->freeList) goto fail;
        const size_t bytes = rpSKINMAXBONES * sizeof(RwMatrix) + 15;
        void *p = RwMalloc(bytes, rwID_SKINPLUGIN | rwMEMHINTDUR_GLOBAL);
        if (!p) {
            RwFreeListDestroy(g->freeList);
            g->freeList = NULL;
            goto fail;
        }
        g->matrixCache.unaligned = memset(p, 0, bytes);
        g->matrixCache.aligned = (RwMatrix *)(((uintptr_t)p + 15) & ~(uintptr_t)15);
    }
    ++g->module.numInstances;
    return instance;
fail:
    _rpSkinPipelinesDestroy();
    return NULL;
}
static void *closeSkin(void *instance, RwInt32 offset, RwInt32 size)
{
    SkinGlobals *g = &_rpSkinGlobals;
    if (!--g->module.numInstances) {
        _rpSkinPipelinesDestroy();
        RwFreeListDestroy(g->freeList);
        g->freeList = NULL;
        RwFree(g->matrixCache.unaligned);
        memset(&g->matrixCache, 0, sizeof(g->matrixCache));
        memset(&g->platform, 0, sizeof(g->platform));
    }
    return instance;
}
static void *clearSlot(void *o, RwInt32 offset, RwInt32 bytes)
{
    memset((RwUInt8 *)o + offset, 0, bytes);
    return o;
}
static void *destroySkin(void *o, RwInt32 offset, RwInt32 bytes)
{
    RpSkin *skin = RpSkinGeometryGetSkin(o);
    if (skin) {
        RpSkinGeometrySetSkin(o, NULL);
        RpSkinDestroy(skin);
    }
    return o;
}
static void *copyHierarchy(void *dst, const void *src, RwInt32 offset, RwInt32 size)
{
    return RpSkinAtomicSetHAnimHierarchy(dst, RpSkinAtomicGetHAnimHierarchy(src));
}
static RwBool rights(void *object, RwInt32 offset, RwInt32 size, RwUInt32 type)
{
    RpAtomic *a = object;
    return !a->geometry || !RpSkinGeometryGetSkin(a->geometry) || RpSkinAtomicSetType(a, (RpSkinType)type);
}
static RwBool setup(void *object, RwInt32 offset, RwInt32 size)
{
    RpSkinType type = RpMatFXAtomicQueryEffects(object) ? rpSKINTYPEMATFX : rpSKINTYPEGENERIC;
    return rights(object, offset, size, type);
}

static RwInt32 skinSize(const void *object, RwInt32 offset, RwInt32 size)
{
    const RpGeometry *g = object;
    const RpSkin *s = *RPSKINGEOMETRYGETCONSTDATA(g);
    if (!s) return 0;
    if (g->flags & rpGEOMETRYNATIVE) return _rpSkinGeometryNativeSize(g);
    RwInt32 split = _rpSkinSplitDataStreamGetSize(s);
    if (split < 0 || g->numVertices < 0 || s->boneData.numBones > 255 || s->boneData.numUsedBones > 255) return -1;
    uint64_t n = 4ULL + s->boneData.numUsedBones + (uint64_t)g->numVertices * (4 + sizeof(RwMatrixWeights)) +
                 s->boneData.numBones * sizeof(RwMatrix) + split;
    return n <= INT32_MAX ? (RwInt32)n : -1;
}
static RwStream *writeSkin(RwStream *stream, RwInt32 length, const void *object, RwInt32 offset, RwInt32 size)
{
    const RpGeometry *g = object;
    const RpSkin *s = *RPSKINGEOMETRYGETCONSTDATA(g);
    if (!s || length < 0 || length != skinSize(g, offset, size)) return NULL;
    if (g->flags & rpGEOMETRYNATIVE) return _rpSkinGeometryNativeWrite(stream, g);
    RwInt32 header = s->boneData.numBones | (s->boneData.numUsedBones << 8) | (s->vertexMaps.maxWeights << 16);
    if (!RwStreamWriteInt32(stream, &header, 4) ||
        !RwStreamWrite(stream, s->boneData.usedBoneList, s->boneData.numUsedBones) ||
        !RwStreamWriteInt32(stream, (const RwInt32 *)s->vertexMaps.matrixIndices, g->numVertices * 4) ||
        !RwStreamWriteReal(stream, (const RwReal *)s->vertexMaps.matrixWeights, g->numVertices * sizeof(RwMatrixWeights)) ||
        !RwStreamWriteReal(stream, (const RwReal *)s->boneData.invBoneToSkinMat, s->boneData.numBones * sizeof(RwMatrix)))
        return NULL;
    return _rpSkinSplitDataStreamWrite(stream, s);
}

/* Three layouts share the vertex arrays. Old extensions store a node prefix
 * before each inverse matrix and have no used list or split table. */
static RpSkin *readPayload(RwStream *stream, RwInt32 length, RwUInt32 vertices, RwBool atomic)
{
    RwInt32 header;
    if (length < 4 || !RwStreamReadInt32(stream, &header, 4)) return NULL;
    RwUInt32 bones = atomic ? (RwUInt32)header : header & 255;
    RwUInt32 weights = atomic ? 0 : (header >> 16) & 255;
    RwUInt32 used = weights ? (header >> 8) & 255 : bones;
    RwUInt32 prefix = atomic ? 12 : weights ? 0 : 4;
    uint64_t bytes = (atomic ? 8ULL : 4ULL) + (weights ? used : 0) +
                     (uint64_t)vertices * (4 + sizeof(RwMatrixWeights)) + (uint64_t)bones * (sizeof(RwMatrix) + prefix);
    if (bytes > (RwUInt32)length || (weights ? bytes + 12 > (RwUInt32)length : bytes != (RwUInt32)length)) return NULL;
    RpSkin *s = LibrwAllocateSkin(vertices, bones, used, weights);
    if (!s) return NULL;
    if ((atomic && !RwStreamSkip(stream, 4)) ||
        (weights && used && RwStreamRead(stream, s->boneData.usedBoneList, used) != used) ||
        !RwStreamReadInt32(stream, (RwInt32 *)s->vertexMaps.matrixIndices, vertices * 4) ||
        !RwStreamReadReal(stream, (RwReal *)s->vertexMaps.matrixWeights, vertices * sizeof(RwMatrixWeights)))
        goto fail;
    for (RwUInt32 i = 0; i < bones; ++i) {
        if ((prefix && !RwStreamSkip(stream, prefix)) ||
            !RwStreamReadReal(stream, (RwReal *)&s->boneData.invBoneToSkinMat[i], sizeof(RwMatrix))) goto fail;
    }
    if (weights) {
        if (!LibrwReadSkinSplit(stream, s, length - bytes)) goto fail;
    } else if (!LibrwScanSkin(s, vertices)) goto fail;
    return s;
fail:
    return RpSkinDestroy(s);
}
static RpSkin *importSkin(const LibrwSkin *view, RwUInt32 vertices)
{
    if (!view || view->vertices != vertices || !view->weights || (view->used && !view->boneList) ||
        (vertices && (!view->indices || !view->values)) || (view->bones && !view->inverse)) return NULL;
    RpSkin *s = LibrwAllocateSkin(vertices, view->bones, view->used, view->weights);
    if (!s) return NULL;
    if (view->used) memcpy(s->boneData.usedBoneList, view->boneList, view->used);
    if (vertices) {
        memcpy(s->vertexMaps.matrixIndices, view->indices, vertices * 4);
        memcpy(s->vertexMaps.matrixWeights, view->values, vertices * sizeof(RwMatrixWeights));
    }
    if (view->bones) memcpy(s->boneData.invBoneToSkinMat, view->inverse, view->bones * sizeof(RwMatrix));
    return s;
}
static RwStream *publish(RwStream *stream, RpGeometry *g, RpSkin *s)
{
    if (!s) return NULL;
    for (RwUInt32 i = 0; i < s->boneData.numUsedBones; ++i)
        if (s->boneData.usedBoneList[i] >= s->boneData.numBones) goto fail;
    for (RwInt32 i = 0; i < g->numVertices; ++i) {
        RwUInt32 bits[4];
        memcpy(bits, &s->vertexMaps.matrixWeights[i], sizeof(bits));
        for (unsigned j = 0; j < 4; ++j)
            if (bits[j] && ((s->vertexMaps.matrixIndices[i] >> (8*j)) & 255) >= s->boneData.numBones) goto fail;
    }
    if (RpSkinGeometrySetSkin(g, s)) return stream;
    RpSkinGeometrySetSkin(g, NULL);
fail:
    RpSkinDestroy(s);
    return NULL;
}
static RwStream *readSkin(RwStream *stream, RwInt32 length, void *object, RwInt32 offset, RwInt32 size)
{
    RpGeometry *g = object;
    if (g->numVertices < 0 || RpSkinGeometryGetSkin(g)) return NULL;
    if (g->flags & rpGEOMETRYNATIVE) return _rpSkinGeometryNativeRead(stream, g);
    const LibrwSkin *view = NULL;
    int result = observe ? observe(stream, length, g->numVertices, &view) : 0;
    if (result < 0) return NULL;
    return publish(stream, g, result ? importSkin(view, g->numVertices) : readPayload(stream, length, g->numVertices, FALSE));
}
static RwStream *readAtomic(RwStream *stream, RwInt32 length, void *object, RwInt32 offset, RwInt32 size)
{
    RpGeometry *g = ((RpAtomic *)object)->geometry;
    if (!g || length < 0 || g->numVertices < 0) return NULL;
    if (RpSkinGeometryGetSkin(g)) return RwStreamSkip(stream, length);
    return publish(stream, g, readPayload(stream, length, g->numVertices, TRUE));
}
ABI void PortDescribeSkin(void)
{
    const LibrwModulePlan plan = {
        .engine = {{0, rwID_SKINPLUGIN, openSkin, closeSkin, &_rpSkinGlobals.engineOffset}},
        .extensions = {
            {LibrwRpAtomicRegistry(), sizeof(SkinAtomicData), &_rpSkinGlobals.atomicOffset,
             clearSlot, clearSlot, copyHierarchy, readAtomic, NULL, NULL, setup, rights},
            {LibrwRpGeometryRegistry(), sizeof(RpSkin *), &_rpSkinGlobals.geometryOffset,
             clearSlot, destroySkin, NULL, readSkin, writeSkin, skinSize}},
    };
    LibrwDescribeModule(LIBRW_SKIN_MODULE, &plan);
}
