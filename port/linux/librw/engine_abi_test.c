#include "math_abi.h"
#include "../../../src/RenderWare/src/plcore/bamatrix.h"
#include "../../../src/RenderWare/src/plcore/bastream.h"
#include <rpuvanim.h>
#include "fx_abi.h"
#include "matfx_backend.h"
#include "skin_backend.h"
#include "skin_pose.h"
#include "RenderWare/plugin/skin2/skin.h"
#include "registry.h"
#include "engine_abi.h"
#include "attach_abi.h"
#include "device_abi.h"
#include "device_light_abi.h"
#include "sector_abi.h"
#include "usage_abi.h"
#include "../../../src/RenderWare/src/pipe/p2/bapipe.h"
#include "hierarchy_abi.h"
#include "animation_abi.h"
#include "images_abi.h"
#include "resample_abi.h"
#include "lights_abi.h"
#include "graph_abi.h"
#include "RenderWare/world/bageomet.h"
#include "RenderWare/world/bamateri.h"
#include "RenderWare/world/balight.h"
#include <rtbmp.h>
#include <rtpng.h>
#include <stdio.h>
#include "streams_abi.h"
#include "keyframe_abi.h"
#include "immediate_abi.h"
#include <assert.h>
#include <stdint.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static int callbacks;
static RwV3d *vectorOverride(RwV3d *out, const RwV3d *in, const RwMatrix *m)
{
    ++callbacks;
    *out = *in;
    return out;
}
static void mathTest(void)
{
    RwMatrix a = {0}, b = {0};
    RwV3d points[33], d = {1, 2, 3}, z = {0, 0, 1};
    assert(RwMatrixTranslate(&a, &d, rwCOMBINEREPLACE));
    assert(RwMatrixRotate(&b, &z, 90, rwCOMBINEREPLACE));
    assert(RwMatrixMultiply(&a, &a, &b));
    for (int i = 0; i < 33; ++i) points[i] = (RwV3d){i, 0, 0};
    assert(RwV3dTransformPoints(points, points, 33, &a) == points);
    assert(fabsf(points[32].x + 2) < 1e-4f && fabsf(points[32].y - 33) < 1e-4f);
    assert(RwMatrixInvert(&a, &a));
    RwV3dTransformPoints(points, points, 33, &a);
    for (int i = 0; i < 33; ++i) {
        assert(fabsf(points[i].x - i) < 1e-4f && fabsf(points[i].y) < 1e-4f);
        assert(fabsf(points[i].z) < 1e-4f);
    }
    LibrwVectorOverride(vectorOverride, NULL, NULL, NULL);
    RwV3dTransformPoint(&d, &d, &a);
    LibrwBindMath(NULL);
    RwV3dTransformPoint(&d, &d, &a);
    assert(callbacks == 1 && !RwMatrixCreate());
}

static int errors, live, reject;
static void error(RwInt32 code) { assert(code); ++errors; }
static RwStream *create(void) { ++live; return calloc(1, sizeof(RwStream)); }
static void destroy(RwStream *s) { --live; free(s); }
static void *alloc(RwUInt32 n, RwUInt32 flags) { return reject ? NULL : malloc(n); }
static void *resize(void *p, RwUInt32 n, RwUInt32 flags) { return reject ? NULL : realloc(p, n); }
static void streamTest(void)
{
    LibrwStreamsHost host = {NULL, create, destroy, alloc, resize, error};
    errors = 0;
    LibrwBindStreams(&host);
    assert(!RwStreamOpen((RwStreamType)-1, rwSTREAMREAD, NULL) && !live && errors == 1);
    RwStream *s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMWRITE, NULL);
    RpHAnimKeyFrame f[2] = {0};
    RtAnimAnimation animation = {.pFrames = f, .numFrames = 2};
    f[0].prevFrame = &f[1]; f[1].prevFrame = &f[0];
    f[0].q.real = 1; f[1].t.z = 3;
    assert(s && live == 1 && RpHAnimKeyFrameStreamGetSize(&animation) == 72);
    reject = 1;
    assert(!RpHAnimKeyFrameStreamWrite(&animation, s) && !s->Type.memory.position);
    reject = 0;
    assert(RpHAnimKeyFrameStreamWrite(&animation, s));
    RwUInt8 bytes[rwSTREAMSTACKSIZE] = {0};
    reject = 1;
    assert(!RwStreamWrite(s, bytes, sizeof(bytes)) && s->Type.memory.position == 72);
    reject = 0;
    RwMemory memory;
    assert(RwStreamClose(s, &memory) && memory.length == 72 && memory.start[32] == 36);
    memset(f, 0, sizeof(f));
    s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &memory);
    assert(RpHAnimKeyFrameStreamRead(s, &animation));
    assert(f[0].prevFrame == f+1 && f[1].prevFrame == f && f[0].q.real == 1 && f[1].t.z == 3);
    s->Type.memory.position = 0;
    memory.start[32] = 1;
    assert(!RpHAnimKeyFrameStreamRead(s, &animation));
    memory.start[32] = 36;
    s->Type.memory.position = 0;
    --s->Type.memory.nSize;
    assert(!RpHAnimKeyFrameStreamRead(s, &animation));
    assert(!RwStreamSkip(s, UINT32_MAX));
    assert(RwStreamClose(s, NULL) && !live);
    free(memory.start);
    LibrwBindStreams(NULL);
    assert(!RwStreamOpen(rwSTREAMMEMORY, rwSTREAMWRITE, NULL));
}

static int begins, ends, spans, seen, refuse;
static int beginDraw(LibrwTopology type, int alpha, const float *matrix)
{
    ++begins;
    assert(!RwIm3DEnd() && !RwIm3DRenderLine(0, 1));
    if (refuse) return 0;
    if (type == LIBRW_TRIANGLES) {
        assert(!alpha && matrix && matrix[12] == 42 && matrix[15] == 1);
    } else assert(type == LIBRW_LINE_STRIP && alpha && !matrix);
    return 1;
}
static void vertices(const LibrwDrawVertex *v, unsigned count, int uv)
{
    ++spans;
    if (uv) {
        assert(count == 3 && v[0].xyz[0] == 2 && v[0].uv[1] == 0.25f);
        assert(!memcmp(v[0].rgba, (unsigned char[]){1,2,3,4}, 4));
    } else assert(v[0].xyz[0] == seen);
    seen += count;
}
static void endDraw(int pop) { assert(pop == !ends); ++ends; }
static void immediateTest(void)
{
    rwImmediGlobals g;
    LibrwDrawSink sink = {beginDraw, vertices, endDraw};
    assert(!_rwIm3DOpen(&g, 0, sizeof(g)));
    LibrwBindImmediate(&sink);
    assert(!_rwIm3DOpen(&g, 0, sizeof(g)) && _rxPipelineOpen());
    assert(_rwIm3DOpen(&g, 0, sizeof(g)) && !_rwIm3DOpen(&g, 0, sizeof(g)));
    RxPipeline *original = RwIm3DGetRenderPipeline(rwPRIMTYPETRILIST);
    assert(original && original == RwIm3DGetRenderPipeline(rwPRIMTYPEPOLYLINE));
    RwIm3DVertex input[129] = {0};
    for (int i = 0; i < 129; ++i) input[i].objVertex.x = i;
    input[2].v = 0.25f;
    RwIm3DVertexSetRGBA(input+2, 1, 2, 3, 4);
    RwMatrix matrix = {0}; matrix.pos.x = 42;
    assert(RwIm3DTransform(input, 3, &matrix, rwIM3D_VERTEXUV | rwIM3D_ALLOPAQUE));
    assert(!RwIm3DRenderTriangle(3,1,0) && !begins);
    assert(!RwIm3DRenderTriangle(65536,1,0) && !begins);
    refuse = 1;
    assert(!RwIm3DRenderTriangle(2,1,0) && begins == 1 && !ends);
    refuse = 0;
    assert(RwIm3DRenderTriangle(2,1,0) && seen == 3 && spans == 1 && ends == 1);
    assert(!g.curPool.stash.indices && RwIm3DEnd() && !RwIm3DEnd());
    seen = 0;
    assert(RwIm3DTransform(input, 129, NULL, 0));
    assert(RwIm3DRenderPrimitive(rwPRIMTYPEPOLYLINE) && seen == 129 && spans == 3 && ends == 2);
    assert(RwIm3DEnd());
    RxPipeline *borrowed = RxPipelineCreate();
    assert(borrowed && RwIm3DSetRenderPipeline(borrowed, rwPRIMTYPETRILIST) == borrowed);
    assert(_rwIm3DClose(&g, 0, sizeof(g)) && !_rwIm3DClose(&g, 0, sizeof(g)));
    assert(!RwIm3DGetTransformPipeline() && RxPipelineLock(borrowed));
    _rxPipelineDestroy(borrowed);
    assert(_rwIm3DOpen(&g, 0, sizeof(g)) && _rwIm3DClose(&g, 0, sizeof(g)));
    assert(_rxPipelineClose());
    LibrwBindImmediate(NULL);
}
/* Device failures are injected at each ownership boundary. No actual
 * platform module, file, GPU context or engine singleton is required. */
