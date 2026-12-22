#include "graph_abi.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Use actual plugin-expanded payloads but no window, renderer or game pools. */
static RwLinkList dirty;
static int blocks, failAt, failures, rendered, invalidFrames, entries, live, attempts, rejectAt;
static const size_t sizes[LIBRW_KIND_COUNT] = {
    [LIBRW_FRAME] = sizeof(RwFrame), [LIBRW_CLUMP] = sizeof(RpClump),
    [LIBRW_ATOMIC] = sizeof(RpAtomic), [LIBRW_GEOMETRY] = sizeof(RpGeometry)
};
static void *allocate(RwUInt32 size)
{
    if (failAt && !--failAt) return NULL;
    void *p = malloc(size);
    assert(p);
    ++blocks;
    return memset(p, 0xcd, size);
}
static void release(void *p) { assert(p && blocks > 0); --blocks; free(p); }
static void *newObject(LibrwObjectKind kind) { return allocate(sizes[kind] + sizeof(int)); }
static void freeObject(LibrwObjectKind kind, void *p) { release(p); }
static RwFrame *newFrame(void) { return newObject(LIBRW_FRAME); }
static void freeFrame(RwFrame *f) { release(f); }
static RpWorld *world(const RpAtomic *a) { return NULL; }
static RpAtomic *render(RpAtomic *a) { ++rendered; return rendered == 1 ? NULL : a; }
static RpClump *visible(RpClump *c, void *data) { return c; }
static void notifyEntry(RwResEntry *e) { assert(e && entries > 0); --entries; }
static void missingFrame(void) { ++invalidFrames; }
static void oom(RwUInt32 size) { assert(size); ++failures; }
static void tooMany(void) { ++failures; }
static void *listBuffer;
static void *listAlloc(size_t size, RwUInt32 hint)
{
    assert(hint == (rwMEMHINTFLAG_RESIZABLE | rwMEMHINTDUR_EVENT | rwID_MATLIST));
    assert(size == 20 * sizeof(RpMaterial *));
    assert(!listBuffer);
    return listBuffer = allocate(size);
}
static void releaseBuffer(void *p)
{
    if (p && p == listBuffer) {
        listBuffer = NULL;
        release(p);
    } else free(p);
}
static void *init(void *p, RwInt32 off, RwInt32 size)
{
    assert(size == sizeof(int));
    *(int *)((char *)p + off) = 42;
    ++live;
    return p;
}
static void *reject(void *p, RwInt32 off, RwInt32 size) { return ++attempts == rejectAt ? NULL : p; }
static void *destroy(void *p, RwInt32 off, RwInt32 size)
{
    int *tag = (int *)((char *)p + off);
    assert(*tag == 42 && live > 0);
    *tag = 0;
    --live;
    return p;
}
static void *copy(void *dst, const void *src, RwInt32 off, RwInt32 size)
{
    assert(*(const int *)((const char *)src + off) == 42 && *(int *)((char *)dst + off) == 42);
    return dst;
}
static void rejectNext(int index) { attempts = 0; rejectAt = index; }

