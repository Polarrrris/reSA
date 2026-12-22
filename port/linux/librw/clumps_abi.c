/* The graph owns both pools. The only executable-side service is the
 * optional cursor for a validated scene, never a registry or allocator. */
#include "object_abi.h"
#include "graph_abi.h"
#include <stdint.h>
#include <limits.h>
#include <rwcore.h>
#include <rpworld.h>
#include "host_objects.h"
#include <stddef.h>
#include <string.h>

#include "baclump.h"
#include "bageomet.h"
#include "balight.h"
#include "baworobj.h"
#include "../src/bacamera.h"
#include "../src/baframe.h"
#include "../src/pipe/p2/bapipe.h"
#include "../src/pipe/p2/p2core.h"
#include "../src/plcore/babinary.h"
#include "../src/plcore/baerr.h"
#include "../src/plcore/bamatrix.h"
#include "../src/plcore/bamemory.h"
#include "../src/plcore/bastream.h"
#include "../src/plcore/batkreg.h"
#include "../src/plcore/bavector.h"

#undef RWERROR
#include <rpdbgerr.h>

typedef struct RpClumpLightExt RpClumpLightExt;

struct RpClumpLightExt
{
    RpClump *clump;
    RwLLLink inClumpLink;
};

#define RPCLUMPLIGHTEXTFROMLIGHT(light) ((RpClumpLightExt *)((RwUInt8 *)(light) + _rpClumpLightExtOffset))
#define RPLIGHTFROMCLUMPLIGHTEXT(ext) ((RpLight *)((RwUInt8 *)(ext) - _rpClumpLightExtOffset))
#define RPCLUMPLIGHTEXTFROMCONSTLIGHT(light) ((const RpClumpLightExt *)((const RwUInt8 *)(light) + _rpClumpLightExtOffset))

#include "clumps_abi.h"
#include "camera_abi.h"
typedef LibrwClumpGeometries rpGeometryList;
typedef struct RpClumpStreamWriteStatus RpClumpStreamWriteStatus;

struct RpClumpStreamWriteStatus
{
    RwStream *stream;
    rwFrameList fl;
    rpGeometryList gl;
    RwBool success;
};

typedef struct rpAtomicBinary _rpAtomicBinary;

struct rpAtomicBinary
{
    RwInt32 frameIndex;
    RwInt32 geomIndex;
    RwInt32 flags;
    RwInt32 unused;
};

#define rpATOMICSTREAMSTRUCTSIZE \
    (rwCHUNKHEADERSIZE + sizeof(_rpAtomicBinary) + rwCHUNKHEADERSIZE)

#include "registry.h"
#define atomicTKList (*LibrwRpAtomicRegistry())
#define clumpTKList (*LibrwRpClumpRegistry())

static RwInt32 _rpClumpLightExtOffset = 0;

#pragma GCC visibility push(default)
static LibrwPayloadPool atomics, clumps;
static RwBool active;
static LibrwAtomicImport observeAtomic;
static RwUInt32 lastSeenRightsPluginId, lastSeenExtraData;
void LibrwObserveAtomic(LibrwAtomicImport callback) { observeAtomic = callback; }
static void ClumpTidyDestroyClump(void *object, void *data)
{
    RpClumpDestroy((RpClump *)object);
}

static void ClumpTidyDestroyAtomic(void *object, void *data)
{
    RpAtomicDestroy((RpAtomic *)object);
}

RwStream *_rpReadAtomicRights(RwStream *s, RwInt32 len, void *obj, RwInt32 off, RwInt32 size)
{
    if ((len != 4 && len != 8) || !RwStreamReadInt32(s, (RwInt32 *)&lastSeenRightsPluginId, sizeof(RwInt32)))
    {
        return NULL;
    }

    if (len == sizeof(RwInt32) * 2)
    {
        if (!RwStreamReadInt32(s, (RwInt32 *)&lastSeenExtraData, sizeof(RwInt32)))
        {
            return NULL;
        }
    }

    return s;
}

RwStream *_rpWriteAtomicRights(RwStream *s, RwInt32 len, const void *obj, RwInt32 off, RwInt32 size)
{
    const RpAtomic *at = (const RpAtomic *)obj;

    if (!RwStreamWriteInt32(s, (RwInt32 *)&at->pipeline->pluginId, sizeof(RwInt32)))
    {
        return NULL;
    }

    if (!RwStreamWriteInt32(s, (RwInt32 *)&at->pipeline->pluginData, sizeof(RwInt32)))
    {
        return NULL;
    }

    return s;
}