static RwDevice device;
static int failedRequest, opens, closes, stops, attachFailed;
static int denyIndex;
static RwBool request(RwInt32 requestId, void *out, void *data, RwInt32 n)
{
    if (requestId == rwDEVICESYSTEMSTOP) ++stops;
    if (requestId == failedRequest) return FALSE;
    if (requestId == rwDEVICESYSTEMREGISTER) *(RwDevice *)out = device;
    return TRUE;
}
static void *noFile(const char *path, const char *mode) { return NULL; }
static RwBool gammaSet(RwReal gamma) { return TRUE; }
static void *memory(size_t n, RwUInt32 hint) { return denyIndex ? NULL : malloc(n); }
static void *init(void *p, RwInt32 off, RwInt32 len) { ++opens; return p; }
static void *last(void *p, RwInt32 off, RwInt32 len) { return reject ? NULL : p; }
static void *term(void *p, RwInt32 off, RwInt32 len) { ++closes; return p; }
static int liveNodes, failSector;
static RwBool drawWorld(RxPipelineNode *node, const RxPipelineNodeParam *params)
{
    return params->dataParam == node;
}
static RwBool startNode(RxPipelineNode *node)
{
    assert(!RXPIPELINEGLOBAL(currentAtomicPipeline) && !RXPIPELINEGLOBAL(currentWorldSectorPipeline));
    if (failSector && liveNodes) return FALSE;
    ++liveNodes;
    return TRUE;
}
static void endNode(RxPipelineNode *node)
{
    assert(!RXPIPELINEGLOBAL(currentAtomicPipeline) && !RXPIPELINEGLOBAL(currentWorldSectorPipeline));
    assert(liveNodes > 0);
    --liveNodes;
}
static RxNodeDefinition atomicNode = {
    .name = "atomic", .editable = rxNODEDEFCONST,
    .nodeMethods = {.nodeBody = drawWorld, .pipelineNodeInit = startNode, .pipelineNodeTerm = endNode}
};
static RxNodeDefinition sectorNode;
static void *startWorld(void *instance, RwInt32 off, RwInt32 size)
{
    return _rpWorldPipelineOpen() ? instance : NULL;
}
static void *endWorld(void *instance, RwInt32 off, RwInt32 size)
{
    _rpWorldPipelineClose();
    return instance;
}
static void worldDefaultsTest(void)
{
    RxPipeline *a = RXPIPELINEGLOBAL(currentAtomicPipeline), *s = RXPIPELINEGLOBAL(currentWorldSectorPipeline);
    assert(liveNodes == 2 && a && s && a != s && !_rpWorldPipelineOpen());
    assert(a->pluginId == rwID_WORLDPLUGIN && s->pluginId == rwID_WORLDPLUGIN);
    assert(RxPipelineExecute(a, a->nodes, FALSE) && RxPipelineExecute(s, s->nodes, FALSE));
    RxPipeline *custom = RxPipelineCreate();
    assert(custom && RpAtomicSetDefaultPipeline(custom) == custom && RpAtomicSetDefaultPipeline(NULL) == a);
    assert(RpWorldSetDefaultSectorPipeline(custom) == custom && RpWorldSetDefaultSectorPipeline(NULL) == s);
    assert(RpMaterialSetDefaultPipeline(custom) == custom);
    _rxPipelineDestroy(a);
    assert(!RxPipelineLock(a) && liveNodes == 2);
    _rpWorldPipelineClose();
    assert(!liveNodes && !RXPIPELINEGLOBAL(platformAtomicPipeline) && !RXPIPELINEGLOBAL(platformWorldSectorPipeline));
    assert(!RXPIPELINEGLOBAL(currentMaterialPipeline) && RxPipelineLock(custom));
    _rxPipelineDestroy(custom);
    assert(_rpWorldPipelineOpen() && liveNodes == 2);
}
static void payloadTest(void)
{
    RwPluginRegistry *lights = LibrwLightRegistry(), *geo = LibrwRpGeometryRegistry(), *sectors = LibrwSectorRegistry();
    const RwUInt32 id = rwID_RXWORLDDEVICEMODULE;
    assert(LibrwDeviceLightIsAttached() && LibrwDeviceLightAttach() && !LibrwUsageAttach());
    assert(sectors == &sectorTKList && RpWorldSectorGetPluginOffset(id) >= (RwInt32)sizeof(RpWorldSector));
    assert(LibrwRegistryFind(geo, id)->size == 4 && !LibrwRegistryFind(sectors, id)->writeCB);
    RpWorldSector *s = calloc(1, sectors->sizeOfStruct), *t = calloc(1, sectors->sizeOfStruct);
    RpGeometry *g = calloc(1, geo->sizeOfStruct);
    assert(s && t && g && LibrwRegistryInit(geo, g) && LibrwRegistryInit(sectors, s) && LibrwRegistryInit(sectors, t));
    assert(!RpD3D9GeometryGetUsageFlags(g) && !RpD3D9WorldSectorGetUsageFlags(s));
    RpD3D9GeometrySetUsageFlags(g, rpD3D9GEOMETRYUSAGE_DYNAMICPOSITIONS);
    RpD3D9WorldSectorSetUsageFlags(s, rpD3D9WORLDSECTORUSAGE_CREATETANGENTS);
    LibrwRegistryCopy(sectors, t, s);
    assert(RpD3D9WorldSectorGetUsageFlags(t) == rpD3D9WORLDSECTORUSAGE_CREATETANGENTS);
    assert(RpD3D9GeometryGetUsageFlags(g) == rpD3D9GEOMETRYUSAGE_DYNAMICPOSITIONS);
    LibrwRegistryDestroy(sectors, t); LibrwRegistryDestroy(sectors, s); LibrwRegistryDestroy(geo, g);
    assert(!RpD3D9GeometryGetUsageFlags(g) && !RpD3D9WorldSectorGetUsageFlags(s));
    free(s); free(t); free(g);

    RpLight *lamps[40];
    for (int i = 0; i < 40; ++i) {
        lamps[i] = calloc(1, lights->sizeOfStruct);
        assert(lamps[i] && LibrwRegistryInit(lights, lamps[i]));
        if (!i || i == 32) {
            denyIndex = 1;
            assert(LibrwDeviceLightGetIndex(lamps[i]) == -1);
            denyIndex = 0;
        }
        assert(LibrwDeviceLightGetIndex(lamps[i]) == (i < 8 ? i : -1));
    }
    LibrwDeviceLightParams params;
    assert(LibrwDeviceLightGetParams(lamps[0], &params) && params.softSpotExponent == 5 &&
           params.constant == 1 && params.linear == 0 && params.quadratic == 5);
    params.linear = 3;
    assert(LibrwDeviceLightSetParams(lamps[0], &params));
    LibrwRegistryCopy(lights, lamps[1], lamps[0]);
    assert(LibrwDeviceLightGetParams(lamps[1], &params) && params.linear == 3);
    assert(LibrwDeviceLightGetIndex(lamps[1]) == 1 && LibrwDeviceLightGetIndex(lamps[0]) == 0);
    for (int i = 39; i > 0; --i) {
        LibrwRegistryDestroy(lights, lamps[i]);
        free(lamps[i]);
    }
    RpLight *clone = calloc(1, lights->sizeOfStruct);
    assert(clone && LibrwRegistryInit(lights, clone));
    LibrwRegistryCopy(lights, clone, lamps[0]);
    assert(LibrwDeviceLightGetIndex(clone) == 1);
    LibrwRegistryDestroy(lights, clone); free(clone);
    LibrwRegistryDestroy(lights, lamps[0]); free(lamps[0]);
}
static RwBool attach(void)
{
    return RwEngineRegisterPlugin(0, 2, init, term) >= 0 && !attachFailed &&
           RwEngineRegisterPlugin(0, 3, last, NULL) >= 0 &&
           RwEngineRegisterPlugin(sizeof(rwPipeGlobals), rwID_PIPEMODULE, _rwRenderPipelineOpen, _rwRenderPipelineClose) >= 0;
}
static void uvTest(void)
{
    RwPluginRegistry *reg = LibrwMaterialRegistry();
    RwPluginRegEntry *plugin = LibrwRegistryFind(reg, rwID_UVANIMPLUGIN);
    assert(plugin && _rpUVAnimDictSchema.dictionaries && !RtDictSchemaInit(&_rpUVAnimDictSchema));
    for (unsigned type = 0; type < 2; ++type) {
        RwUInt32 channel = type;
        assert(!RpUVAnimCreate("uv", 9, 18, 1, &channel, type));
        RpUVAnim *a = RpUVAnimCreate("uv", 1, 2, 1, &channel, type);
        assert(a && a->customData == (RpUVAnimKeyFrame *)a->pFrames + 2);
        RpUVAnimKeyFrame *frames = a->pFrames;
        memset(frames, 0, 2 * sizeof(*frames));
        frames[0].prevFrame = &frames[1];
        frames[1].prevFrame = &frames[0];
        frames[1].time = 1;
        frames[1].data.linear.uv[4] = 2;
        RtDict *dict = RtDictSchemaCreateDict(&_rpUVAnimDictSchema);
        assert(dict && RtDictAddEntry(dict, a) && RpUVAnimDestroy(a));
        RwMemory mem;
        RwStream *s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMWRITE, NULL);
        assert(s && RtDictStreamWrite(dict, s) && RwStreamClose(s, &mem));
        assert(RtDictDestroy(dict));
        s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &mem);
        assert(s && RwStreamFindChunk(s, rwID_UVANIMDICT, NULL, NULL));
        dict = RtDictSchemaStreamReadDict(&_rpUVAnimDictSchema, s);
        assert(dict && RwStreamClose(s, NULL));
        a = RtDictFindNamedEntry(dict, "uv");
        assert(a && ((_rpUVAnimCustomData *)a->customData)->refCount == 1);
        /* A truncated frame must leave the provided inline metadata in place. */
        RwMemory shortData = {mem.start + mem.length - RpUVAnimKeyFrameStreamGetSize(a), 68};
        s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &shortData);
        void *tail = a->customData;
        assert(s && !RpUVAnimKeyFrameStreamRead(s, a) && a->customData == tail && RwStreamClose(s, NULL));
        RwInt32 invalid = a->numFrames;
        memcpy(mem.start + mem.length - sizeof(invalid), &invalid, sizeof(invalid));
        s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &mem);
        assert(s && RwStreamFindChunk(s, rwID_UVANIMDICT, NULL, NULL));
        assert(!RtDictSchemaStreamReadDict(&_rpUVAnimDictSchema, s) && RwStreamClose(s, NULL));
        RwFree(mem.start);
        /* MatFX runs before UV in the material registry and copies borrowed pointers. */
        RwFreeList pool = {0};
        LibrwFXHost fxHost = {.materialOffset = reg->sizeOfStruct, .materialData = &pool};
        rpMatFXMaterialData sourceFX = {0}, copiedFX = {0};
        sourceFX.data[0].flag = rpMATFXEFFECTUVTRANSFORM;
        size_t bytes = reg->sizeOfStruct + sizeof(rpMatFXMaterialData *);
        RpMaterial *m = calloc(1, bytes), *copy = calloc(1, bytes);
        assert(m && copy && LibrwRegistryInit(reg, m) && LibrwRegistryInit(reg, copy));
        *(rpMatFXMaterialData **)((RwUInt8 *)m + fxHost.materialOffset) = &sourceFX;
        *(rpMatFXMaterialData **)((RwUInt8 *)copy + fxHost.materialOffset) = &copiedFX;
        LibrwBindFX(&fxHost);
        assert(!RpMaterialSetUVAnim(m, a, RP_UVANIM_MAXSLOTS));
        assert(RpMaterialSetUVAnim(m, a, 2) && RpMaterialSetUVAnim(m, a, 2));
        assert(RpMaterialUVAnimSetCurrentTime(m, 0.5f));
        assert(RpMaterialUVAnimApplyUpdate(m));
        copiedFX = sourceFX;
        LibrwRegistryCopy(reg, copy, m);
        RpUVAnimMaterialExtension *left = (void *)((RwUInt8 *)m + plugin->offset);
        RpUVAnimMaterialExtension *right = (void *)((RwUInt8 *)copy + plugin->offset);
        assert(left->uv[channel] && right->uv[channel] && left->uv[channel] != right->uv[channel]);
        assert(left->interp[2] != right->interp[2] && right->interp[2]->currentTime == 0.5f);
        assert(((RpUVAnimInterpFrame *)rtANIMGETINTERPFRAME(right->interp[2], 0))->data.linear.uv[4] == 1);
        assert(RtDictSchemaSetCurrentDict(&_rpUVAnimDictSchema, dict));
        RwInt32 length = plugin->getSizeCB(m, plugin->offset, plugin->size);
        s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMWRITE, NULL);
        assert(s && plugin->writeCB(s, length, m, plugin->offset, plugin->size));
        assert(RwStreamClose(s, &mem) && mem.length == (unsigned)length);
        s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &mem);
        assert(s && plugin->readCB(s, length, m, plugin->offset, plugin->size));
        assert(RwStreamClose(s, NULL) && left->interp[2]->pCurrentAnim == a);
        RwMatrix *updated[2];
        assert(RpMatFXMaterialGetUVTransformMatrices(m, &updated[0], &updated[1]));
        assert(updated[channel] == left->uv[channel]);
        RwFree(mem.start);
        assert(RtDictDestroy(dict));
        assert(!RtDictSchemaGetCurrentDict(&_rpUVAnimDictSchema));
        LibrwRegistryDestroy(reg, m);
        assert(((_rpUVAnimCustomData *)a->customData)->refCount == 1 && RpMaterialUVAnimAddAnimTime(copy, 0.1f));
        RwMatrix *bound[2];
        assert(RpMatFXMaterialGetUVTransformMatrices(copy, &bound[0], &bound[1]));
        assert(bound[channel] == right->uv[channel]);
        LibrwRegistryDestroy(reg, copy);
        LibrwBindFX(NULL);
        free(m); free(copy);
    }
}
LibrwRasterBackend testRasterBackend(void);
void rasterTests(void);