static int failMesh;
static RpBuildMesh *build(RwUInt32 count) { assert(count == 1); return allocate(sizeof(RpBuildMesh)); }
static RpBuildMesh *triangle(RpBuildMesh *b, RpMaterial *m, RwInt32 a, RwInt32 c, RwInt32 d,
                             RwUInt16 mi, RwUInt16 ti, RwUInt16 ri, RwUInt16 pi)
{
    assert(m && !a && c == 1 && d == 2 && !mi && !ti && !ri && !pi);
    return failMesh == 1 ? NULL : b;
}
static RwBool discard(RpBuildMesh *b) { release(b); return TRUE; }
static RwBool destroyMesh(RpMeshHeader *m) { release(m); return TRUE; }
static RpMeshHeader *optimise(RpBuildMesh *b, RwUInt32 flags)
{
    assert(!flags);
    if (failMesh == 2) return NULL;
    RpMeshHeader *m = allocate(sizeof(*m));
    if (m) discard(b);
    return m;
}
static void geometry(int stores)
{
    rejectNext(1);
    assert(!RpGeometryCreate(3, 1, 0) && !live && !blocks);
    rejectNext(0);
    assert(!RpGeometryCreate(65536, 1, 0) && failures == 1);
    assert(!RpGeometryCreate(1, INT_MAX, 0) && !RpGeometryCreate(1, 1, 9u << 16));
    RpGeometry *g = RpGeometryCreate(3, 1, rpGEOMETRYNORMALS | rpGEOMETRYPRELIT | (2u << 16));
    assert(g && g->refCount == 1 && g->preLitLum && g->texCoords[1] && !g->texCoords[2]);
    assert(g->flags & rpGEOMETRYTEXTURED2);
    assert(!RpGeometryTriangleGetMaterial(g, g->triangles));
    RpMaterial m = {.refCount = 1};
    failAt = 1;
    assert(!RpGeometryTriangleSetMaterial(g, g->triangles, &m) && m.refCount == 1);
    assert(RpGeometryTriangleSetMaterial(g, g->triangles, &m) && m.refCount == 2);
    assert(RpGeometryTriangleSetMaterial(g, g->triangles, &m) && m.refCount == 2);
    assert(RpGeometryTriangleGetMaterial(g, g->triangles) == &m);
    assert(_rpMaterialListAppendMaterial(&g->matList, &m) == 1);
    assert(_rpMaterialListFindMaterialIndex(&g->matList, &m) == 1);
    g->triangles[0] = (RpTriangle){.vertIndex = {0, 1, 2}, .matIndex = 0};
    int before = blocks;
    for (failMesh = 1; failMesh <= 2; ++failMesh)
        assert(!RpGeometryUnlock(g) && blocks == before && !g->mesh);
    failMesh = 0;
    assert(RpGeometryUnlock(g) && RpGeometryUnlock(g) && g->mesh && blocks == before + 1);
    assert(RpGeometryLock(g, rpGEOMETRYLOCKPOLYGONS) && !g->mesh && blocks == before);
    g->triangles[0].vertIndex[1] = 3;
    assert(!RpGeometryUnlock(g) && blocks == before);
    g->triangles[0].vertIndex[1] = 1;
    RwSphere sphere;
    for (int i = 0; i < 3; ++i) g->morphTarget->verts[i] = (RwV3d){i, 0, 0};
    assert(RpMorphTargetCalcBoundingSphere(g->morphTarget, &sphere));
    assert(sphere.center.x == 1 && sphere.radius == 1.001f);
    g->morphTarget->normals[1].y = 9;
    RpMorphTarget *old = g->morphTarget;
    if (!stores) {
        failAt = 1;
        assert(RpGeometryAddMorphTarget(g) < 0 && failures == 2);
    }
    assert(RpGeometryAddMorphTargets(g, INT_MAX) < 0 && old == g->morphTarget);
    assert(RpGeometryAddMorphTargets(g, 2) == 1);
    g->morphTarget[2].verts[2].x = 4;
    assert(RpGeometryRemoveMorphTarget(g, 1) && g->numMorphTargets == 2);
    assert(g->morphTarget[1].verts[2].x == 4 && g->morphTarget->normals[1].y == 9);
    assert(g->morphTarget[1].parentGeom == g);
    g->morphTarget[0].boundingSphere.radius = 3;
    g->morphTarget[1].boundingSphere.radius = 7;
    RpAtomic *a = RpAtomicCreate();
    assert(RpAtomicSetGeometry(a, g, 0) && g->refCount == 2);
    assert(RpAtomicSetGeometry(a, g, 0) && g->refCount == 2 && !RpAtomicInstance(a));
    a->interpolator.endMorphTarget = 1;
    a->interpolator.position = 0.25f;
    a->object.sync(&a->object);
    assert(a->boundingSphere.radius == 4 && !(a->interpolator.flags & rpINTERPOLATORDIRTYSPHERE));
    assert(RpGeometryRemoveMorphTarget(g, 1) && !RpGeometryRemoveMorphTarget(g, 0));
    assert(RpAtomicInstance(a) && RpAtomicInstance(a) && rendered == 1);
    assert(g->flags & rpGEOMETRYNATIVE);
    /* Unlinked entries are external allocations, also owned by the reader. */
    entries = 2;
    g->repEntry = calloc(1, sizeof(RwResEntry));
    a->repEntry = calloc(1, sizeof(RwResEntry));
    assert(g->repEntry && a->repEntry);
    g->repEntry->destroyNotify = a->repEntry->destroyNotify = notifyEntry;
    RpGeometryDestroy(g);
    RpAtomicDestroy(a);
    assert(m.refCount == 1 && !entries && !live && !blocks);
    RpGeometry *native = RpGeometryCreate(3, 1, rpGEOMETRYNATIVE | rpGEOMETRYPRELIT);
    assert(native && !native->preLitLum && !native->triangles && !native->morphTarget->verts);
    RpGeometryDestroy(native);
}