RwInt32 _rpSizeAtomicRights(const void *obj, RwInt32 off, RwInt32 size)
{
    const RpAtomic *at = (const RpAtomic *)obj;

    if (at->pipeline && at->pipeline->pluginId)
    {
        return sizeof(RwInt32) * 2;
    }

    return 0;
}

static RpLight *CountLight(RpLight *light, void *pData)
{
    (*(RwInt32 *)pData)++;

    return light;
}

void _rpAtomicResyncInterpolatedSphere(RpAtomic *atomic);
static RpClump *ClumpCallBack(RpClump *clump, void *data);

RpAtomic *AtomicDefaultRenderCallBack(RpAtomic *atomic)
{
    RxPipeline *pipeline = atomic->pipeline;

    if (!pipeline)
    {
        pipeline = RXPIPELINEGLOBAL(currentAtomicPipeline);
    }

    if (RxPipelineExecute(pipeline, atomic, TRUE))
    {
        return atomic;
    }

    return NULL;
}

static RwBool chunk(RwStream *s, RwUInt32 id, RwUInt32 *length);
static void GeometryListDeinitialize(rpGeometryList *g)
{
    while (g->numGeoms) RpGeometryDestroy(g->geometries[--g->numGeoms]);
    if (g->geometries) RwFree(g->geometries);
    *g = (rpGeometryList){0};
}
static RwBool GeometryListFindGeometry(const rpGeometryList *g, const RpGeometry *geom, RwInt32 *index)
{
    for (int i = 0; i < g->numGeoms; ++i) if (g->geometries[i] == geom) {
        if (index) *index = i;
        return TRUE;
    }
    return FALSE;
}
static RwUInt32 GeometryListStreamGetSize(const rpGeometryList *g)
{
    uint64_t total = rwCHUNKHEADERSIZE + 4;
    for (int i = 0; i < g->numGeoms; ++i) {
        RwUInt32 n = RpGeometryStreamGetSize(g->geometries[i]);
        if (!n) return 0;
        total += (uint64_t)n + rwCHUNKHEADERSIZE;
    }
    return total <= UINT32_MAX ? total : 0;
}
static RwBool geometrySlots(rpGeometryList *g, int count)
{
    if (count < 0 || (size_t)count > INT_MAX / sizeof(RpGeometry *)) return FALSE;
    g->numGeoms = 0;
    g->geometries = count ? RwMalloc(sizeof(RpGeometry *) * count, rwMEMHINTDUR_EVENT | rwID_GEOMETRY) : NULL;
    return !count || g->geometries;
}
static RwBool GeometryListInitialize(rpGeometryList *g, RpClump *c)
{
    if (!geometrySlots(g, RpClumpGetNumAtomics(c))) return FALSE;
    for (RwLLLink *p = c->atomicList.link.next; p != &c->atomicList.link; p = p->next) {
        RpAtomic *a = rwLLLinkGetData(p, RpAtomic, inClumpLink);
        if (!a->geometry) { GeometryListDeinitialize(g); return FALSE; }
        if (!GeometryListFindGeometry(g, a->geometry, NULL))
            g->geometries[g->numGeoms++] = _rpGeometryAddRef(a->geometry);
    }
    return TRUE;
}
static RwBool GeometryListStreamWrite(const rpGeometryList *g, RwStream *s)
{
    RwUInt32 bytes = GeometryListStreamGetSize(g);
    if (!bytes || !RwStreamWriteChunkHeader(s, rwID_GEOMETRYLIST, bytes) ||
        !RwStreamWriteChunkHeader(s, rwID_STRUCT, 4) || !RwStreamWriteInt32(s, &g->numGeoms, 4)) return FALSE;
    for (int i = 0; i < g->numGeoms; ++i) if (!RpGeometryStreamWrite(g->geometries[i], s)) return FALSE;
    return TRUE;
}
static RwBool GeometryListStreamRead(RwStream *s, rpGeometryList *g)
{
    RwUInt32 bytes;
    RwInt32 count;
    if (!chunk(s, rwID_STRUCT, &bytes) || bytes != 4 || !RwStreamReadInt32(s, &count, 4) ||
        !geometrySlots(g, count)) return FALSE;
    while (g->numGeoms < count) {
        if (!chunk(s, rwID_GEOMETRY, NULL)) return FALSE;
        RpGeometry *geom = RpGeometryStreamRead(s);
        if (!geom) return FALSE;
        g->geometries[g->numGeoms++] = geom;
    }
    return TRUE;
}
static void *ClumpInitLightExt(void *object, RwInt32 offset, RwInt32 size)
{
    RpClumpLightExt *lightExt = RPCLUMPLIGHTEXTFROMLIGHT(object);

    rwLLLinkInitialize(&lightExt->inClumpLink);
    lightExt->clump = NULL;

    return object;
}

