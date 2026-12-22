#include "graph_abi.h"
#include "camera_abi.h"
#include "math_abi.h"
#include "registry.h"
#include <stddef.h>

static LibrwGraphHost graph;
void LibrwBindGraph(const LibrwGraphHost *host)
{
    graph = host ? *host : (LibrwGraphHost){0};
}

static void *create(LibrwObjectKind kind, LibrwObjectStore *store)
{
    if (!graph.atomics) return NULL;
    return store ? LibrwObjectNew(store) : graph.allocate(kind);
}

static void release(LibrwObjectKind kind, LibrwObjectStore *store, void *object)
{
    if (store) LibrwObjectFree(store, object);
    else graph.release(kind, object);
}

GRAPH_ABI void _rpAtomicResyncInterpolatedSphere(RpAtomic *atomic)
{
    RpGeometry *g = atomic->geometry;
    if (!g || !g->numMorphTargets) return;
    RpInterpolator *i = &atomic->interpolator;
    RwInt32 a = i->startMorphTarget, b = i->endMorphTarget;
    if (a < 0 || b < 0 || a >= g->numMorphTargets || b >= g->numMorphTargets) a = b = 0;
    RwSphere *sphere = &atomic->boundingSphere;
    *sphere = g->morphTarget[a].boundingSphere;
    if (a != b) {
        const RwSphere *end = &g->morphTarget[b].boundingSphere;
        RwReal t = i->position * i->recipTime;
        sphere->radius += (end->radius - sphere->radius) * t;
        sphere->center.x += (end->center.x - sphere->center.x) * t;
        sphere->center.y += (end->center.y - sphere->center.y) * t;
        sphere->center.z += (end->center.z - sphere->center.z) * t;
    }
    i->flags &= ~rpINTERPOLATORDIRTYSPHERE;
    rwObjectSetPrivateFlags(atomic, rwObjectGetPrivateFlags(atomic) | rpATOMICPRIVATEWORLDBOUNDDIRTY);
}

static RwObjectHasFrame *syncAtomic(RwObjectHasFrame *object)
{
    RpAtomic *a = (RpAtomic *)object;
    if (a->interpolator.flags & rpINTERPOLATORDIRTYSPHERE) _rpAtomicResyncInterpolatedSphere(a);
    rwObjectSetPrivateFlags(a, rwObjectGetPrivateFlags(a) | rpATOMICPRIVATEWORLDBOUNDDIRTY);
    return object;
}

GRAPH_ABI RpAtomic *RpAtomicSetFrame(RpAtomic *a, RwFrame *frame)
{
    _rwObjectHasFrameSetFrame(a, frame);
    rwObjectSetPrivateFlags(a, rwObjectGetPrivateFlags(a) | rpATOMICPRIVATEWORLDBOUNDDIRTY);
    return a;
}

GRAPH_ABI RpAtomic *RpAtomicSetGeometry(RpAtomic *a, RpGeometry *geometry, RwUInt32 flags)
{
    if (a->geometry == geometry) return a;
    if (geometry) _rpGeometryAddRef(geometry);
    if (a->geometry) RpGeometryDestroy(a->geometry);
    a->geometry = geometry;
    if (!(flags & rpATOMICSAMEBOUNDINGSPHERE)) {
        if (geometry) a->boundingSphere = geometry->morphTarget[0].boundingSphere;
        RwFrame *frame = RpAtomicGetFrame(a);
        if (frame && graph.world(a)) RwFrameUpdateObjects(frame);
    }
    return a;
}

static void releaseAtomic(RpAtomic *a, RwBool constructed)
{
    if (constructed) LibrwRegistryDestroy(graph.atomics, a);
    /* Plugins can still inspect their owner during destruction. */
    if (a->clump) RpClumpRemoveAtomic(a->clump, a);
    if (a->repEntry) RwResourcesFreeResEntry(a->repEntry);
    /* A failed plugin chain has no usable world extension. */
    RpAtomicSetGeometry(a, NULL, constructed ? 0 : rpATOMICSAMEBOUNDINGSPHERE);
    _rwObjectHasFrameReleaseFrame(a);
    release(LIBRW_ATOMIC, graph.atomicStore, a);
}