static int rejectPipe;
static RwBool skinNode(RxPipelineNode *node) { return node && rejectPipe != 1; }
static RwBool fxNode(RxPipelineNode *node, RwBool atomic) { return node && (atomic || rejectPipe != 2); }
static void *pluginObject(RwPluginRegistry *r)
{
    void *p = calloc(1, r->sizeOfStruct);
    assert(p && LibrwRegistryInit(r, p));
    return p;
}
static void dropPluginObject(RwPluginRegistry *r, void *p)
{
    LibrwRegistryDestroy(r, p);
    free(p);
}
static RwMemory writePayload(RwPluginRegEntry *e, void *o)
{
    RwMemory mem = {0};
    RwInt32 n = e->getSizeCB(o, e->offset, e->size);
    RwStream *s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMWRITE, NULL);
    assert(n > 0 && s && e->writeCB(s, n, o, e->offset, e->size));
    assert(RwStreamClose(s, &mem) && mem.length == (unsigned)n);
    return mem;
}
static RwBool readPayload(RwPluginRegEntry *e, void *o, RwMemory mem, RwInt32 n)
{
    RwStream *s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &mem);
    assert(s);
    RwBool ok = e->readCB(s, n, o, e->offset, e->size) != NULL;
    if (ok) assert(s->Type.memory.position == (unsigned)n);
    assert(RwStreamClose(s, NULL));
    return ok;
}
static void skinPoseTests(void)
{
    RwMatrix unit = {.right.x = 1, .up.y = 1, .at.z = 1};
    RwMatrix bind[2] = {unit, unit}, pose[2] = {unit, unit};
    bind[0].pos.x = 2;
    pose[0].pos.y = 3;
    pose[1].pos.x = 4;
    RpSkin skin = {.boneData = {.numBones = 2, .invBoneToSkinMat = bind}, .vertexMaps.maxWeights = 4};
    RpHAnimHierarchy h = {.numNodes = 2, .pMatrixArray = pose};
    RpAtomic atomic = {0};
    RwFrame root = {.root = &root, .ltm = unit};
    root.ltm.pos.x = 7;
    rwObjectSetParent(&atomic, &root);
    assert(LibrwSkinWeightCount(&skin) == 4);
    const RwMatrix *m = LibrwSkinPose(&atomic, &skin, &h, FALSE);
    assert(m && !m[0].flags && m[0].pos.x == -5 && m[0].pos.y == 3 && m[1].pos.x == -3);
    /* Two atomics can share a hierarchy in one render frame. */
    RwFrame other = {.root = &other, .ltm = unit};
    rwObjectSetParent(&atomic, &other);
    assert(LibrwSkinPose(&atomic, &skin, &h, FALSE) == m && m[0].pos.x == 2);
    rwObjectSetParent(&atomic, &root);
    assert(LibrwSkinPose(NULL, &skin, &h, TRUE) == m && m[0].pos.x == 2);
    h.flags = rpHANIMHIERARCHYLOCALSPACEMATRICES;
    assert(LibrwSkinPose(NULL, &skin, &h, FALSE) == m && m[0].pos.x == 2);
    assert(LibrwSkinPose(&atomic, &skin, &h, TRUE) == m && m[0].pos.x == 9);
    RpHAnimNodeInfo info[2] = {{.pFrame = &other}, {.pFrame = &root}};
    h.pNodeInfo = info;
    h.flags |= rpHANIMHIERARCHYNOMATRICES;
    assert(LibrwSkinPose(NULL, &skin, &h, TRUE) == m && m[1].pos.x == 7);
    assert(LibrwSkinPose(&atomic, &skin, &h, FALSE) == m && m[0].pos.x == -5 && m[1].pos.x == 0);
    info[1].pFrame = NULL;
    assert(!LibrwSkinPose(&atomic, &skin, &h, FALSE));
    h.flags = 0;
    h.numNodes = 3;
    assert(!LibrwSkinPose(&atomic, &skin, &h, FALSE));
    h.numNodes = 2;
    assert(!LibrwSkinPose(NULL, &skin, &h, FALSE));
    assert(!LibrwSkinPose(&atomic, &skin, NULL, FALSE));

    RwMatrixWeights weights[] = {{.25f,.25f,.25f,.25f}, {1,0,1,0}, {0,1,0,0}};
    RwUInt32 indices[] = {0x01000100, 0x00ff0001, 0xff};
    RwV3d v[] = {{1,2,3},{4,5,6},{7,8,9}};
    struct Vertex { RwV3d pos, normal; RwUInt32 guard; } out[3] = {0};
    out[0].guard = 42;
    out[2].pos.x = 13;
    assert(LibrwSkinBlend(3, weights, indices, pose, 2, (RwUInt8 *)out, v,
                          (RwUInt8 *)&out[0].normal, v, sizeof(*out)));
    assert(out[0].pos.x == 3 && out[0].pos.y == 3.5f && out[0].normal.y == 2 && out[0].guard == 42);
    assert(out[1].pos.x == 8 && out[1].normal.x == 4 && out[2].pos.x == 13);
    RwV3d positions[3];
    assert(LibrwSkinBlend(3, weights, indices, pose, 2, (RwUInt8 *)positions, v, NULL, NULL, sizeof(RwV3d)));
    assert(positions[1].x == 8);
    indices[0] = 0x02000000;
    assert(!LibrwSkinBlend(1, weights, indices, pose, 2, (RwUInt8 *)positions, v, NULL, NULL, sizeof(RwV3d)));
}