static void *ClumpDeInitLightExt(void *object, RwInt32 offset, RwInt32 size)
{
    return object;
}

static RpLight *DestroyClumpLight(RpLight *light, void *data)
{
    const RpClumpLightExt *lightExt = RPCLUMPLIGHTEXTFROMCONSTLIGHT(light);

    RpClumpRemoveLight(lightExt->clump, light);
    RpLightDestroy(light);

    return light;
}

static RpLight *ClumpLightStreamWrite(RpLight *light, void *pData)
{
    RpClumpStreamWriteStatus *status = (RpClumpStreamWriteStatus *)pData;
    RwInt32 frameIndex;

    if (_rwFrameListFindFrame(&status->fl, RpLightGetFrame(light), &frameIndex) &&
        RwStreamWriteChunkHeader(status->stream, rwID_STRUCT, sizeof(RwInt32)) &&
        RwStreamWriteInt32(status->stream, &frameIndex, sizeof(RwInt32)) && RpLightStreamWrite(light, status->stream))
    {
        return light;
    }

    status->success = FALSE;
    return NULL;
}

static RpLight *ClumpLightAddSize(RpLight *light, void *pData)
{
    uint64_t *size = pData;

    *size += rwCHUNKHEADERSIZE + sizeof(RwInt32);
    *size += RpLightStreamGetSize(light) + rwCHUNKHEADERSIZE;

    return light;
}

static RpClump *ClumpCallBack(RpClump *clump, void *data)
{
    return clump;
}

static RpAtomic *ClumpAtomicAddSize(RpAtomic *atomic, void *pData)
{
    uint64_t *size = pData;

    *size += rwCHUNKHEADERSIZE + sizeof(_rpAtomicBinary) + rwCHUNKHEADERSIZE;
    *size += _rwPluginRegistryGetSize(&atomicTKList, atomic) + rwCHUNKHEADERSIZE;

    return atomic;
}

static RpAtomic *ClumpAtomicStreamRead(RwStream *stream, rwFrameList *fl, rpGeometryList *gl);

static RpAtomic *ClumpAtomicStreamWrite(RpAtomic *a, void *data)
{
    RpClumpStreamWriteStatus *state = data;
    RwStream *s = state->stream;
    _rpAtomicBinary record = {.flags = RpAtomicGetFlags(a)};
    RwUInt32 bytes = state->gl.numGeoms ? _rwPluginRegistryGetSize(&atomicTKList, a) + rpATOMICSTREAMSTRUCTSIZE
                                       : RpAtomicStreamGetSize(a);
    state->success = bytes &&
        (!state->fl.numFrames || _rwFrameListFindFrame(&state->fl, RpAtomicGetFrame(a), &record.frameIndex)) &&
        (!state->gl.numGeoms || GeometryListFindGeometry(&state->gl, a->geometry, &record.geomIndex)) &&
        RwStreamWriteChunkHeader(s, rwID_ATOMIC, bytes) && RwStreamWriteChunkHeader(s, rwID_STRUCT, sizeof(record)) &&
        RwStreamWrite(s, &record, sizeof(record)) && (state->gl.numGeoms || RpGeometryStreamWrite(a->geometry, s)) &&
        _rwPluginRegistryWriteDataChunks(&atomicTKList, s, a);
    return state->success ? a : NULL;
}
RwBool PortLibrwAtomicPlugins(RwStream *stream, RpAtomic *atom)
{
    const RwUInt32 outerId = lastSeenRightsPluginId, outerData = lastSeenExtraData;
    RwBool ok;
    lastSeenRightsPluginId = lastSeenExtraData = 0;
    ok = _rwPluginRegistryReadDataChunks(&atomicTKList, stream, atom) != NULL;
    if (ok && lastSeenRightsPluginId)
        _rwPluginRegistryInvokeRights(&atomicTKList, lastSeenRightsPluginId, atom, lastSeenExtraData);
    lastSeenRightsPluginId = outerId;
    lastSeenExtraData = outerData;
    return ok;
}

