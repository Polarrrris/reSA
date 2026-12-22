#include "object_abi.h"
#include "engine_abi.h"
#include "device_abi.h"
#include "RenderWare/world/bamateri.h"
#include "textures_abi.h"
#include "materials_abi.h"
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Payload {
    RpMaterial base;
    int tag;
} Payload;
static RwTexture first, second;
static int live, rejected, destructors, copies, failAllocation;

static void *allocate(size_t size, RwUInt32 hint)
{
    if (failAllocation) return NULL;
    return malloc(size);
}
static RwBool attach(void)
{
    return RwEngineRegisterPlugin(sizeof(rpMaterialGlobals), rwID_MATERIALMODULE,
                                  _rpMaterialOpen, _rpMaterialClose) >= 0;
}
static RwBool systemRequest(RwInt32 op, void *out, void *in, RwInt32 n)
{
    if (op == rwDEVICESYSTEMREGISTER) *(RwDevice *)out = *_rwDeviceGetHandle();
    return TRUE;
}
static void *noFile(const char *name, const char *mode) { return NULL; }
static RwBool gammaSet(RwReal gamma) { return TRUE; }
static PortTarget *target(RwInt32 w, RwInt32 h, PortTexture **tex) { abort(); }
static void dropTarget(PortTarget *rt) { abort(); }
static void dropTexture(PortTexture *t) { abort(); }
static PortTexture *upload(PortTexture *t, RwInt32 w, RwInt32 h, RwBool m, RwUInt8 l, const RwRGBA *p) { abort(); }
static RwBool row(RwInt32 y, RwInt32 w, RwUInt8 *p) { abort(); }
static void viewport(RwInt32 w, RwInt32 h) { abort(); }
static void *construct(void *object, RwInt32 offset, RwInt32 size)
{
    Payload *p = object;
    assert(offset == offsetof(Payload, tag) && size == sizeof(p->tag));
    assert(p->base.refCount == 1 && !p->base.texture && !p->base.pipeline);
    assert(p->base.color.red == 255 && p->base.color.alpha == 255);
    p->tag = 1;
    ++live;
    return object;
}
static void *check(void *object, RwInt32 offset, RwInt32 size)
{
    if (!rejected) return object;
    RpMaterialSetTexture(object, &second);
    return NULL;
}
static void *destroy(void *object, RwInt32 offset, RwInt32 size)
{
    RpMaterial *m = object;
    assert(m->refCount == 1 && m->texture && m->texture->refCount > 0);
    ++destructors;
    --live;
    return object;
}
static void *copy(void *dst, const void *src, RwInt32 offset, RwInt32 size)
{
    Payload *to = dst;
    const Payload *from = src;
    assert(to->tag == 1 && to->base.texture == from->base.texture && to->base.color.red == 7);
    to->tag = from->tag;
    ++copies;
    return dst;
}
static void materials(int mode)
{
    LibrwEngineHost host = {noFile, mode == 2, attach, gammaSet};
    LibrwBindEngine(&host);
    assert(RwEngineInit(NULL, mode == 1 ? rwENGINEINITNOFREELISTS : 0, 0));
    assert(RpMaterialRegisterPlugin(sizeof(int), 777, construct, destroy, copy) == offsetof(Payload, tag));
    assert(RpMaterialRegisterPlugin(0, 778, check, NULL, NULL) >= 0);
    assert(RpMaterialGetPluginOffset(777) == offsetof(Payload, tag));
    RwEngineOpenParams params = {0};
    assert(RwEngineOpen(&params));
    if (mode != 2) {
        RpMaterialSetFreeListCreateParams(0, 1);
        assert(!RwEngineStart() && !RpMaterialCreate());
        RpMaterialSetFreeListCreateParams(256, 1);
    }
    assert(RwEngineStart());
    RWSRCGLOBAL(memoryFuncs).rwmalloc = allocate;
    RwSurfaceProperties surface = {1, 1, 1};
    copies = destructors = 0;
    failAllocation = 1;
    if (mode == 1) assert(!RpMaterialCreate());
    failAllocation = 0;
    surface.ambient = 0.5f;
    _rpMaterialSetDefaultSurfaceProperties(&surface);
    surface.ambient = 1; /* The reader owns a copy, not a borrowed pointer. */
    RpMaterial *m = RpMaterialCreate();
    assert(m && m->surfaceProps.ambient == 0.5f);
    m->color.red = 7;
    ((Payload *)m)->tag = 42;
    assert(RpMaterialSetTexture(m, &first) == m && first.refCount == 2);
    RpMaterialSetTexture(m, &first);
    assert(first.refCount == 2);
    rejected = 1;
    assert(!RpMaterialClone(m) && live == 1 && destructors == 1 && !copies);
    assert(second.refCount == 1 && first.refCount == 2);
    rejected = 0;
    _rpMaterialSetDefaultSurfaceProperties(NULL);
    RpMaterial *other = RpMaterialClone(m);
    assert(other && other->surfaceProps.ambient == 0.5f && ((Payload *)other)->tag == 42);
    assert(copies == 1 && first.refCount == 3 && live == 2);
    RpMaterialSetTexture(m, &second);
    ++m->refCount;
    assert(RpMaterialDestroy(m) && m->refCount == 1 && live == 2 && second.refCount == 2);
    assert(RpMaterialDestroy(other) && first.refCount == 1 && second.refCount == 2);
    assert(RpMaterialDestroy(m) && second.refCount == 1 && !live && destructors == 3);
    assert(RwEngineStop() && !RpMaterialCreate());
    assert(RwEngineClose() && RwEngineTerm() && RpMaterialGetPluginOffset(777) == -1);
}
static RpAtomic *stop(RpAtomic *a, void *context)
{
    assert(a == context);
    return NULL;
}
static RpAtomic *detach(RpAtomic *a, void *context)
{
    RpClump *clump = context;
    assert(a->clump == clump && RpClumpRemoveAtomic(clump, a) == clump && !a->clump);
    /* A detached link is no longer available for advancing the iterator. */
    rwLLLinkInitialize(&a->inClumpLink);
    return a;
}
int main(void)
{
    /* Stack fixtures retain their original reference. Final release is
     * covered by the engine test with real texture storage. */
    first.refCount = second.refCount = 1;
    LibrwDevice plan = {.driver = {.fpSystem = systemRequest},
                        .raster = {16, target, dropTarget, dropTexture, upload, row, viewport}};
    assert(LibrwBindDevice(&plan));
    assert(!LibrwBindGameEngine(NULL, FALSE, NULL));
    assert(LibrwBindGameEngine(noFile, FALSE, NULL) && RwEngineInit(NULL, 0, 0));
    assert(!LibrwBindGameEngine(noFile, TRUE, NULL));
    const RwUInt32 modules[] = {rwID_ERRORMODULE, rwID_VECTORMODULE, rwID_COLORMODULE,
        rwID_MATRIXMODULE, rwID_FRAMEMODULE, rwID_STREAMMODULE, rwID_CAMERAMODULE,
        rwID_IMAGEMODULE, rwID_RASTERMODULE, rwID_TEXTUREMODULE, rwID_PIPEMODULE,
        rwID_CHUNKGROUPMODULE, rwID_IMMEDIATEMODULE, rwID_RESOURCESMODULE};
    RwInt32 last = sizeof(RwGlobals);
    for (size_t i = 0; i < sizeof(modules) / sizeof(*modules); ++i) {
        RwInt32 offset = RwEngineGetPluginOffset(modules[i]);
        assert(offset >= last);
        last = offset;
    }
    assert(RwEngineTerm());
    for (int mode = 0; mode < 3; ++mode) materials(mode);
    assert(LibrwBindDevice(NULL));
    LibrwBindEngine(NULL);
    RpClump c = {0};
    RpAtomic atoms[3] = {0};
    rwLinkListInitialize(&c.atomicList);
    assert(!RpClumpGetNumAtomics(&c));
    for (int i = 0; i < 3; ++i) assert(RpClumpAddAtomic(&c, &atoms[i]) == &c);
    assert(RpClumpForAllAtomics(&c, stop, &atoms[2]) == &c && RpClumpGetNumAtomics(&c) == 3);
    assert(RpClumpForAllAtomics(&c, detach, &c) == &c && !RpClumpGetNumAtomics(&c));
    assert(c.atomicList.link.prev == &c.atomicList.link);
    puts("Material ABI, constructor rollback, texture ownership and mutable clump traversal passed");
    return 0;
}