GRAPH_ABI RpAtomic *RpAtomicCreate(void)
{
    RpAtomic *a = create(LIBRW_ATOMIC, graph.atomicStore);
    if (!a) return NULL;
    *a = (RpAtomic){.renderCallBack = graph.render,
                    .interpolator = {.flags = rpINTERPOLATORDIRTYINSTANCE | rpINTERPOLATORDIRTYSPHERE,
                                     .time = 1, .recipTime = 1}};
    rwObjectHasFrameInitialize(a, rpATOMIC, 0, syncAtomic);
    RpAtomicSetFlags(a, rpATOMICCOLLISIONTEST | rpATOMICRENDER);
    rwObjectSetPrivateFlags(a, rpATOMICPRIVATEWORLDBOUNDDIRTY);
    rwLinkListInitialize(&a->llWorldSectorsInAtomic);
    if (!LibrwRegistryInit(graph.atomics, a)) {
        releaseAtomic(a, FALSE);
        return NULL;
    }
    return a;
}

GRAPH_ABI RwBool RpAtomicDestroy(RpAtomic *a)
{
    releaseAtomic(a, TRUE);
    return TRUE;
}

GRAPH_ABI RpAtomic *RpAtomicClone(RpAtomic *src)
{
    RpAtomic *dst = RpAtomicCreate();
    if (!dst) return NULL;
    rwObjectCopy(dst, src);
    rwObjectSetPrivateFlags(dst, rwObjectGetPrivateFlags(dst) | rpATOMICPRIVATEWORLDBOUNDDIRTY);
    RpAtomicSetGeometry(dst, src->geometry, 0);
    dst->boundingSphere = src->boundingSphere;
    dst->renderCallBack = src->renderCallBack;
    dst->pipeline = src->pipeline;
    dst->interpolator = src->interpolator;
    LibrwRegistryCopy(graph.atomics, dst, src);
    return dst;
}

GRAPH_ABI RwBool RpAtomicInstance(RpAtomic *a)
{
    RpGeometry *g = a->geometry;
    if (!g || g->numMorphTargets != 1) return FALSE;
    if (!(g->flags & rpGEOMETRYNATIVE)) {
        if (g->repEntry) RwResourcesFreeResEntry(g->repEntry);
        g->flags |= rpGEOMETRYNATIVEINSTANCE;
        RpAtomicRender(a);
        g->flags = (g->flags & ~rpGEOMETRYNATIVEINSTANCE) | rpGEOMETRYNATIVE;
    }
    return TRUE;
}

static void releaseClump(RpClump *c, RwBool constructed)
{
    if (constructed) LibrwRegistryDestroy(graph.clumps, c);
    while (!rwLinkListEmpty(&c->atomicList)) {
        RpAtomic *a = rwLLLinkGetData(c->atomicList.link.next, RpAtomic, inClumpLink);
        RpAtomicDestroy(a);
    }
    if (!rwLinkListEmpty(&c->lightList)) graph.destroyAttachments(c);
    if (!rwLinkListEmpty(&c->cameraList)) LibrwDestroyClumpCameras(c);
    if (RpClumpGetFrame(c)) RwFrameDestroyHierarchy(RpClumpGetFrame(c));
    release(LIBRW_CLUMP, graph.clumpStore, c);
}

GRAPH_ABI RpClump *RpClumpCreate(void)
{
    RpClump *c = create(LIBRW_CLUMP, graph.clumpStore);
    if (!c) return NULL;
    *c = (RpClump){.callback = graph.clumpCallback};
    rwObjectInitialize(c, rpCLUMP, 0);
    rwLinkListInitialize(&c->atomicList);
    rwLinkListInitialize(&c->lightList);
    rwLinkListInitialize(&c->cameraList);
    if (!LibrwRegistryInit(graph.clumps, c)) {
        releaseClump(c, FALSE);
        return NULL;
    }
    return c;
}

GRAPH_ABI RwBool RpClumpDestroy(RpClump *c)
{
    releaseClump(c, TRUE);
    return TRUE;
}