static RpAtomic *ClumpAtomicStreamRead(RwStream *s, rwFrameList *frames, rpGeometryList *g)
{
    RwUInt32 n;
    _rpAtomicBinary r = {0};
    if (!chunk(s, rwID_STRUCT, &n) || n != sizeof(r)) return NULL;
    int imported = observeAtomic ? observeAtomic(s, n, &r.frameIndex, &r.geomIndex, &r.flags) : 0;
    if (imported < 0 || (!imported && RwStreamRead(s, &r, n) != n) ||
        (frames->numFrames && (unsigned)r.frameIndex >= (unsigned)frames->numFrames) ||
        (g->numGeoms && (unsigned)r.geomIndex >= (unsigned)g->numGeoms)) return NULL;
    RpAtomic *a = RpAtomicCreate();
    if (!a) return NULL;
    RpAtomicSetFlags(a, r.flags);
    if (frames->numFrames) RpAtomicSetFrame(a, frames->frames[r.frameIndex]);
    RpGeometry *geom = g->numGeoms ? g->geometries[r.geomIndex] :
                       chunk(s, rwID_GEOMETRY, NULL) ? RpGeometryStreamRead(s) : NULL;
    if (geom) {
        RpAtomicSetGeometry(a, geom, 0);
        if (!g->numGeoms) RpGeometryDestroy(geom);
        if (PortLibrwAtomicPlugins(s, a)) return a;
    }
    RpAtomicDestroy(a);
    return NULL;
}
static void *allocateGraphObject(LibrwObjectKind kind)
{
    return kind == LIBRW_ATOMIC ? LibrwPayloadNew(&atomics, rwID_ATOMIC) : LibrwPayloadNew(&clumps, rwID_CLUMP);
}
static void releaseGraphObject(LibrwObjectKind kind, void *o)
{ LibrwPayloadFree(kind == LIBRW_ATOMIC ? &atomics : &clumps, o); }
static void destroyAttachments(RpClump *clump)
{
    RpClumpForAllLights(clump, DestroyClumpLight, NULL);
}

static void missingFrame(void) { RWERROR((E_RP_WORLD_ATOMICNOFRAME)); }

RwInt32 _rpAtomicFreeListBlockSize = 128;
RwInt32 _rpAtomicFreeListPreallocBlocks = 1;

void RpAtomicSetFreeListCreateParams(RwInt32 blockSize, RwInt32 numBlocksToPrealloc)
{
    _rpAtomicFreeListBlockSize = blockSize;
    _rpAtomicFreeListPreallocBlocks = numBlocksToPrealloc;
}

RwInt32 _rpClumpFreeListBlockSize = 128;
RwInt32 _rpClumpFreeListPreallocBlocks = 1;

void RpClumpSetFreeListCreateParams(RwInt32 blockSize, RwInt32 numBlocksToPrealloc)
{
    _rpClumpFreeListBlockSize = blockSize;
    _rpClumpFreeListPreallocBlocks = numBlocksToPrealloc;
}