static void skinRecords(void)
{
    RwPluginRegistry *gr = LibrwRpGeometryRegistry(), *ar = LibrwRpAtomicRegistry();
    RwPluginRegEntry *e = LibrwRegistryFind(gr, rwID_SKINPLUGIN), *a = LibrwRegistryFind(ar, rwID_SKINPLUGIN);
    RpGeometry *src = pluginObject(gr), *dst = pluginObject(gr);
    RpAtomic *atom = pluginObject(ar), *clone = pluginObject(ar);
    RwMatrixWeights weights = {.w0 = .25f, .w1 = .75f};
    RwMatrix inverse[2] = {0};
    RwUInt32 index = 0x100;
    src->numVertices = dst->numVertices = 1;
    atom->geometry = dst;
    RpSkin *skin = RpSkinCreate(1, 2, &weights, &index, inverse);
    assert(e && a && skin && RpSkinGeometrySetSkin(src, skin));
    RwMemory m = writePayload(e, src);
    for (unsigned i = 0; i < m.length; ++i) {
        RwMemory shortData = {m.start, i};
        assert(!readPayload(e, dst, shortData, m.length) && !RpSkinGeometryGetSkin(dst));
    }
    m.start[4] = 2;
    assert(!readPayload(e, dst, m, m.length) && !RpSkinGeometryGetSkin(dst));
    m.start[4] = 0;
    assert(readPayload(e, dst, m, m.length));
    skin = RpSkinGeometryGetSkin(dst);
    assert(skin && skin->vertexMaps.matrixIndices[0] == 1 && skin->vertexMaps.matrixWeights->w0 == .75f);
    assert(readPayload(a, atom, m, m.length) && RpSkinGeometryGetSkin(dst) == skin);
    assert(RpMatFXAtomicEnableEffects(atom) && a->alwaysCB(atom, a->offset, a->size));
    assert(atom->pipeline && atom->pipeline->pluginId == rwID_SKINPLUGIN);
    RpHAnimHierarchy hierarchy = {0};
    RpSkinAtomicSetHAnimHierarchy(atom, &hierarchy);
    LibrwRegistryCopy(ar, clone, atom);
    assert(RpSkinAtomicGetHAnimHierarchy(clone) == &hierarchy && RpMatFXAtomicQueryEffects(clone));
    RwFree(m.start);
    for (int legacy = 0; legacy < 2; ++legacy) {
        RwUInt32 wire[26] = {1};
        wire[2 + legacy] = 0x3f800000;
        RwMemory old = {(RwUInt8 *)wire, legacy ? 104 : 92};
        dropPluginObject(gr, dst);
        atom->geometry = dst = pluginObject(gr);
        dst->numVertices = 1;
        if (legacy) assert(readPayload(a, atom, old, old.length));
        else assert(readPayload(e, dst, old, old.length));
        skin = RpSkinGeometryGetSkin(dst);
        assert(skin && skin->boneData.numUsedBones == 1 && skin->vertexMaps.maxWeights == 1);
    }
    dropPluginObject(ar, clone); dropPluginObject(ar, atom);
    dropPluginObject(gr, dst); dropPluginObject(gr, src);
}
static void fxRecords(void)
{
    RwPluginRegistry *r = LibrwMaterialRegistry();
    RwPluginRegEntry *e = LibrwRegistryFind(r, rwID_MATERIALEFFECTSPLUGIN);
    RpMaterial *src = pluginObject(r), *dst = pluginObject(r);
    assert(e && RpMatFXMaterialSetEffects(src, rpMATFXEFFECTBUMPENVMAP));
    assert(RpMatFXMaterialSetupBumpMap(src, NULL, NULL, .25f));
    assert(RpMatFXMaterialSetupEnvMap(src, NULL, NULL, TRUE, .75f));
    RwMemory m = writePayload(e, src);
    assert(RpMatFXMaterialSetEffects(dst, rpMATFXEFFECTDUALUVTRANSFORM));
    for (unsigned i = 0; i < m.length; ++i) {
        RwMemory shortData = {m.start, i};
        assert(!readPayload(e, dst, shortData, m.length));
        assert(RpMatFXMaterialGetEffects(dst) == rpMATFXEFFECTDUALUVTRANSFORM);
    }
    assert(readPayload(e, dst, m, m.length));
    assert(RpMatFXMaterialGetBumpMapCoefficient(dst) == .25f && RpMatFXMaterialGetEnvMapCoefficient(dst) == .75f);
    assert(RpMatFXMaterialGetEnvMapFrameBufferAlpha(dst));
    RwFree(m.start);
    RwTexture t = {.refCount = 1};
    assert(RpMatFXMaterialSetEffects(src, rpMATFXEFFECTDUALUVTRANSFORM));
    assert(RpMatFXMaterialSetupDualTexture(src, &t, rwBLENDONE, rwBLENDZERO));
    LibrwRegistryCopy(r, dst, src);
    assert(t.refCount == 3 && RpMatFXMaterialGetDualTexture(dst) == &t);
    dropPluginObject(r, dst); dropPluginObject(r, src);
    assert(t.refCount == 1);
}
static RpMeshHeader *rejectMesh(RpBuildMesh *mesh, void *data)
{
    assert(data == mesh);
    return NULL;
}
static void meshRecords(void)
{
    RpMaterial *m = RpMaterialCreate();
    RpMaterialList list = {.numMaterials = 1, .materials = &m};
    RpBuildMesh *b = _rpBuildMeshCreate(0);
    assert(m && b && !_rpBuildMeshCreate(UINT32_MAX));
    assert(_rpBuildMeshAddTriangle(b, m, 0,1,2, 0,0,0,0));
    assert(_rpBuildMeshAddTriangle(b, m, 2,1,3, 0,0,0,0));
    assert(_rpBuildMeshAddTriangle(b, m, 4,5,6, 0,0,0,0));
    assert(RpMeshSetTriStripMethod(rejectMesh, b) && !_rpMeshOptimise(b, rpMESHHEADERTRISTRIP));
    assert(b->numTriangles == 3 && RpMeshSetTriStripMethod(NULL, NULL));
    RpTriStripMeshCallBack modes[] = {RpBuildMeshGenerateTrivialTriStrip, RpBuildMeshGeneratePreprocessTriStrip,
        RpBuildMeshGenerateExhaustiveTriStrip, RpBuildMeshGenerateExhaustiveIgnoreWindingTriStrip,
        RpBuildMeshGeneratePreprocessIgnoreWindingTriStrip, RpBuildMeshGenerateDefaultIgnoreWindingTriStrip,
        _rpTriListMeshGenerate};
    for (unsigned i = 0; i < sizeof(modes)/sizeof(*modes); ++i) {
        RpMeshHeader *h = modes[i](b, NULL);
        assert(h && h->numMeshes && h->totalIndicesInMesh >= 7 && _rpMeshDestroy(h));
    }
    RpMeshHeader *h = _rpMeshOptimise(b, rpMESHHEADERTRISTRIP);
    assert(h && h->numMeshes == 1 && h->totalIndicesInMesh == 9);
    const RxVertexIndex expected[] = {0,1,2,3,3,4,4,5,6};
    RpGeometry g = {0};
    g.object.type = rpGEOMETRY;
    RwMemory mem;
    RwStream *s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMWRITE, NULL);
    assert(s && _rpMeshWrite(h, &g, s, &list) && RwStreamClose(s, &mem));
    assert(mem.length == (unsigned)_rpMeshSize(h, &g) && _rpMeshDestroy(h));
    for (unsigned i = 0; i <= mem.length; ++i) {
        RwMemory part = {mem.start, i};
        s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &part);
        h = _rpMeshRead(s, &g, &list);
        assert(RwStreamClose(s, NULL) && !!h == (i == mem.length));
    }
    RpMesh *mesh = (RpMesh *)(h+1);
    assert(mesh->material == m && mesh->numIndices == 9 && !memcmp(expected, mesh->indices, sizeof(expected)));
    assert(_rpMeshDestroy(h));
    mem.start[12]++;
    s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &mem);
    assert(!_rpMeshRead(s, &g, &list) && RwStreamClose(s, NULL));
    RwFree(mem.start);
    RpGeometry *src = RpGeometryCreate(3, 1, rpGEOMETRYNORMALS | rpGEOMETRYPRELIT | rpGEOMETRYTEXTURED);
    assert(src && RpGeometryAddMorphTarget(src) == 1);
    assert(RpGeometryTriangleSetVertexIndices(src, src->triangles, 0, 1, 2));
    assert(RpGeometryTriangleSetMaterial(src, src->triangles, m) && RpMaterialDestroy(m));
    src->morphTarget[1].verts[2].z = 77;
    src->texCoords[0][1].u = .25f;
    src->preLitLum[2].blue = 42;
    s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMWRITE, NULL);
    assert(s && RpGeometryStreamWrite(src, s) && RwStreamClose(s, &mem));
    assert(mem.length == RpGeometryStreamGetSize(src) + rwCHUNKHEADERSIZE && RpGeometryDestroy(src));
    s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &mem);
    assert(s && RwStreamFindChunk(s, rwID_GEOMETRY, NULL, NULL));
    RpGeometry *dst = RpGeometryStreamRead(s);
    assert(dst && dst->mesh && dst->numMorphTargets == 2 && dst->morphTarget[1].verts[2].z == 77);
    assert(dst->texCoords[0][1].u == .25f && dst->preLitLum[2].blue == 42 && dst->triangles->vertIndex[1] == 1);
    assert(RwStreamClose(s, NULL) && RpGeometryDestroy(dst));
    RwFree(mem.start);
}
static void pipelinePlugins(void)
{
    failedRequest = -1;
    const LibrwDevice plan = {device, testRasterBackend(), &atomicNode, &sectorNode};
    LibrwEngineHost host = {noFile, FALSE, attach, gammaSet};
    LibrwBindEngine(&host);
    assert(LibrwBindDevice(&plan) && LibrwBindSkinBackend(skinNode) && LibrwBindMatFXBackend(fxNode));
    for (int pass = 0; pass < 2; ++pass) {
        assert(RwEngineInit(NULL, pass ? rwENGINEINITNOFREELISTS : 0, 0));
        assert(RwEngineRegisterPlugin(sizeof(rwStreamGlobals), rwID_STREAMMODULE,
                                      _rwStreamModuleOpen, _rwStreamModuleClose) >= 0);
        assert(RwEngineRegisterPlugin(sizeof(rpMeshGlobals), rwID_MESHMODULE, _rpMeshOpen, _rpMeshClose) >= 0);
        assert(RwEngineRegisterPlugin(sizeof(RwFreeList *), rwID_GEOMETRYMODULE, _rpGeometryOpen, _rpGeometryClose) >= 0);
        assert(RwEngineRegisterPlugin(sizeof(rpMaterialGlobals), rwID_MATERIALMODULE, _rpMaterialOpen, _rpMaterialClose) >= 0);
        PortDescribeSkin(); PortDescribeFX();
        assert(RpSkinPluginAttach() && RpMatFXPluginAttach());
        RwEngineOpenParams params = {0};
        assert(RwEngineOpen(&params));
        for (rejectPipe = 1; rejectPipe <= 2; ++rejectPipe) {
            assert(!RwEngineStart() && !liveNodes && !_rpSkinGetAlignedMatrixCache() && !MatFXInfo.MaterialData);
        }
        rejectPipe = 0;
        for (int repeat = 0; repeat < 2; ++repeat) {
            assert(RwEngineStart() && liveNodes == 3);
            RwMatrix *cache = _rpSkinGetAlignedMatrixCache();
            assert(cache && !((uintptr_t)cache & 15) && cache[255].pos.x == 0);
            cache[255].pos.x = 1;
            skinPoseTests(); skinRecords(); fxRecords(); meshRecords();
            assert(RwEngineStop() && !liveNodes && !_rpSkinGetAlignedMatrixCache() && !MatFXInfo.MaterialData);
        }
        assert(RwEngineClose() && RwEngineTerm());
    }
    assert(LibrwBindDevice(NULL) && LibrwBindSkinBackend(NULL) && LibrwBindMatFXBackend(NULL));
    LibrwBindEngine(NULL);
}
static void worldRecords(void)
{
    RwBBox bbox = {.inf = {-10, -20, -30}, .sup = {10, 20, 30}};
    RpWorld *world = RpWorldCreate(&bbox);
    RwV3d center = {1, 2, 3};
    RpClump *clump = RpClumpCreateSpace(&center, 4);
    assert(world && clump && RpWorldSectorGetWorld((RpWorldSector *)world->rootSector) == world);
    assert(RpWorldAddClump(world, clump) && RpClumpGetWorld(clump) == world);
    assert(RpWorldRemoveClump(world, clump) && !RpClumpGetWorld(clump));
    RwMemory m;
    RwStream *s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMWRITE, NULL);
    assert(s && RpWorldStreamWrite(world, s) && RwStreamClose(s, &m));
    assert(m.length == RpWorldStreamGetSize(world) + rwCHUNKHEADERSIZE && RpWorldDestroy(world));
    for (unsigned i = 0; i <= m.length; ++i) {
        RwMemory prefix = {m.start, i};
        s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &prefix);
        world = RwStreamFindChunk(s, rwID_WORLD, NULL, NULL) ? RpWorldStreamRead(s) : NULL;
        assert(!!world == (i == m.length) && RwStreamClose(s, NULL));
    }
    assert(world->boundingBox.sup.y == 20 && RpWorldSectorGetWorld((RpWorldSector *)world->rootSector) == world);
    assert(RpWorldDestroy(world));
    RwFree(m.start);
    s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMWRITE, NULL);
    assert(s && RpClumpStreamWrite(clump, s) && RwStreamClose(s, &m));
    assert(m.length == RpClumpStreamGetSize(clump) + rwCHUNKHEADERSIZE && RpClumpDestroy(clump));
    for (unsigned i = 0; i <= m.length; ++i) {
        RwMemory prefix = {m.start, i};
        s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &prefix);
        clump = RwStreamFindChunk(s, rwID_CLUMP, NULL, NULL) ? RpClumpStreamRead(s) : NULL;
        assert(!!clump == (i == m.length) && RwStreamClose(s, NULL));
    }
    assert(RpClumpGetNumAtomics(clump) == 1 && RpClumpGetFrame(clump)->modelling.pos.x == 1);
    assert(RpClumpDestroy(clump));
    RwFree(m.start);
}
static void readerWorld(void)
{
    const LibrwDevice plan = {device, testRasterBackend(), &atomicNode, &sectorNode};
    assert(LibrwBindDevice(&plan));
    for (int pass = 0; pass < 3; ++pass) {
        LibrwEngineHost host = {noFile, pass == 2, attach, gammaSet};
        LibrwBindEngine(&host);
        assert(RwEngineInit(NULL, pass == 1 ? rwENGINEINITNOFREELISTS : 0, 0));
        assert(LibrwRegisterFrames(NULL));
        assert(RwEngineRegisterPlugin(sizeof(rwStreamGlobals), rwID_STREAMMODULE,
                                      _rwStreamModuleOpen, _rwStreamModuleClose) >= 0);
        PortDescribeWorld();
        assert(RpWorldPluginAttach());
        RwEngineOpenParams params = {0};
        assert(RwEngineOpen(&params));
        for (int cycle = 0; cycle < 2; ++cycle) {
            assert(RwEngineStart());
            worldRecords();
            assert(RwEngineStop() && !liveNodes);
        }
        assert(RwEngineClose() && RwEngineTerm());
    }
    assert(LibrwBindDevice(NULL));
    LibrwBindEngine(NULL);
}
static void engineTest(void)
{
    LibrwEngineHost host = {noFile, FALSE, attach, gammaSet};
    device.fpSystem = request;
    LibrwBindEngine(&host);
    RwEngineOpenParams params = {0};
    assert(!RwEngineInit(NULL, 0, 0) && !_rwDeviceGetHandle());
    sectorNode = atomicNode;
    sectorNode.name = "sector";
    const LibrwDevice plan = {device, testRasterBackend(), &atomicNode, &sectorNode};
    assert(LibrwBindDevice(&plan));
    const LibrwModulePlan world = {.engine = {{0, rwID_WORLDMODULE, startWorld, endWorld, NULL}}};
    LibrwDescribeModule(LIBRW_WORLD_MODULE, &world);
    assert(RwEngineInit(NULL, 0, 0));
    assert(RpLightRegisterPlugin(4, LIBRW_DEVICE_LIGHT_PLUGIN_ID, NULL, NULL, NULL) >= 0);
    assert(!RpWorldPluginAttach() && !LibrwDeviceLightIsAttached() && RwEngineTerm());
    attachFailed = 1;
    assert(!RwEngineInit(NULL, 0, 0));
    attachFailed = 0;
    for (int pass = 0; pass < 2; ++pass) {
        assert(RwEngineInit(NULL, 0, 0));
        assert(!LibrwBindDevice(NULL) && _rwDeviceGetHandle());
        assert(!LibrwRegistryFind(LibrwRwRasterRegistry(), rwID_DEVICEMODULE));
        if (pass) assert(RpWorldSectorRegisterPlugin(8, 0x4321, NULL, NULL, NULL) >= 0);
        assert(RpWorldPluginAttach());
        PortDescribeAnimation();
        PortDescribeUV();
        assert(RwEngineRegisterPlugin(sizeof(rwMatrixGlobals), rwID_MATRIXMODULE, _rwMatrixOpen, _rwMatrixClose) >= 0);
        assert(RwEngineRegisterPlugin(sizeof(rwStreamGlobals), rwID_STREAMMODULE,
                                      _rwStreamModuleOpen, _rwStreamModuleClose) >= 0);
        assert(RtAnimInitialize() && RpUVAnimPluginAttach());
        RWSRCGLOBAL(memoryFuncs).rwmalloc = memory;
        payloadTest();
        void *before = RwEngineInstance;
        failedRequest = rwDEVICESYSTEMOPEN;
        assert(!RwEngineOpen(&params) && RwEngineInstance == before);
        failedRequest = -1;
        assert(RwEngineOpen(&params) && RwEngineInstance != before);
        assert(!RwEngineInit(NULL, 0, 0) && !RwEngineTerm());
        reject = 1;
        assert(!RwEngineStart() && opens == closes);
        reject = 0;
        failSector = 1;
        assert(!RwEngineStart() && opens == closes && !liveNodes && !atomicNode.InputPipesCnt && !sectorNode.InputPipesCnt);
        failSector = 0;
        assert(RwEngineStart() && opens == closes + 1 && !RwEngineClose());
        worldDefaultsTest();
        uvTest();
        failedRequest = pass ? rwDEVICESYSTEMSTOP : -1;
        assert(!!RwEngineStop() == !pass);
        assert(!RwEngineStop() && opens == closes && stops == 3*(pass+1) && !liveNodes);
        assert(!_rpUVAnimDictSchema.dictionaries && !RtAnimGetInterpolatorInfo(rwID_UVANIMLINEAR));
        assert(RwEngineClose() && RwEngineInstance == before && RwEngineTerm());
        assert(!_rwDeviceGetHandle() && !LibrwDeviceLightIsAttached());
        assert(LibrwSectorRegistry()->sizeOfStruct == sizeof(RpWorldSector));
    }
    assert(RwEngineInit(NULL, rwENGINEINITNOFREELISTS, 0));
    RwFreeList storage;
    RwFreeList *pool = RwFreeListCreateAndPreallocateSpace(31, 2, 8, 1, &storage, 0);
    assert(pool == &storage && pool->entrySize == 32 && !RwFreeListPurge(pool));
    void *slot = RwFreeListAlloc(pool, 0);
    assert(slot && RwFreeListFree(pool, slot) && RwFreeListDestroy(pool));
    assert(RwEngineTerm());
    assert(LibrwBindDevice(NULL));
    LibrwBindEngine(NULL);
}