static RwFrame *detachChild(RwFrame *f, void *data) { return RwFrameRemoveChild(f); }
static void frames(void)
{
    struct { RwFrame frame; int tag; } storage;
    RwFrame *parent = &storage.frame, *a = RwFrameCreate(), *b = RwFrameCreate();
    assert(RwFrameInit(parent) && (parent->object.privateFlags & rwFRAMEPRIVATESTATIC));
    RwFrameAddChild(parent, a);
    RwFrameAddChild(a, b);
    RwFrameUpdateObjects(b);
    assert(!RwFrameAddChild(b, parent) && !RwFrameAddChild(b, b));
    assert(b->root == parent && dirty.link.next == dirty.link.prev);
    RwV3d x = {2, 0, 0}, y = {0, 3, 0};
    RwFrameTranslate(parent, &x, rwCOMBINEREPLACE);
    RwFrameTranslate(a, &y, rwCOMBINEREPLACE);
    assert(RwFrameGetLTM(b) == &b->ltm && b->ltm.pos.x == 2 && b->ltm.pos.y == 3);
    assert(RwFrameDirty(parent) && _rwFrameSyncDirty() && rwLinkListEmpty(&dirty));
    RwFrameSetIdentity(a);
    assert(_rwFrameSyncDirty() && b->ltm.pos.x == 2 && b->ltm.pos.y == 0);
    RwFrameAddChild(parent, b);
    assert(parent->child == b && b->next == a && !a->child);
    RwFrameForAllChildren(parent, detachChild, NULL);
    assert(!parent->child && b->root == b && a->root == a);
    RwFrameDeInit(parent);
    RwFrameAddChild(a, b);
    RwFrameDestroy(a);
    assert(!RwFrameGetParent(b) && b->root == b);
    RwObjectHasFrame light = {0}, camera = {0};
    _rwObjectHasFrameSetFrame(&light, b);
    _rwObjectHasFrameSetFrame(&camera, b);
    RwFrameDestroy(b);
    assert(!rwObjectGetParent(&light) && !rwObjectGetParent(&camera));
    _rwObjectHasFrameReleaseFrame(&light);
    _rwObjectHasFrameReleaseFrame(&camera);
    a = RwFrameCreate();
    b = RwFrameCreate();
    RwFrameAddChild(a, b);
    _rwObjectHasFrameSetFrame(&light, b);
    RwFrameDestroyHierarchy(b);
    assert(!a->child && !rwObjectGetParent(&light));
    _rwObjectHasFrameReleaseFrame(&light);
    RwFrameDestroy(a);
    assert(!live && !blocks && rwLinkListEmpty(&dirty));
}

