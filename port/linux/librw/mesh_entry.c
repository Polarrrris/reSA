#include "mesh_entry.h"
#include <stdint.h>

static RxOpenGLResEntryHeader *header(RwResEntry *entry)
{
    return (RxOpenGLResEntryHeader *)(entry + 1);
}

void LibrwMeshDestroy(RwResEntry *entry, void (*deleteArray)(u_native))
{
    RxOpenGLResEntryHeader *h = header(entry);
    RxOpenGLMeshInstanceData *mesh = (RxOpenGLMeshInstanceData *)(h + 1);
    for (unsigned i = 0; i < h->numMeshes; ++i, ++mesh) {
        if (mesh->emuArrayRef) deleteArray(mesh->emuArrayRef);
        if (mesh->indexData) RwFree(mesh->indexData);
    }
}

static RwBool copyIndices(RxOpenGLMeshInstanceData *dst, const RpMesh *src)
{
    size_t n = src->numIndices;
    if (!n) return TRUE;
    if (!src->indices || n > SIZE_MAX / sizeof(*dst->indexData)) return FALSE;
    dst->indexData = RwMalloc(n * sizeof(*dst->indexData), rwID_WORLDPIPEMODULE | rwMEMHINTDUR_EVENT);
    if (!dst->indexData) return FALSE;
    RwUInt32 lo = UINT16_MAX, hi = 0;
    for (RwUInt32 j = 0; j < n; ++j) {
        RwUInt32 index = src->indices[j];
        if (index < lo) lo = index;
        if (index > hi) hi = index;
    }
    dst->numIndices = n;
    dst->minVertexIdx = lo;
    dst->numVertices = hi - lo + 1;
    for (RwUInt32 j = 0; j < n; ++j) dst->indexData[j] = (RwUInt16)(src->indices[j] - lo);
    return TRUE;
}

static RwResEntry *create(void *object, void *owner, RwResEntry **slot, const RpMeshHeader *source,
                          const _rxOpenGLAllInOnePrivateData *pipe, const RwUInt32 *primitives,
                          RwResEntryDestroyNotify destroy)
{
    RwUInt32 type;
    switch (source->flags & rpMESHHEADERPRIMMASK) {
    case 0: type = rwPRIMTYPETRILIST; break;
    case rpMESHHEADERTRISTRIP: type = rwPRIMTYPETRISTRIP; break;
    case rpMESHHEADERTRIFAN: type = rwPRIMTYPETRIFAN; break;
    case rpMESHHEADERLINELIST: type = rwPRIMTYPELINELIST; break;
    case rpMESHHEADERPOLYLINE: type = rwPRIMTYPEPOLYLINE; break;
    case rpMESHHEADERPOINTLIST: type = rwPRIMTYPEPOINTLIST; break;
    default: return NULL;
    }
    RwInt32 bytes = sizeof(RxOpenGLResEntryHeader) + source->numMeshes * sizeof(RxOpenGLMeshInstanceData);
    RwResEntry *entry = RwResourcesAllocateResEntry(owner, slot, bytes, destroy);
    if (!entry) return NULL;
    RxOpenGLResEntryHeader *h = header(entry);
    h->serialNumber = source->serialNum;
    h->numMeshes = 0;
    RxOpenGLMeshInstanceData *dst = (RxOpenGLMeshInstanceData *)(h + 1);
    const RpMesh *src = (const RpMesh *)((const RwUInt8 *)(source + 1) + source->firstMeshOffset);
    RwUInt32 first = 0;
    for (unsigned i = 0; i < source->numMeshes; ++i, ++src, ++dst) {
        *dst = (RxOpenGLMeshInstanceData){.primType = primitives[type], .material = src->material};
        /* RWMBR published the whole count before construction. Include the current
         * slot in rollback, even if its callback rejects a partially built array. */
        ++h->numMeshes;
        if (source->flags & rpMESHHEADERUNINDEXED) {
            if (src->numIndices > UINT32_MAX - first) goto failed;
            dst->minVertexIdx = first;
            dst->numVertices = src->numIndices;
            first += src->numIndices;
        } else if (!copyIndices(dst, src)) goto failed;
        if (pipe->instanceCB && !pipe->instanceCB(object, dst, pipe->instanceDLandVA, FALSE)) goto failed;
    }
    return entry;
failed:
    RwResourcesFreeResEntry(entry);
    return NULL;
}

static RwResEntry *cached(RwResEntry *entry, const RpMeshHeader *source)
{
    if (!entry) return NULL;
    const RxOpenGLResEntryHeader *h = header(entry);
    if (h->serialNumber == source->serialNum && h->numMeshes == source->numMeshes) return entry;
    RwResourcesFreeResEntry(entry);
    return NULL;
}

RwBool LibrwMeshReinstance(void *object, RwResEntry *entry, const RpMeshHeader *source,
                           RwBool arrays, RxOpenGLAllInOneInstanceCallBack cb)
{
    RpGeometry *geometry = ((RpAtomic *)object)->geometry;
    if (!geometry->lockedSinceLastInst) return TRUE;
    RxOpenGLResEntryHeader *h = header(entry);
    if (h->numMeshes != source->numMeshes) return FALSE;
    RxOpenGLMeshInstanceData *mesh = (RxOpenGLMeshInstanceData *)(h + 1);
    if (cb) {
        for (unsigned i = 0; i < h->numMeshes; ++i)
            if (!cb(object, mesh + i, arrays, TRUE)) return FALSE;
    }
    geometry->lockedSinceLastInst = 0;
    return TRUE;
}

RwResEntry *LibrwMeshAtomic(RpAtomic *atomic, const _rxOpenGLAllInOnePrivateData *pipe,
                            const RwUInt32 *primitives, RwResEntryDestroyNotify destroy)
{
    RpGeometry *geometry = atomic->geometry;
    RwBool shared = geometry->numMorphTargets == 1;
    RwResEntry **slot = shared ? &geometry->repEntry : &atomic->repEntry;
    RwResEntry *entry = cached(*slot, geometry->mesh);
    if (!entry) {
        void *owner = shared ? (void *)geometry : (void *)atomic;
        entry = create(atomic, owner, slot, geometry->mesh, pipe, primitives, destroy);
        if (entry) geometry->lockedSinceLastInst = 0;
        return entry;
    }
    /* Skin wraps the default reinstance even when the geometry is not locked. */
    if (pipe->reinstanceCB && !pipe->reinstanceCB(atomic, entry, geometry->mesh, pipe->instanceDLandVA,
                                                pipe->instanceCB)) {
        RwResourcesFreeResEntry(entry);
        return NULL;
    }
    return RwResourcesUseResEntry(entry);
}

RwResEntry *LibrwMeshSector(RpWorldSector *sector, const _rxOpenGLAllInOnePrivateData *pipe,
                            const RwUInt32 *primitives, RwResEntryDestroyNotify destroy)
{
    RwResEntry *entry = cached(sector->repEntry, sector->mesh);
    if (entry) return RwResourcesUseResEntry(entry);
    return create(sector, sector, &sector->repEntry, sector->mesh, pipe, primitives, destroy);
}