static RwUInt8 blob[4096];
static size_t pos, length;
static void *openBlob(const char *path, const char *mode)
{
    pos = 0;
    if (*mode == 'w') length = 0;
    return blob;
}
static int closeBlob(void *data) { return 0; }
static int eofBlob(void *data) { return pos == length; }
static size_t readBlob(void *buf, size_t size, size_t n, void *data)
{
    assert(size == 1 && pos <= length);
    if (n > length - pos) n = length - pos;
    memcpy(buf, blob+pos, n); pos += n; return n;
}
static size_t writeBlob(const void *buf, size_t size, size_t n, void *data)
{
    assert(size == 1 && pos <= sizeof(blob));
    if (n > sizeof(blob) - pos) return 0;
    memcpy(blob+pos, buf, n); pos += n; length = pos; return n;
}
static void *pixels(RwUInt32 bytes) { return calloc(1, bytes); }
static void quantTest(void)
{
    RwRGBA colors[3] = {{255,0,0,255}, {0,255,0,0}, {255,0,0,255}}, palette[16];
    RwImage image = {.width = 3, .height = 1, .stride = 12, .depth = 32, .cpPixels = (RwUInt8 *)colors};
    RwPalQuant q;
    assert(RwPalQuantInit(&q));
    RwPalQuantAddImage(&q, &image, 1);
    assert(RwPalQuantResolvePalette(palette, 16, &q) == 2);
    RwUInt8 bytes[4] = {0,0,0,0x5a}, packed[2] = {0,0xa0};
    RwPalQuantMatchImage(bytes, 4, 8, FALSE, &q, &image);
    RwPalQuantMatchImage(packed, 2, 4, TRUE, &q, &image);
    assert(bytes[0] != bytes[1] && bytes[0] == bytes[2] && bytes[3] == 0x5a);
    assert(packed[0] == bytes[0] + 16*bytes[1] && packed[1] == 0xa0 + bytes[2]);
    for (int i = 0; i < 3; ++i) assert(!memcmp(&colors[i], &palette[bytes[i]], 4));
    assert(RwPalQuantResolvePalette(palette, 1, &q) == 1);
    assert(palette[0].red == 170 && palette[0].green == 85 && palette[0].alpha == 170);
    RwPalQuantTerm(&q);
    assert(!q.root && !q.cubefreelist);
    RwRGBA gradient[256];
    for (int i = 0; i < 256; ++i) gradient[i] = (RwRGBA){i,i,i,255};
    image.width = 256; image.stride = sizeof(gradient); image.cpPixels = (RwUInt8 *)gradient;
    assert(RwPalQuantInit(&q));
    RwPalQuantAddImage(&q, &image, 1);
    assert(RwPalQuantResolvePalette(palette, 16, &q) == 16);
    RwUInt8 map[256];
    RwPalQuantMatchImage(map, 256, 4, FALSE, &q, &image);
    for (int i = 0; i < 256; ++i) assert(map[i] < 16 && abs(palette[map[i]].red-i) <= 16);
    RwPalQuantTerm(&q);

    /* A near-tied split changes five decoded colors if the two variances
     * are accumulated independently. Resolve twice to check leaf reuse. */
    RwUInt8 pixels[31*17*4], indices[31*17];
    RwRGBA full[256];
    uint32_t seed = 542107963u;
    for (size_t i = 0; i < sizeof(pixels); ++i) {
        seed = seed * 1664525u + 1013904223u;
        pixels[i] = seed >> 24;
    }
    image = (RwImage){.depth = 32, .width = 31, .height = 17, .stride = 124, .cpPixels = pixels};
    assert(RwPalQuantInit(&q));
    RwPalQuantAddImage(&q, &image, 1);
    for (int pass = 0; pass < 2; ++pass) {
        assert(RwPalQuantResolvePalette(full, 256, &q) == 256);
        RwPalQuantMatchImage(indices, 31, 8, FALSE, &q, &image);
        assert(!memcmp(&full[indices[85]], &(RwRGBA){75,242,52,29}, sizeof(RwRGBA)));
        assert(!memcmp(&full[indices[238]], &(RwRGBA){76,240,64,47}, sizeof(RwRGBA)));
    }
    RwPalQuantTerm(&q);
}