void *_rpClumpOpen(void *instance, RwInt32 offset, RwInt32 bytes)
{
    if (active || bytes != sizeof(rpClumpGlobals)) return NULL;
    if (!LibrwPayloadOpen(&atomics, instance, offset, sizeof(RwFreeList *), LIBRW_ATOMIC,
            atomicTKList.sizeOfStruct, _rpAtomicFreeListBlockSize, _rpAtomicFreeListPreallocBlocks, rwID_ATOMIC)) return NULL;
    if (!LibrwPayloadOpen(&clumps, instance, offset + offsetof(rpClumpGlobals, clumpFreeList), sizeof(RwFreeList *),
            LIBRW_CLUMP, clumpTKList.sizeOfStruct, _rpClumpFreeListBlockSize, _rpClumpFreeListPreallocBlocks, rwID_CLUMP)) {
        LibrwPayloadClose(&atomics, instance, offset, NULL);
        return NULL;
    }
    LibrwGraphHost graph = {&atomicTKList, &clumpTKList, NULL, NULL, allocateGraphObject, releaseGraphObject,
        AtomicDefaultRenderCallBack, ClumpCallBack, RpAtomicGetWorld, destroyAttachments, missingFrame, _rpClumpLightExtOffset};
    LibrwBindGraph(&graph);
    active = TRUE;
    return instance;
}
void *_rpClumpClose(void *instance, RwInt32 offset, RwInt32 bytes)
{
    active = FALSE;
    LibrwPayloadClose(&clumps, instance, offset + offsetof(rpClumpGlobals, clumpFreeList), ClumpTidyDestroyClump);
    LibrwPayloadClose(&atomics, instance, offset, ClumpTidyDestroyAtomic);
    LibrwBindGraph(NULL);
    return instance;
}
RwBool _rpClumpRegisterExtensions(void)
{
    if (!LibrwRegisterClumpCameras()) return FALSE;

    _rpClumpLightExtOffset = RpLightRegisterPlugin(sizeof(RpClumpLightExt), rwID_CLUMP, ClumpInitLightExt,
                                                   ClumpDeInitLightExt, NULL);

    return _rpClumpLightExtOffset >= 0;
}

RwInt32 RpClumpGetNumLights(RpClump *clump)
{
    RwInt32 nNumLights = 0;

    RpClumpForAllLights(clump, CountLight, &nNumLights);

    return nNumLights;
}

RpClump *RpClumpCreateSpace(const RwV3d *position, RwReal radius)
{
    RpClump *clump;
    RpGeometry *geometry;
    RwFrame *frame;
    RpAtomic *atomic;
    RwV3d *pos;

    geometry = RpGeometryCreateSpace(radius);
    if (!geometry)
    {
        return NULL;
    }

    frame = RwFrameCreate();
    if (!frame)
    {
        RpGeometryDestroy(geometry);
        return NULL;
    }

    pos = &RwFrameGetMatrix(frame)->pos;
    *pos = *position;

    atomic = RpAtomicCreate();
    if (!atomic)
    {
        RwFrameDestroy(frame);
        RpGeometryDestroy(geometry);
        return NULL;
    }

    clump = RpClumpCreate();
    if (!clump)
    {
        RpAtomicDestroy(atomic);
        RwFrameDestroy(frame);
        RpGeometryDestroy(geometry);
        return NULL;
    }

    RpAtomicSetFrame(atomic, frame);
    RpAtomicSetGeometry(atomic, geometry, 0);

    RpAtomicSetFlags(atomic, RpAtomicGetFlags(atomic) & ~rpATOMICRENDER);
    RpGeometryDestroy(geometry);

    RpClumpAddAtomic(clump, atomic);
    RpClumpSetFrame(clump, frame);

    return clump;
}

RpClump *RpClumpForAllLights(RpClump *clump, RpLightCallBack callback, void *pData)
{
    RwLLLink *end, *cur, *next;

    cur = rwLinkListGetFirstLLLink(&clump->lightList);
    end = rwLinkListGetTerminator(&clump->lightList);
    while (cur != end)
    {
        RpLight *light = RPLIGHTFROMCLUMPLIGHTEXT(rwLLLinkGetData(cur, RpClumpLightExt, inClumpLink));

        next = rwLLLinkGetNext(cur);

        if (!callback(light, pData))
        {
            return clump;
        }

        cur = next;
    }

    return clump;
}

RpClump *RpLightGetClump(const RpLight *light)
{
    const RpClumpLightExt *lightExt = RPCLUMPLIGHTEXTFROMCONSTLIGHT(light);

    return lightExt->clump;
}

RpClump *RpClumpSetCallBack(RpClump *clump, RpClumpCallBack callback)
{
    if (callback)
    {
        clump->callback = callback;
    }
    else
    {
        clump->callback = ClumpCallBack;
    }

    return clump;
}

RpClumpCallBack RpClumpGetCallBack(const RpClump *clump)
{
    if (clump->callback != ClumpCallBack)
    {
        return clump->callback;
    }

    return NULL;
}

