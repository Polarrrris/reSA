#include <rwcore.h>
#include <rpworld.h>
#include <stdint.h>
#include <string.h>

#define ABI __attribute__((visibility("default")))
#define HINT (rwMEMHINTDUR_EVENT | rwID_MESHMODULE)
ABI RwModuleInfo meshModule;
static RwFreeList *builders;
static RpMeshHeader empty;
static RpTriStripMeshCallBack method = RpBuildMeshGenerateDefaultTriStrip;
static void *methodData;
ABI void *_rpMeshOpen(void *instance, RwInt32 offset, RwInt32 size)
{
    static const struct { RwUInt8 flags, type; } types[] = {
        {0, rwPRIMTYPETRILIST}, {rpMESHHEADERTRISTRIP, rwPRIMTYPETRISTRIP}, {rpMESHHEADERTRIFAN, rwPRIMTYPETRIFAN},
        {rpMESHHEADERLINELIST, rwPRIMTYPELINELIST}, {rpMESHHEADERPOLYLINE, rwPRIMTYPEPOLYLINE},
        {rpMESHHEADERPOINTLIST, rwPRIMTYPEPOINTLIST}};
    if (!builders) builders = RwFreeListCreate(sizeof(RpBuildMesh), 50, __alignof__(RpBuildMesh),
                                              rwMEMHINTDUR_GLOBAL | rwID_MESHMODULE);
    if (!builders) return NULL;
    meshModule.globalsOffset = offset;
    ++meshModule.numInstances;
    RPMESHGLOBAL(nextSerialNum) = 1;
    for (unsigned i = 0; i < sizeof(types) / sizeof(*types); ++i) {
        RPMESHGLOBAL(meshFlagsToPrimType)[types[i].flags] = types[i].type;
        RPMESHGLOBAL(primTypeToMeshFlags)[types[i].type] = types[i].flags;
    }
    return instance;
}
ABI void *_rpMeshClose(void *instance, RwInt32 offset, RwInt32 size)
{
    if (!--meshModule.numInstances) {
        RwFreeListDestroy(builders);
        builders = NULL;
    }
    return instance;
}
ABI RwInt16 _rpMeshGetNextSerialNumber(void)
{
    RwInt16 serial = RPMESHGLOBAL(nextSerialNum);
    RPMESHGLOBAL(nextSerialNum) = (RwInt16)((RwUInt16)serial + 1);
    return serial;
}
ABI RpMeshHeader *_rpMeshHeaderCreate(RwUInt32 bytes)
{ return bytes >= sizeof(RpMeshHeader) ? RwMalloc(bytes, HINT) : NULL; }
ABI void _rpMeshHeaderDestroy(RpMeshHeader *m) { if (m && m != &empty) RwFree(m); }
ABI RwBool _rpMeshDestroy(RpMeshHeader *m) { _rpMeshHeaderDestroy(m); return TRUE; }
static RwBool reserve(RpBuildMesh *m, RwUInt32 count)
{
    if (count <= m->triangleBufferSize) return TRUE;
    if (count > UINT32_MAX / sizeof(RpBuildMeshTriangle)) return FALSE;
    RwUInt32 size = count * sizeof(RpBuildMeshTriangle);
    void *next = m->meshTriangles ? RwRealloc(m->meshTriangles, size, HINT | rwMEMHINTFLAG_RESIZABLE)
                                  : RwMalloc(size, HINT | rwMEMHINTFLAG_RESIZABLE);
    if (!next) return FALSE;
    m->meshTriangles = next;
    m->triangleBufferSize = count;
    return TRUE;
}
ABI RpBuildMesh *_rpBuildMeshCreate(RwUInt32 capacity)
{
    if (!builders) return NULL;
    RpBuildMesh *m = RwFreeListAlloc(builders, HINT);
    if (!m) return NULL;
    *m = (RpBuildMesh){0};
    if (reserve(m, capacity)) return m;
    RwFreeListFree(builders, m);
    return NULL;
}
ABI RwBool _rpBuildMeshDestroy(RpBuildMesh *m)
{
    if (!m || !builders) return FALSE;
    if (m->meshTriangles) RwFree(m->meshTriangles);
    RwFreeListFree(builders, m);
    return TRUE;
}
ABI RpBuildMesh *_rpBuildMeshAddTriangle(RpBuildMesh *m, RpMaterial *material, RwInt32 a, RwInt32 b, RwInt32 c,
                                          RwUInt16 mat, RwUInt16 texture, RwUInt16 raster, RwUInt16 pipe)
{
    if (!m || m->numTriangles == UINT32_MAX || !reserve(m, m->numTriangles + 1)) return NULL;
    m->meshTriangles[m->numTriangles++] = (RpBuildMeshTriangle){{a,b,c}, material, mat, texture, raster, pipe};
    return m;
}
ABI RwBool RpMeshSetTriStripMethod(RpTriStripMeshCallBack cb, void *data)
{
    method = cb ? cb : RpBuildMeshGenerateDefaultTriStrip;
    methodData = cb ? data : NULL;
    return TRUE;
}
ABI RwBool RpMeshGetTriStripMethod(RpTriStripMeshCallBack *cb, void **data)
{
    if (cb) *cb = method;
    if (data) *data = methodData;
    return TRUE;
}
ABI RpMeshHeader *_rpMeshOptimise(RpBuildMesh *m, RwUInt32 flags)
{
    if (!m) return NULL;
    RpMeshHeader *result = &empty;
    if (m->numTriangles) result = (flags & rpMESHHEADERTRISTRIP) ? method(m, methodData) : _rpTriListMeshGenerate(m, NULL);
    if (result) _rpBuildMeshDestroy(m);
    return result;
}
static RwBool indexed(const void *o)
{
    return RwObjectGetType(o) == rpGEOMETRY ? !(((const RpGeometry *)o)->flags & rpGEOMETRYNATIVE) :
           RwObjectGetType(o) == rpWORLD && !(((const RpWorld *)o)->flags & rpWORLDNATIVE);
}
ABI RwInt32 _rpMeshSize(const RpMeshHeader *h, const void *o)
{
    uint64_t n = 12 + 8 * h->numMeshes + (indexed(o) ? 4ULL * h->totalIndicesInMesh : 0);
    return n <= INT32_MAX ? (RwInt32)n : -1;
}
ABI RwStream *_rpMeshWrite(const RpMeshHeader *h, const void *o, RwStream *s, const RpMaterialList *materials)
{
    RwInt32 words[3] = {h->flags, h->numMeshes, h->totalIndicesInMesh};
    if (_rpMeshSize(h, o) < 0 || !RwStreamWriteInt32(s, words, 12)) return NULL;
    const RpMesh *m = (const RpMesh *)((const RwUInt8 *)(h+1) + h->firstMeshOffset);
    RwUInt32 left = h->totalIndicesInMesh;
    for (unsigned i = 0; i < h->numMeshes; ++i, ++m) {
        words[0] = m->numIndices;
        words[1] = _rpMaterialListFindMaterialIndex(materials, m->material);
        if (words[1] < 0) words[1] = 0;
        if (m->numIndices > left || !RwStreamWriteInt32(s, words, 8)) return NULL;
        left -= m->numIndices;
        if (indexed(o)) for (RwUInt32 j = 0; j < m->numIndices;) {
            RwInt32 block[256];
            RwUInt32 count = m->numIndices - j;
            if (!m->indices) return NULL;
            if (count > 256) count = 256;
            for (unsigned k = 0; k < count; ++k) block[k] = m->indices[j++];
            if (!RwStreamWriteInt32(s, block, count * 4)) return NULL;
        }
    }
    return left ? NULL : s;
}
ABI RpMeshHeader *_rpMeshRead(RwStream *s, const void *o, const RpMaterialList *materials)
{
    RwInt32 words[3];
    if (!RwStreamReadInt32(s, words, 12) || (unsigned)words[1] > UINT16_MAX || words[2] < 0) return NULL;
    RwUInt32 count = words[1], left = words[2];
    RwBool indices = indexed(o);
    uint64_t bytes = sizeof(RpMeshHeader) + (uint64_t)count * sizeof(RpMesh) +
                     (indices ? (uint64_t)left * sizeof(RxVertexIndex) : 0);
    if (bytes > UINT32_MAX) return NULL;
    if (s->type == rwSTREAMMEMORY) {
        RwStreamMemory *mem = &s->Type.memory;
        if (mem->position > mem->nSize || 8ULL*count + (indices ? 4ULL*left : 0) > mem->nSize - mem->position) return NULL;
    }
    RpMeshHeader *h = _rpMeshHeaderCreate(bytes);
    if (!h) return NULL;
    *h = (RpMeshHeader){words[0], count, 0, left, 0};
    RpMesh *m = (RpMesh *)(h+1);
    RxVertexIndex *dst = (RxVertexIndex *)(m+count);
    for (unsigned i = 0; i < count; ++i, ++m) {
        if (!RwStreamReadInt32(s, words, 8) || (unsigned)words[0] > left || words[1] < 0 ||
            words[1] >= materials->numMaterials) goto fail;
        m->numIndices = words[0];
        m->material = materials->materials[words[1]];
        m->indices = dst;
        left -= m->numIndices;
        if (indices) for (RwUInt32 n = m->numIndices; n;) {
            RwInt32 block[256];
            unsigned batch = n > 256 ? 256 : n;
            if (!RwStreamReadInt32(s, block, batch * 4)) goto fail;
            for (unsigned j = 0; j < batch; ++j) {
                if ((unsigned)block[j] > UINT16_MAX) goto fail;
                *dst++ = block[j];
            }
            n -= batch;
        }
    }
    if (left) goto fail;
    h->serialNum = _rpMeshGetNextSerialNumber();
    return h;
fail:
    _rpMeshHeaderDestroy(h);
    return NULL;
}