GRAPH_ABI RpClump *RpClumpClone(RpClump *src)
{
    RwFrame *root = RpClumpGetFrame(src);
    if (!root) return NULL;
    RpClump *dst = RpClumpCreate();
    if (!dst) return NULL;
    RwFrame *copy = _rwFrameCloneAndLinkClones(root);
    if (!copy) {
        RpClumpDestroy(dst);
        return NULL;
    }
    RpClumpSetFrame(dst, copy);
    RwLLLink *end = &src->atomicList.link;
    RwBool complete = TRUE;
    for (RwLLLink *link = end->next; link != end;) {
        RpAtomic *a = rwLLLinkGetData(link, RpAtomic, inClumpLink);
        link = link->next;
        RwFrame *frame = RpAtomicGetFrame(a);
        if (!frame || !frame->root || frame->root->root != copy) {
            graph.missingFrame();
            complete = FALSE;
            break;
        }
        RpAtomic *clone = RpAtomicClone(a);
        if (!clone) {
            complete = FALSE;
            break;
        }
        RpAtomicSetFrame(clone, frame->root);
        RpClumpAddAtomic(dst, clone);
    }
    _rwFramePurgeClone(root);
    if (!complete) {
        RpClumpDestroy(dst);
        return NULL;
    }
    dst->callback = src->callback;
    LibrwRegistryCopy(graph.clumps, dst, src);
    return dst;
}

GRAPH_ABI RpClump *RpClumpRender(RpClump *c)
{
    RpClump *result = c;
    RwLLLink *end = &c->atomicList.link;
    for (RwLLLink *link = end->next; link != end;) {
        RpAtomic *a = rwLLLinkGetData(link, RpAtomic, inClumpLink);
        link = link->next;
        if (RpAtomicGetFlags(a) & rpATOMICRENDER) {
            RwFrameGetLTM(RpAtomicGetFrame(a));
            if (!RpAtomicRender(a)) result = NULL;
        }
    }
    return result;
}

GRAPH_ABI const RwSphere *RpAtomicGetWorldBoundingSphere(RpAtomic *atomic)
{
    RwMatrix *matrix;
    RwFrame *frame;

    if (!atomic || !(frame = RpAtomicGetFrame(atomic))) return NULL;

    if (atomic->interpolator.flags & rpINTERPOLATORDIRTYSPHERE)
    {
        _rpAtomicResyncInterpolatedSphere(atomic);
    }

    if (RwFrameDirty(frame) || (rwObjectGetPrivateFlags(atomic) & rpATOMICPRIVATEWORLDBOUNDDIRTY))
    {
        RwReal atomicXScale2;
        RwReal atomicYScale2;
        RwReal atomicZScale2;
        RwReal atomicScale;
        RwReal atomicScale2;
        RwV3d *right, *up, *at;

        matrix = RwFrameGetLTM(frame);
        RwV3dTransformPoint(&atomic->worldBoundingSphere.center, &atomic->boundingSphere.center, matrix);

        if (rwMatrixTestFlags(matrix, rwMATRIXTYPEORTHONORMAL) != rwMATRIXTYPEORTHONORMAL)
        {
            right = &matrix->right;
            up = &matrix->up;
            at = &matrix->at;

            atomicXScale2 = RwV3dDotProduct(right, right);
            atomicYScale2 = RwV3dDotProduct(up, up);
            atomicZScale2 = RwV3dDotProduct(at, at);

            atomicScale2 = RwRealMax3(atomicXScale2, atomicYScale2, atomicZScale2);
            atomicScale = ReaderRoot(atomicScale2);

            atomic->worldBoundingSphere.radius = atomicScale * atomic->boundingSphere.radius;
        }
        else
        {
            atomic->worldBoundingSphere.radius = atomic->boundingSphere.radius;
        }

        rwObjectSetPrivateFlags(atomic, rwObjectGetPrivateFlags(atomic) & ~rpATOMICPRIVATEWORLDBOUNDDIRTY);
    }

    return &atomic->worldBoundingSphere;
}

/* PC clump light plugin payload, shared with baclump.c. */
typedef struct RpClumpLightExt {
    RpClump *clump;
    RwLLLink inClumpLink;
} RpClumpLightExt;

GRAPH_ABI RpClump *RpClumpAddLight(RpClump *clump, RpLight *light)
{
    if (!clump || !light || graph.lightExtOffset < (RwInt32)sizeof(RpLight)) return NULL;
    RpClumpLightExt *lightExt = (RpClumpLightExt *)((RwUInt8 *)light + graph.lightExtOffset);

    rwLinkListAddLLLink(&clump->lightList, &lightExt->inClumpLink);
    lightExt->clump = clump;

    return clump;
}