RpClump *RpClumpRemoveLight(RpClump *clump, RpLight *light)
{
    RpClumpLightExt *lightExt = RPCLUMPLIGHTEXTFROMLIGHT(light);

    rwLinkListRemoveLLLink(&lightExt->inClumpLink);
    rwLLLinkInitialize(&lightExt->inClumpLink);
    lightExt->clump = NULL;

    return clump;
}

RwUInt32 RpAtomicStreamGetSize(RpAtomic *atomic)
{
    RwUInt32 size;

    size = RpGeometryStreamGetSize(atomic->geometry) + rpATOMICSTREAMSTRUCTSIZE;
    size += _rwPluginRegistryGetSize(&atomicTKList, atomic) + rwCHUNKHEADERSIZE;

    return size;
}

RpAtomic *RpAtomicStreamWrite(RpAtomic *atomic, RwStream *stream)
{
    RpClumpStreamWriteStatus streamStatus = {0};

    streamStatus.success = TRUE;
    streamStatus.stream = stream;
    streamStatus.fl.numFrames = 0;
    streamStatus.gl.numGeoms = 0;

    return ClumpAtomicStreamWrite(atomic, &streamStatus);
}

RpAtomic *RpAtomicStreamRead(RwStream *stream)
{
    rwFrameList fl;
    rpGeometryList gl;

    fl.numFrames = 0;
    gl.numGeoms = 0;

    return ClumpAtomicStreamRead(stream, &fl, &gl);
}

RpClumpChunkInfo *_rpClumpChunkInfoRead(RwStream *s, RpClumpChunkInfo *out, RwInt32 *bytes)
{
    RwUInt32 n;
    if (!chunk(s, rwID_STRUCT, &n) || (n != 4 && n != sizeof(*out))) return NULL;
    memset(out, 0, sizeof(*out));
    if (RwStreamRead(s, out, n) != n) return NULL;
    *bytes = n + rwCHUNKHEADERSIZE;
    return out;
}
RwInt32 RpAtomicSetStreamAlwaysCallBack(RwUInt32 pluginID, RwPluginDataChunkAlwaysCallBack alwaysCB)
{
    return _rwPluginRegistryAddPlgnStrmlwysCB(&atomicTKList, pluginID, alwaysCB);
}

RwInt32 RpAtomicSetStreamRightsCallBack(RwUInt32 pluginID, RwPluginDataChunkRightsCallBack rightsCB)
{
    return _rwPluginRegistryAddPlgnStrmRightsCB(&atomicTKList, pluginID, rightsCB);
}

RwInt32 RpClumpSetStreamAlwaysCallBack(RwUInt32 pluginID, RwPluginDataChunkAlwaysCallBack alwaysCB)
{
    return _rwPluginRegistryAddPlgnStrmlwysCB(&clumpTKList, pluginID, alwaysCB);
}

RwInt32 RpAtomicGetPluginOffset(RwUInt32 pluginID)
{
    return _rwPluginRegistryGetPluginOffset(&atomicTKList, pluginID);
}

RwBool RpAtomicValidatePlugins(const RpAtomic *atomic)
{
    return TRUE;
}

RwBool RpClumpValidatePlugins(const RpClump *clump)
{
    return TRUE;
}

