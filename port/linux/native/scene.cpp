// Atomics, clumps, lights and the world.
#include "native.h"
extern "C" {
#include "../librw/device_abi.h"
#include "../librw/device_light_abi.h"
#include "../librw/resources_abi.h"
#include "RenderWare/src/pipe/p2/bapipe.h"
}
#include <cstring>

namespace {
// A list's own plugin has no bytes: PC's fields are part of the object's size. It is the first one, so the game's
// plugins are gone when it destroys them.
const rw::uint32 tailID = 0x1000E;

void *createGeometry(void *object, rw::int32, rw::int32)
{
    static_cast<RpGeometry *>(object)->repEntry = NULL;
    return object;
}
void *destroyGeometry(void *object, rw::int32, rw::int32)
{
    if (RwResEntry *entry = static_cast<RpGeometry *>(object)->repEntry) RwResourcesFreeResEntry(entry);
    return object;
}

RpAtomic *render(RpAtomic *a)
{
    RxPipeline *pipe = a->pipeline ? a->pipeline : RXPIPELINEGLOBAL(currentAtomicPipeline);
    return RxPipelineExecute(pipe, a, TRUE) ? a : NULL;
}
void *createAtomic(void *object, rw::int32, rw::int32)
{
    RpAtomic *a = static_cast<RpAtomic *>(object);
    a->renderCallBack = render;
    a->repEntry = NULL;
    memset(&a->interpolator, 0, sizeof(a->interpolator));
    a->interpolator.flags = rpINTERPOLATORDIRTYINSTANCE | rpINTERPOLATORDIRTYSPHERE;
    a->interpolator.time = a->interpolator.recipTime = 1;
    a->renderFrame = 0;
    rwLinkListInitialize(&a->llWorldSectorsInAtomic);
    return object;
}
void *destroyAtomic(void *object, rw::int32, rw::int32)
{
    if (RwResEntry *entry = static_cast<RpAtomic *>(object)->repEntry) RwResourcesFreeResEntry(entry);
    return object;
}
void *copyAtomic(void *object, void *source, rw::int32, rw::int32)
{
    RpAtomic *a = static_cast<RpAtomic *>(object);
    const RpAtomic *from = static_cast<const RpAtomic *>(source);
    a->boundingSphere = from->boundingSphere;
    a->interpolator = from->interpolator;
    return object;
}

RpClump *defaultClump(RpClump *c, void *) { return c; }
void *createClump(void *object, rw::int32, rw::int32)
{
    static_cast<RpClump *>(object)->callback = defaultClump;
    return object;
}
void *copyClump(void *object, void *source, rw::int32, rw::int32)
{
    static_cast<RpClump *>(object)->callback = static_cast<const RpClump *>(source)->callback;
    return object;
}

void *createLight(void *object, rw::int32, rw::int32)
{
    RpLight *l = static_cast<RpLight *>(object);
    rwLinkListInitialize(&l->WorldSectorsInLight);
    l->lightFrame = 0;
    return object;
}
void *createWorld(void *object, rw::int32, rw::int32)
{
    memset(&static_cast<RpWorld *>(object)->flags, 0, sizeof(RpWorld) - sizeof(rw::World));
    return object;
}

// RenderWare adds at the front of a list and librw at its end, and the game knows which atomic comes first.
template<class T> void reverse(T &list)
{
    RwLLLink *end = &list.link;
    for (RwLLLink *l = end->next, *next;; l = next) {
        next = l->next;
        l->next = l->prev;
        l->prev = next;
        if (l == end) break;
    }
}

void *openPipelines(void *instance, rw::int32, rw::int32) { return _rpWorldPipelineOpen() ? instance : NULL; }
void *closePipelines(void *instance, rw::int32, rw::int32)
{
    _rpWorldPipelineClose();
    return instance;
}
}

void native::registerScene()
{
    rw::Geometry::registerPlugin(0, tailID, createGeometry, destroyGeometry, NULL);
    rw::Atomic::registerPlugin(0, tailID, createAtomic, destroyAtomic, copyAtomic);
    rw::Clump::registerPlugin(0, tailID, createClump, NULL, copyClump);
    rw::Light::registerPlugin(0, tailID, createLight, NULL, NULL);
    rw::World::registerPlugin(0, tailID, createWorld, NULL, NULL);
}
NATIVE RwBool RpWorldPluginAttach(void)
{
    rw::registerMeshPlugin();
    rw::registerMaterialRightsPlugin();
    rw::registerAtomicRightsPlugin();
    return LibrwDeviceLightAttach() &&
           RwEngineRegisterPlugin(0, rwID_WORLDMODULE, openPipelines, closePipelines) >= 0;
}