static int objects, rights;
static void *countObject(void *obj, RwInt32 offset, RwInt32 size) { ++objects; return obj; }
static void *dropObject(void *obj, RwInt32 offset, RwInt32 size) { --objects; return obj; }
static RwBool readRights(void *obj, RwInt32 offset, RwInt32 size, RwUInt32 value)
{
    assert(value == 0xabcdef01u);
    ++rights;
    return TRUE;
}
static void registerStreamObjects(void)
{
    assert(RpLightRegisterPlugin(0, 777, countObject, dropObject, NULL) >= 0);
    assert(RpMaterialRegisterPlugin(0, 777, countObject, dropObject, NULL) >= 0);
    assert(RpMaterialRegisterPlugin(0, rwID_RIGHTTORENDER, NULL, NULL, NULL) >= 0);
    assert(RpMaterialRegisterPluginStream(rwID_RIGHTTORENDER, _rpReadMaterialRights, _rpWriteMaterialRights,
                                          _rpSizeMaterialRights) >= 0);
    assert(RpMaterialSetStreamRightsCallBack(777, readRights) >= 0);
}
static void streamObjects(void)
{
    assert(!objects);
    RwMemory mem;
    RwStream *s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMWRITE, NULL);
    RpLight *lamp = RpLightCreate(rpLIGHTPOINT);
    assert(lamp && RpLightSetRadius(lamp, 4.5f) && RpLightStreamWrite(lamp, s));
    assert(RpLightDestroy(lamp) && RwStreamClose(s, &mem) && !objects);
    s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &mem);
    assert(RwStreamFindChunk(s, rwID_LIGHT, NULL, NULL));
    lamp = RpLightStreamRead(s);
    assert(lamp && lamp->radius == 4.5f && RpLightGetType(lamp) == rpLIGHTPOINT);
    assert(RpLightDestroy(lamp) && !objects);
    s->Type.memory.position = rwCHUNKHEADERSIZE;
    --s->Type.memory.nSize;
    assert(!RpLightStreamRead(s) && !objects);
    RwStreamClose(s, NULL);
    RwFree(mem.start);
    for (int invalid = 0; invalid <= 1; ++invalid) {
        s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMWRITE, NULL);
        RwInt32 indices[] = {2, -1, invalid};
        RpMaterialChunkInfo wire = {.color = {1,2,3,255}, .surfaceProps = {1,0.25f,1}};
        assert(RwStreamWriteChunkHeader(s, rwID_STRUCT, sizeof(indices)) && RwStreamWriteInt32(s, indices, sizeof(indices)));
        assert(RwStreamWriteChunkHeader(s, rwID_MATERIAL, sizeof(wire)+2*rwCHUNKHEADERSIZE));
        assert(RwStreamWriteChunkHeader(s, rwID_STRUCT, sizeof(wire)) && RwStreamWrite(s, &wire, sizeof(wire)));
        assert(RwStreamWriteChunkHeader(s, rwID_EXTENSION, 0) && RwStreamClose(s, &mem));
        s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &mem);
        RpMaterialList list = {0};
        if (invalid) assert(!_rpMaterialListStreamRead(s, &list) && !list.materials && !list.numMaterials);
        else {
            assert(_rpMaterialListStreamRead(s, &list) && list.numMaterials == 2);
            assert(list.materials[0] == list.materials[1] && list.materials[0]->refCount == 2);
            assert(list.materials[0]->color.green == 2);
            _rpMaterialListDeinitialize(&list);
        }
        assert(!objects && RwStreamClose(s, NULL));
        RwFree(mem.start);
    }
    RpMaterialList original = {0}, copy = {0}, result = {0};
    RpMaterial *m = RpMaterialCreate();
    RxPipeline pipe = {.pluginId = 777, .pluginData = 0xabcdef01u};
    assert(m && objects == 1);
    m->pipeline = &pipe;
    m->color.green = 77;
    for (int i = 0; i < 21; ++i) assert(_rpMaterialListAppendMaterial(&original, m) == i);
    assert(original.space == 40 && m->refCount == 22);
    assert(!_rpMaterialListSetSize(&original, INT32_MAX) && original.space == 40);
    m->refCount = INT16_MAX - 1;
    assert(!_rpMaterialListCopy(&copy, &original) && m->refCount == INT16_MAX - 1 && !copy.materials);
    m->refCount = 22;
    assert(_rpMaterialListCopy(&copy, &original) && m->refCount == 43 && !copy.materials[21]);
    assert(!_rpMaterialListGetMaterial(&copy, -1) && !_rpMaterialListGetMaterial(&copy, 21));
    assert(_rpMaterialListDeinitialize(&copy) && m->refCount == 22);
    RwUInt32 size = _rpMaterialListStreamGetSize(&original);
    s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMWRITE, NULL);
    assert(s && _rpMaterialListStreamWrite(&original, s) && RwStreamClose(s, &mem));
    assert(size + rwCHUNKHEADERSIZE == mem.length);
    assert(_rpMaterialListDeinitialize(&original) && RpMaterialDestroy(m) && !objects);
    rights = 0;
    for (unsigned i = 0; i <= mem.length; ++i) {
        RwMemory prefix = {mem.start, i};
        s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &prefix);
        assert(s);
        RpMaterialList *read = RwStreamFindChunk(s, rwID_MATLIST, NULL, NULL) ?
                               _rpMaterialListStreamRead(s, &result) : NULL;
        if (i != mem.length) assert(!read && !result.materials && !objects && !rights);
        else {
            assert(read && rights == 1 && result.numMaterials == 21 && objects == 1);
            assert(result.materials[0]->color.green == 77 && result.materials[0]->refCount == 21);
            assert(_rpMaterialListDeinitialize(&result) && !objects);
        }
        assert(RwStreamClose(s, NULL));
    }
    RwFree(mem.start);
    /* Leave a light alive. The next start must observe its destructor. */
    assert(RpLightCreate(rpLIGHTPOINT) && objects == 1);
}