static rwFrameList *clumpFramesRead(RwStream *s, rwFrameList *f)
{
    if (!_rwFrameListStreamRead(s, f)) { *f = (rwFrameList){0}; return NULL; }
    RwBool valid = f->numFrames > 0 && f->frames && f->frames[0];
    for (RwInt32 i = 0; valid && i < f->numFrames; ++i)
        if (!f->frames[i] || f->frames[i]->root != f->frames[0]) valid = FALSE;
    if (valid) return f;
    for (RwInt32 i = f->numFrames; i > 0;) {
        RwFrame *frame = f->frames[--i];
        if (frame && !RwFrameGetParent(frame)) RwFrameDestroyHierarchy(frame);
    }
    _rwFrameListDeinitialize(f);
    *f = (rwFrameList){0};
    return NULL;
}
static RwBool clumpWords(RwStream *s, RwInt32 *p, RwUInt32 n, RwBool write)
{
    return write ? RwStreamWriteInt32(s, p, n) != NULL : RwStreamReadInt32(s, p, n) != NULL;
}
static RwBool clumpHeader(RwStream *s, RwUInt32 id, RwUInt32 n)
{ return RwStreamWriteChunkHeader(s, id, n) != NULL; }
static RwBool clumpPlugins(RwStream *s, RpClump *c, RwBool write)
{
    return write ? _rwPluginRegistryWriteDataChunks(&clumpTKList, s, c) != NULL :
                   _rwPluginRegistryReadDataChunks(&clumpTKList, s, c) != NULL;
}
static RwUInt32 clumpPluginSize(RpClump *c) { return _rwPluginRegistryGetSize(&clumpTKList, c); }
static uint64_t clumpObjectsSize(RpClump *c)
{
    uint64_t n = 0;
    RpClumpForAllAtomics(c, ClumpAtomicAddSize, &n);
    RpClumpForAllLights(c, ClumpLightAddSize, &n);
    return n;
}
static RwBool clumpObjectsWrite(RpClump *c, RwStream *s, rwFrameList *f, rpGeometryList *g)
{
    RpClumpStreamWriteStatus state = {s, *f, *g, TRUE};
    RpClumpForAllAtomics(c, ClumpAtomicStreamWrite, &state);
    if (state.success) RpClumpForAllLights(c, ClumpLightStreamWrite, &state);
    return state.success;
}
static RwBool clumpLightRead(RwStream *s, RpClump *c, RwFrame *f)
{
    RpLight *light = RpLightStreamRead(s);
    if (!light) return FALSE;
    RpLightSetFrame(light, f);
    RpClumpAddLight(c, light);
    return TRUE;
}
static RwBool chunk(RwStream *s, RwUInt32 id, RwUInt32 *length)
{
    RwUInt32 version;
    return RwStreamFindChunk(s, id, length, &version) &&
        version >= rwLIBRARYBASEVERSION && version <= rwLIBRARYCURRENTVERSION;
}
CLUMP_ABI RpClump *RpClumpStreamRead(RwStream *s)
{
    rwFrameList frames = {0};
    LibrwClumpGeometries geometry = {0};
    RwInt32 counts[3] = {0}, index;
    RwUInt32 length;
    RpClump *clump;
    if (!active || !chunk(s, rwID_STRUCT, &length) ||
        (length != 4 && length != 12) || !clumpWords(s, counts, length, FALSE)) return NULL;
    for (unsigned k = 0; k < 3; ++k) if (counts[k] < 0) return NULL;
    clump = RpClumpCreate();
    if (!clump) return NULL;
    if (!chunk(s, rwID_FRAMELIST, NULL) || !clumpFramesRead(s, &frames)) goto fail;
    /* A valid frame list has one hierarchy, owned by the clump from here on. */
    if (frames.numFrames <= 0 || !frames.frames || !frames.frames[0]) goto fail;
    RpClumpSetFrame(clump, frames.frames[0]);
    if (!chunk(s, rwID_GEOMETRYLIST, NULL) || !GeometryListStreamRead(s, &geometry)) goto fail;
    for (RwInt32 i = 0; i < counts[0]; ++i) {
        RpAtomic *atomic;
        if (!chunk(s, rwID_ATOMIC, NULL)) goto fail;
        atomic = ClumpAtomicStreamRead(s, &frames, &geometry);
        if (!atomic) goto fail;
        RpClumpAddAtomic(clump, atomic);
    }
    for (unsigned kind = 1; kind < 3; ++kind) {
        for (RwInt32 i = 0; i < counts[kind]; ++i) {
            if (!chunk(s, rwID_STRUCT, &length) || length != 4 ||
                !clumpWords(s, &index, 4, FALSE) || index < 0 || index >= frames.numFrames ||
                !chunk(s, kind == 1 ? rwID_LIGHT : rwID_CAMERA, NULL)) goto fail;
            if (kind == 1) {
                if (!clumpLightRead(s, clump, frames.frames[index])) goto fail;
            } else {
                RwCamera *camera = RwCameraStreamRead(s);
                if (!camera) goto fail;
                RwCameraSetFrame(camera, frames.frames[index]);
                if (!RpClumpAddCamera(clump, camera)) {
                    RwCameraDestroy(camera);
                    goto fail;
                }
            }
        }
    }
    if (!clumpPlugins(s, clump, FALSE)) goto fail;
    GeometryListDeinitialize(&geometry);
    _rwFrameListDeinitialize(&frames);
    return clump;
fail:
    /* Drop shared geometry references before destroying attached atomics. */
    GeometryListDeinitialize(&geometry);
    _rwFrameListDeinitialize(&frames);
    RpClumpDestroy(clump);
    return NULL;
}
static RwBool prepare(RpClump *c, rwFrameList *f, LibrwClumpGeometries *g)
{
    if (!active || !RpClumpGetFrame(c) || !_rwFrameListInitialize(f, RpClumpGetFrame(c))) return FALSE;
    if (!GeometryListInitialize(g, c)) { _rwFrameListDeinitialize(f); *f = (rwFrameList){0}; return FALSE; }
    return TRUE;
}
typedef struct {
    RwStream *stream;
    rwFrameList *frames;
    RwBool ok;
} CameraWriter;