NATIVE RpAtomic *AtomicDefaultRenderCallBack(RpAtomic *a) { return render(a); }
NATIVE RpAtomic *RpAtomicCreate(void) { return game(rw::Atomic::create()); }
NATIVE RpAtomic *RpAtomicClone(RpAtomic *a) { return game(lib(a)->clone()); }
NATIVE RwBool RpAtomicDestroy(RpAtomic *a)
{
    if (lib(a)->clump) lib(a)->clump->removeAtomic(lib(a));
    lib(a)->destroy();
    return TRUE;
}
NATIVE RpAtomic *RpAtomicSetFrame(RpAtomic *a, RwFrame *frame)
{
    lib(a)->setFrame(lib(frame));
    return a;
}
NATIVE RpAtomic *RpAtomicSetGeometry(RpAtomic *a, RpGeometry *g, RwUInt32 flags)
{
    lib(a)->setGeometry(lib(g), flags);
    return a;
}
NATIVE void _rpAtomicResyncInterpolatedSphere(RpAtomic *a)
{
    const RpInterpolator &i = a->interpolator;
    if (!a->geometry) return;
    const RwSphere &from = a->geometry->morphTarget[i.startMorphTarget].boundingSphere;
    const RwSphere &to = a->geometry->morphTarget[i.endMorphTarget].boundingSphere;
    const RwReal t = i.position * i.recipTime;
    *lib(&a->boundingSphere.center) = rw::lerp(*lib(&from.center), *lib(&to.center), t);
    a->boundingSphere.radius = from.radius + (to.radius - from.radius) * t;
    a->interpolator.flags &= ~rpINTERPOLATORDIRTYSPHERE;
    lib(a)->object.object.privateFlags |= rw::Atomic::WORLDBOUNDDIRTY;
}
NATIVE const RwSphere *RpAtomicGetWorldBoundingSphere(RpAtomic *a)
{
    if (!lib(a)->getFrame()) return NULL;
    if (a->interpolator.flags & rpINTERPOLATORDIRTYSPHERE) _rpAtomicResyncInterpolatedSphere(a);
    return game(lib(a)->getWorldBoundingSphere());
}
// Builds what is drawn of the geometry now, and drops the need for its arrays.
NATIVE RwBool RpAtomicInstance(RpAtomic *a)
{
    RpGeometry *g = a->geometry;
    if (g->numMorphTargets != 1) return FALSE;
    if (g->flags & rpGEOMETRYNATIVE) return TRUE;
    if (g->repEntry) RwResourcesFreeResEntry(g->repEntry);
    g->flags |= rpGEOMETRYNATIVEINSTANCE;
    RpAtomicRender(a);
    g->flags = (g->flags & ~rpGEOMETRYNATIVEINSTANCE) | rpGEOMETRYNATIVE;
    return TRUE;
}

NATIVE RpClump *RpClumpCreate(void) { return game(rw::Clump::create()); }
NATIVE RwBool RpClumpDestroy(RpClump *c)
{
    lib(c)->destroy();
    return TRUE;
}
NATIVE RpClump *RpClumpClone(RpClump *c)
{
    RpClump *copy = game(lib(c)->clone());
    if (copy) reverse(copy->atomicList);
    return copy;
}
NATIVE RpClump *RpClumpRender(RpClump *c)
{
    lib(c)->render();
    return c;
}
NATIVE RpClump *RpClumpAddAtomic(RpClump *c, RpAtomic *a)
{
    a->clump = c;
    lib(c)->atomics.add(&lib(a)->inClump);
    return c;
}
NATIVE RpClump *RpClumpRemoveAtomic(RpClump *c, RpAtomic *a)
{
    lib(c)->removeAtomic(lib(a));
    return c;
}
NATIVE RwInt32 RpClumpGetNumAtomics(RpClump *c) { return lib(c)->countAtomics(); }
NATIVE RpClump *RpClumpForAllAtomics(RpClump *c, RpAtomicCallBack visit, void *data)
{
    const RwLLLink *end = &c->atomicList.link;
    for (RwLLLink *l = end->next, *next; l != end; l = next) {
        next = l->next;
        if (!visit(rwLLLinkGetData(l, RpAtomic, inClumpLink), data)) break;
    }
    return c;
}
NATIVE RpClump *RpClumpStreamRead(RwStream *s)
{
    RpClump *c = game(rw::Clump::streamRead(lib(s)));
    if (c) reverse(c->atomicList);
    return c;
}
NATIVE RpClump *RpClumpStreamWrite(RpClump *c, RwStream *s) { return lib(c)->streamWrite(lib(s)) ? c : NULL; }

NATIVE RpLight *RpLightCreate(RwInt32 type) { return game(rw::Light::create(type)); }
NATIVE RwBool RpLightDestroy(RpLight *l)
{
    lib(l)->destroy();
    return TRUE;
}
NATIVE RpLight *RpLightSetRadius(RpLight *l, RwReal radius)
{
    l->radius = radius;
    if (lib(l)->getFrame()) lib(l)->getFrame()->updateObjects();
    return l;
}
NATIVE RpLight *RpLightSetColor(RpLight *l, const RwRGBAReal *c)
{
    lib(l)->setColor(c->red, c->green, c->blue);
    l->color.alpha = c->alpha;
    return l;
}

NATIVE RpWorld *RpWorldCreate(RwBBox *box)
{
    RpWorld *w = game(rw::World::create(lib(box)));
    if (w) w->boundingBox = *box;
    return w;
}
NATIVE RwBool RpWorldDestroy(RpWorld *w)
{
    if (rw::engine->currentWorld == lib(w)) rw::engine->currentWorld = NULL;
    lib(w)->destroy();
    return TRUE;
}
NATIVE RpWorld *RpWorldAddLight(RpWorld *w, RpLight *l)
{
    lib(w)->addLight(lib(l));
    lib(l)->inWorld.remove(); // To the front, as in a clump.
    (RpLightGetType(l) < rpLIGHTPOINT ? lib(w)->globalLights : lib(w)->localLights).add(&lib(l)->inWorld);
    return w;
}
NATIVE RpWorld *RpWorldRemoveLight(RpWorld *w, RpLight *l)
{
    lib(w)->removeLight(lib(l));
    return w;
}
NATIVE RpWorld *RpWorldAddCamera(RpWorld *w, RwCamera *c)
{
    if (lib(c)->world) lib(c)->world->removeCamera(lib(c));
    lib(w)->addCamera(lib(c));
    return w;
}
NATIVE RpWorld *RpWorldRemoveCamera(RpWorld *w, RwCamera *c)
{
    lib(w)->removeCamera(lib(c));
    return w;
}