static RwBool attachStreamObjects(void)
{
    return RwEngineRegisterPlugin(sizeof(rwStreamGlobals), rwID_STREAMMODULE,
                                  _rwStreamModuleOpen, _rwStreamModuleClose) >= 0 &&
           RwEngineRegisterPlugin(sizeof(rpMaterialGlobals), rwID_MATERIALMODULE,
                                  _rpMaterialOpen, _rpMaterialClose) >= 0 &&
           RwEngineRegisterPlugin(sizeof(rpLightGlobals), rwID_LIGHTMODULE, _rpLightOpen, _rpLightClose) >= 0;
}

void streamModuleTests(void)
{
    for (int mode = 0; mode < 3; ++mode) {
        LibrwEngineHost host = {noFile, mode == 2, attachStreamObjects, gammaSet};
        LibrwBindEngine(&host);
        assert(RwEngineInit(NULL, mode == 1 ? rwENGINEINITNOFREELISTS : 0, 0));
        registerStreamObjects();
        RwEngineOpenParams params = {0};
        assert(RwEngineOpen(&params));
        if (mode != 2) {
            RpLightSetFreeListCreateParams(0, 1);
            assert(!RwEngineStart() && !RpMaterialCreate() && !RpLightCreate(rpLIGHTPOINT));
            RpLightSetFreeListCreateParams(32, 1);
        }
        for (int pass = 0; pass < 2; ++pass) {
            assert(RwEngineStart());
            streamObjects();
            assert(RwEngineStop() && !objects && !RpMaterialCreate() && !RpLightCreate(rpLIGHTPOINT));
        }
        assert(RwEngineClose() && RwEngineTerm());
    }
}