static RwCamera *writeCamera(RwCamera *camera, void *data)
{
    CameraWriter *writer = data;
    RwInt32 index;
    writer->ok = _rwFrameListFindFrame(writer->frames, RwCameraGetFrame(camera), &index) &&
        RwStreamWriteChunkHeader(writer->stream, rwID_STRUCT, sizeof(index)) &&
        RwStreamWriteInt32(writer->stream, &index, sizeof(index)) && RwCameraStreamWrite(camera, writer->stream);
    return writer->ok ? camera : NULL;
}
static RwCamera *cameraSize(RwCamera *camera, void *data)
{
    uint64_t *total = data;
    RwUInt32 bytes = RwCameraStreamGetSize(camera);
    if (!bytes) { *total = UINT64_MAX; return NULL; }
    *total += (uint64_t)bytes + 2 * rwCHUNKHEADERSIZE + sizeof(RwInt32);
    return camera;
}
static RwUInt32 size(RpClump *c, rwFrameList *f, LibrwClumpGeometries *g)
{
    uint64_t n = 12 + rwCHUNKHEADERSIZE;
    n += (uint64_t)_rwFrameListStreamGetSize(f) + rwCHUNKHEADERSIZE;
    n += (uint64_t)GeometryListStreamGetSize(g) + rwCHUNKHEADERSIZE;
    n += clumpObjectsSize(c);
    n += (uint64_t)clumpPluginSize(c) + rwCHUNKHEADERSIZE;
    RpClumpForAllCameras(c, cameraSize, &n);
    return n <= UINT32_MAX ? (RwUInt32)n : 0;
}
CLUMP_ABI RwUInt32 RpClumpStreamGetSize(RpClump *c)
{
    rwFrameList f = {0}; LibrwClumpGeometries g = {0};
    if (!prepare(c, &f, &g)) return 0;
    RwUInt32 n = size(c, &f, &g);
    GeometryListDeinitialize(&g); _rwFrameListDeinitialize(&f);
    return n;
}
CLUMP_ABI RpClump *RpClumpStreamWrite(RpClump *c, RwStream *s)
{
    rwFrameList f = {0}; LibrwClumpGeometries g = {0};
    RwInt32 counts[3] = {0};
    if (!prepare(c, &f, &g)) return NULL;
    for (RwLLLink *p = c->atomicList.link.next; p != &c->atomicList.link; p = p->next) ++counts[0];
    counts[1] = RpClumpGetNumLights(c); counts[2] = RpClumpGetNumCameras(c);
    CameraWriter writer = {s, &f, TRUE};
    RwUInt32 n = size(c, &f, &g);
    RwBool ok = n && clumpHeader(s, rwID_CLUMP, n) && clumpHeader(s, rwID_STRUCT, 12) &&
        clumpWords(s, counts, 12, TRUE) && _rwFrameListStreamWrite(&f, s) &&
        GeometryListStreamWrite(&g, s) && clumpObjectsWrite(c, s, &f, &g) &&
        RpClumpForAllCameras(c, writeCamera, &writer) && writer.ok && clumpPlugins(s, c, TRUE);
    /* Both arrays must be released even after a partial stream write. */
    GeometryListDeinitialize(&g); _rwFrameListDeinitialize(&f);
    return ok ? c : NULL;
}

#pragma GCC visibility pop