static void clumps(int stores)
{
    RpClump *c = RpClumpCreate();
    RwFrame *root = RwFrameCreate(), *child = RwFrameCreate();
    RpClumpSetFrame(c, root);
    RwFrameAddChild(root, child);
    RpGeometry *g = RpGeometryCreate(3, 1, 0);
    RpAtomic *a = RpAtomicCreate(), *b = RpAtomicCreate();
    RpAtomicSetGeometry(a, g, 0);
    RpAtomicSetGeometry(b, g, 0);
    RpGeometryDestroy(g);
    RpAtomicSetFrame(a, root);
    RpAtomicSetFrame(b, child);
    RpClumpAddAtomic(c, a);
    RpClumpAddAtomic(c, b);
    rendered = 0;
    assert(!RpClumpRender(c) && rendered == 2);
    RpAtomicSetFlags(a, 0);
    assert(RpClumpRender(c) == c && rendered == 3);
    int before = live, allocated = blocks;
    /* Clump, child, root, first atomic, second atomic. Fail each prefix. */
    for (int i = 1; i <= 5; ++i) {
        rejectNext(i);
        assert(!RpClumpClone(c));
        assert(live == before && blocks == allocated && g->refCount == 2);
        assert(root->root == root && child->root == root && dirty.link.next == dirty.link.prev);
        if (!stores) {
            rejectNext(0);
            failAt = i;
            assert(!RpClumpClone(c) && !failAt && blocks == allocated && live == before);
            assert(root->root == root && child->root == root && g->refCount == 2);
        }
    }
    rejectNext(0);
    RpAtomicSetFrame(a, NULL);
    assert(!RpClumpClone(c) && invalidFrames == 1 && live == before && g->refCount == 2);
    RpAtomicSetFrame(a, root);
    RpClump *clone = RpClumpClone(c);
    assert(clone && RpClumpGetNumAtomics(clone) == 2 && g->refCount == 4);
    assert(root->root == root && child->root == root && RpClumpGetFrame(clone) != root);
    RpClumpDestroy(c);
    assert(g->refCount == 2 && RpClumpRender(clone) == clone);
    RpAtomic *extra = RpAtomicCreate();
    RpClumpAddAtomic(clone, extra);
    RpAtomicDestroy(extra);
    assert(RpClumpGetNumAtomics(clone) == 2);
    RpClumpDestroy(clone);
    assert(!live && !blocks && rwLinkListEmpty(&dirty));
}

static void exercise(int stores)
{
    RwPluginRegEntry a[LIBRW_KIND_COUNT] = {0}, b[LIBRW_KIND_COUNT] = {0};
    RwPluginRegistry reg[LIBRW_KIND_COUNT] = {0};
    LibrwObjectStore *store[LIBRW_KIND_COUNT] = {0};
    rwLinkListInitialize(&dirty);
    failures = invalidFrames = rendered = 0;
    for (int i = 0; i < LIBRW_KIND_COUNT; ++i) {
        if (!sizes[i] && i != LIBRW_MORPH) continue;
        a[i] = (RwPluginRegEntry){.offset = sizes[i], .size = sizeof(int), .constructCB = init,
                                   .destructCB = destroy, .copyCB = copy, .nextRegEntry = &b[i]};
        b[i] = (RwPluginRegEntry){.constructCB = reject, .prevRegEntry = &a[i]};
        reg[i] = (RwPluginRegistry){.sizeOfStruct = sizes[i] + sizeof(int), .firstRegEntry = &a[i], .lastRegEntry = &b[i]};
        if (stores) {
            store[i] = LibrwObjectsOpen(i, i == LIBRW_MORPH ? sizeof(RpMorphTarget) : reg[i].sizeOfStruct);
            assert(store[i]);
        }
    }
    LibrwFrameHost fh = {&reg[LIBRW_FRAME], store[LIBRW_FRAME], newFrame, freeFrame, &dirty};
    LibrwGraphHost gh = {&reg[LIBRW_ATOMIC], &reg[LIBRW_CLUMP], store[LIBRW_ATOMIC], store[LIBRW_CLUMP],
                         newObject, freeObject, render, visible, world, NULL, missingFrame, 0};
    LibrwGeometryHost mh = {&reg[LIBRW_GEOMETRY], store[LIBRW_GEOMETRY], store[LIBRW_MORPH], allocate,
                            release, destroyMesh, tooMany, oom,
                            build, triangle, discard, optimise};
    LibrwBindFrames(&fh);
    LibrwBindGeometry(&mh);
    LibrwBindGraph(&gh);
    geometry(stores);
    frames();
    clumps(stores);
    LibrwBindGraph(NULL);
    LibrwBindGeometry(NULL);
    LibrwBindFrames(NULL);
    for (int i = 0; i < LIBRW_KIND_COUNT; ++i) if (store[i]) LibrwObjectsClose(store[i], NULL);
    assert(!RpClumpCreate() && !RpAtomicCreate() && !RwFrameCreate() && !RpGeometryCreate(1, 1, 0));
}

int main(void)
{
    RwGlobals globals = {0};
    globals.memoryFuncs.rwmalloc = listAlloc;
    globals.memoryFuncs.rwfree = releaseBuffer;
    RwEngineInstance = &globals;
    exercise(0);
    exercise(1);
    RwEngineInstance = NULL;
    puts("Graph ABI: clone rollback, frame links, sharing, morph relocation and teardown passed");
    return 0;
}