static void resampleTest(void)
{
    RwRGBA pixels[3] = {{255,0,0,0},{0,255,0,255},{0,0,255,0}};
    RwImage source = {.width = 3, .height = 1, .depth = 32, .stride = sizeof(pixels),
                      .cpPixels = (RwUInt8 *)pixels, .flags = rwIMAGEGAMMACORRECTED};
    RwImage *small = RwImageCreateResample(&source, 1, 1);
    assert(small && (small->flags & rwIMAGEGAMMACORRECTED));
    for (int c = 0; c < 4; ++c) assert(small->cpPixels[c] == 85);
    RwImage *wide = RwImageCreateResample(&source, 5, 1);
    assert(wide && RwImageMakeMask(wide) && wide->cpPixels[3] == 255);
    assert(wide->cpPixels[7] == 170 && wide->cpPixels[11] == 255 && wide->cpPixels[15] == 170);
    assert(!RwImageApplyMask(wide, small));
    RwImageDestroy(wide);
    RwImageDestroy(small);
    source.stride = 1;
    assert(!RwImageCreateResample(&source, 1, 1));
}

void imagesTest(void)
{
    RwFileFunctions fs = {.rwfopen = openBlob, .rwfclose = closeBlob, .rwfeof = eofBlob,
                          .rwfread = readBlob, .rwfwrite = writeBlob};
    LibrwStreamsHost streams = {&fs, create, destroy, alloc, resize, error};
    LibrwBindStreams(&streams);
    quantTest();
    resampleTest();
    const int depths[] = {4, 8, 32};
    for (int i = 0; i < 3; ++i) {
        RwImage *in = RwImageCreate(3, 2, depths[i]);
        assert(in && RwImageAllocatePixels(in));
        memset(in->cpPixels, 0, in->height * in->stride);
        if (in->palette) memset(in->palette, 0, (1u << in->depth) * sizeof(RwRGBA));
        if (in->palette) in->palette[5] = (RwRGBA){64, 128, 96, 255};
        in->cpPixels[0] = 5; in->cpPixels[in->stride+2] = 3;
        assert(RtBMPImageWrite(in, "memory"));
        RwImage *out = RtBMPImageRead("memory");
        assert(out && out->depth == in->depth && out->width == 3 && out->height == 2);
        assert(out->cpPixels[0] == 5 && out->cpPixels[out->stride+2] == 3);
        if (out->palette) assert(out->palette[5].green == 128);
        RwImageDestroy(out);
        --length;
        int previous = errors;
        assert(!RtBMPImageRead("memory") && errors == previous + 1);
        assert(RtPNGImageWrite(in, "memory") && length > 24 && blob[0] == 137 && blob[1] == 'P');
        assert(blob[19] == 3 && blob[23] == 2 && !live);
        RwImageDestroy(in);
    }
    LibrwBindStreams(NULL);
}

static RpHAnimHierarchy *newHierarchy(void) { return malloc(sizeof(RpHAnimHierarchy)); }
static void recycle(RpHAnimHierarchy *h) { free(h); }
static void hierarchyTest(void)
{
    LibrwAnimationHost anim = {.allocate = malloc, .release = free};
    LibrwHierarchyHost host = {newHierarchy, recycle, pixels, free, NULL};
    LibrwBindAnimation(&anim);
    LibrwBindHierarchies(&host);
    RwUInt32 flags[] = {0, rpHANIMPUSHPARENTMATRIX, rpHANIMPOPPARENTMATRIX, rpHANIMPOPPARENTMATRIX};
    RpHAnimHierarchy *h = RpHAnimHierarchyCreate(4, flags, NULL, rpHANIMHIERARCHYLOCALSPACEMATRICES,
                                                sizeof(RpHAnimInterpFrame));
    assert(h && !((uintptr_t)h->pMatrixArray & 15));
    h->currentAnim->keyFrameApplyCB = RpHAnimKeyFrameApply;
    for (int i = 0; i < 4; ++i) {
        RpHAnimInterpFrame *f = rtANIMGETINTERPFRAME(h->currentAnim, i);
        *f = (RpHAnimInterpFrame){0}; f->q.real = 1; f->t.x = 1;
    }
    assert(RpHAnimHierarchyUpdateMatrices(h));
    assert(h->pMatrixArray[2].pos.x == 3 && h->pMatrixArray[3].pos.x == 2);
    h->pNodeInfo[0].flags = rpHANIMPOPPARENTMATRIX;
    assert(!RpHAnimHierarchyUpdateMatrices(h));
    RpHAnimHierarchyDestroy(h);
    LibrwBindHierarchies(NULL);
    LibrwBindAnimation(NULL);
}
void resourcesTest(void);
void meshEntryTest(void);
void rxTest(void);
int main(void)
{
    resourcesTest();
    meshEntryTest();
    rxTest();
    engineTest();
    pipelinePlugins();
    readerWorld();
    rasterTests();
    hierarchyTest();
    mathTest();
    streamTest();
    immediateTest();
    return 0;
}
