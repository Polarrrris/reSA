/* The reader owns the world registries, including the PC-layout tie and
 * visibility walks. Bind extensions in stream order, failing at the first
 * registration error. No renderer registry is needed for these objects. */
#include "registry.h"
#include <rwcore.h>
#include <rpworld.h>

#include "baworobj.h"
#include "lights_abi.h"
#include "camera_abi.h"

#include <rpdbgerr.h>

#include "baclump.h"

#include "../src/bacamera.h"

#include "babinwor.h"
#include "pipe/p2/bapipew.h"

#include "bamateri.h"
#pragma GCC visibility push(default)
#define RWWORLDOBJGLOBAL(var) (RWPLUGINOFFSET(rpWorldObjGlobals, RwEngineInstance, worldObjModule.globalsOffset)->var)
#define WORLDCAMERAEXTFROMCAMERA(camera) ((RpWorldCameraExt *)(((RwUInt8 *)(camera)) + cameraExtOffset))
#define WORLDATOMICEXTFROMATOMIC(atomic) ((RpWorldAtomicExt *)(((RwUInt8 *)(atomic)) + atomicExtOffset))
#define WORLDCLUMPEXTFROMCLUMP(clump) ((RpWorldClumpExt *)(((RwUInt8 *)(clump)) + clumpExtOffset))
#define WORLDLIGHTEXTFROMLIGHT(light) ((RpWorldLightExt *)(((RwUInt8 *)(light)) + lightExtOffset))
#define WORLDCAMERAEXTFROMCONSTCAMERA(camera) \
    ((const RpWorldCameraExt *)(((const RwUInt8 *)(camera)) + cameraExtOffset))
#define WORLDATOMICEXTFROMCONSTATOMIC(atomic) \
    ((const RpWorldAtomicExt *)(((const RwUInt8 *)(atomic)) + atomicExtOffset))
#define WORLDCLUMPEXTFROMCONSTCLUMP(clump) ((const RpWorldClumpExt *)(((const RwUInt8 *)(clump)) + clumpExtOffset))
#define WORLDLIGHTEXTFROMCONSTLIGHT(light) ((const RpWorldLightExt *)(((const RwUInt8 *)(light)) + lightExtOffset))

typedef struct RpWorldAtomicExt RpWorldAtomicExt;

struct RpWorldAtomicExt
{
    RpWorld *world;
    RwObjectHasFrameSyncFunction oldSync;
};

typedef struct RpWorldClumpExt RpWorldClumpExt;

struct RpWorldClumpExt
{
    RpWorld *world;
    RwInt32 unk4;
};

typedef struct RpWorldLightExt RpWorldLightExt;

struct RpWorldLightExt
{
    RpWorld *world;
    RwObjectHasFrameSyncFunction oldSync;
};

typedef struct rpWorldObjGlobals rpWorldObjGlobals;

struct rpWorldObjGlobals
{
    RwFreeList *tieFreeList;
    RwFreeList *lightTieFreeList;
    RwInt32 unk8;
};

static RwModuleInfo worldObjModule;

RwInt32 atomicExtOffset = 0;
RwInt32 clumpExtOffset = 0;
RwInt32 lightExtOffset = 0;

static RwInt32 _rpTieFreeListBlockSize = 256;
static RwInt32 _rpTieFreeListPreallocBlocks = 1;
static RwFreeList _rpTieFreeList;

void RpTieSetFreeListCreateParams(RwInt32 blockSize, RwInt32 numBlocksToPrealloc)
{
    _rpTieFreeListBlockSize = blockSize;
    _rpTieFreeListPreallocBlocks = numBlocksToPrealloc;
}

static RwInt32 _rpLightTieFreeListBlockSize = 32;
static RwInt32 _rpLightTieFreeListPreallocBlocks = 1;
static RwFreeList _rpLightTieFreeList;

void RpLightTieSetFreeListCreateParams(RwInt32 blockSize, RwInt32 numBlocksToPrealloc)
{
    _rpLightTieFreeListBlockSize = blockSize;
    _rpLightTieFreeListPreallocBlocks = numBlocksToPrealloc;
}

RwBool _rpLightTieDestroy(RpLightTie *tie)
{
    rwLinkListRemoveLLLink(&tie->WorldSectorInLight);
    rwLinkListRemoveLLLink(&tie->lightInWorldSector);

    RwFreeListFree(RWWORLDOBJGLOBAL(lightTieFreeList), tie);

    return TRUE;
}

RwBool _rpTieDestroy(RpTie *tie)
{
    if (tie->apAtom && tie->worldSector)
    {
        rwLinkListRemoveLLLink(&tie->lWorldSectorInAtomic);
        rwLinkListRemoveLLLink(&tie->lAtomicInWorldSector);

        RwFreeListFree(RWWORLDOBJGLOBAL(tieFreeList), tie);
    }

    return TRUE;
}

static void AtomicDestroyTies(RpAtomic *atomic)
{
    RwLLLink *cur, *end;
    RpTie *tie;

    cur = rwLinkListGetFirstLLLink(&atomic->llWorldSectorsInAtomic);
    end = rwLinkListGetTerminator(&atomic->llWorldSectorsInAtomic);
    while (cur != end)
    {
        tie = rwLLLinkGetData(cur, RpTie, lWorldSectorInAtomic);
        cur = rwLLLinkGetNext(cur);
        _rpTieDestroy(tie);
    }
}

static void WorldAttachAtomicSphere(RpWorld *world, RpAtomic *atomic)
{
    RpSector *spaStack[rpWORLDMAXBSPDEPTH] = {NULL};
    RwInt32 nStack;
    const RwSphere *worldSphere;
    RpSector *spSect;
    RwV3d inf, sup;

    nStack = 0;

    worldSphere = RpAtomicGetWorldBoundingSphere(atomic);
    inf = worldSphere->center;
    sup = worldSphere->center;
    inf.x -= worldSphere->radius;
    inf.y -= worldSphere->radius;
    inf.z -= worldSphere->radius;
    sup.x += worldSphere->radius;
    sup.y += worldSphere->radius;
    sup.z += worldSphere->radius;

    spSect = world->rootSector;

    do
    {
        if (spSect->type < 0)
        {
            RpTie *tie = (RpTie *)RwFreeListAlloc(RWWORLDOBJGLOBAL(tieFreeList), rwMEMHINTDUR_EVENT | rwID_WORLDMODULE);

            tie->worldSector = (RpWorldSector *)spSect;
            tie->apAtom = atomic;

            rwLinkListAddLLLink(&((RpWorldSector *)spSect)->collAtomicsInWorldSector, &tie->lAtomicInWorldSector);
            rwLinkListAddLLLink(&atomic->llWorldSectorsInAtomic, &tie->lWorldSectorInAtomic);

            spSect = spaStack[nStack--];
        }
        else
        {
            RpPlaneSector *pspPlane = (RpPlaneSector *)spSect;

            if (GETCOORD(inf, pspPlane->type) < pspPlane->leftValue)
            {
                spSect = pspPlane->leftSubTree;
                if (pspPlane->rightValue < GETCOORD(sup, pspPlane->type))
                {
                    spaStack[++nStack] = pspPlane->rightSubTree;
                }
            }
            else if (pspPlane->rightValue < GETCOORD(sup, pspPlane->type))
            {
                spSect = pspPlane->rightSubTree;
            }
            else
            {
                spSect = spaStack[nStack--];
            }
        }
    } while (nStack >= 0);
}

static void *WorldObjectOpen(void *instance, RwInt32 offset, RwInt32 size)
{
    worldObjModule.globalsOffset = offset;

    RWWORLDOBJGLOBAL(tieFreeList) =
        RwFreeListCreateAndPreallocateSpace(sizeof(RpTie), _rpTieFreeListBlockSize, sizeof(void *),
                                            _rpTieFreeListPreallocBlocks, &_rpTieFreeList,
                                            rwMEMHINTDUR_GLOBAL | rwID_WORLDMODULE);
    if (!RWWORLDOBJGLOBAL(tieFreeList))
    {
        return NULL;
    }

    RWWORLDOBJGLOBAL(lightTieFreeList) =
        RwFreeListCreateAndPreallocateSpace(sizeof(RpLightTie), _rpLightTieFreeListBlockSize, sizeof(void *),
                                            _rpLightTieFreeListPreallocBlocks, &_rpLightTieFreeList,
                                            rwMEMHINTDUR_GLOBAL | rwID_WORLDMODULE);
    if (!RWWORLDOBJGLOBAL(lightTieFreeList))
    {
        RwFreeListDestroy(RWWORLDOBJGLOBAL(tieFreeList));
        RWWORLDOBJGLOBAL(tieFreeList) = NULL;
        return NULL;
    }

    RWSRCGLOBAL(renderFrame) = 1;
    RWWORLDOBJGLOBAL(unk8) = 0;

    worldObjModule.numInstances++;

    return instance;
}

static void *WorldObjectClose(void *instance, RwInt32 offset, RwInt32 size)
{
    if (RWWORLDOBJGLOBAL(lightTieFreeList))
    {
        RwFreeListDestroy(RWWORLDOBJGLOBAL(lightTieFreeList));
        RWWORLDOBJGLOBAL(lightTieFreeList) = NULL;
    }

    if (RWWORLDOBJGLOBAL(tieFreeList))
    {
        RwFreeListDestroy(RWWORLDOBJGLOBAL(tieFreeList));
        RWWORLDOBJGLOBAL(tieFreeList) = NULL;
    }

    worldObjModule.numInstances--;

    return instance;
}

static RwObjectHasFrame *WorldAtomicSync(RwObjectHasFrame *type)
{
    RpAtomic *atomic = (RpAtomic *)type;
    RpWorldAtomicExt *atomicExt = WORLDATOMICEXTFROMATOMIC(atomic);

    if (atomicExt->oldSync(type))
    {
        RpWorld *world = atomicExt->world;

        if (world)
        {
            AtomicDestroyTies(atomic);
            WorldAttachAtomicSphere(world, atomic);
        }

        return type;
    }

    return NULL;
}

static void *WorldInitAtomicExt(void *object, RwInt32 offset, RwInt32 size)
{
    RpWorldAtomicExt *atomicExt = WORLDATOMICEXTFROMATOMIC(object);
    RpAtomic *atomic = (RpAtomic *)object;

    atomicExt->world = NULL;
    atomic->renderFrame = RWSRCGLOBAL(renderFrame) - 1;

    atomicExt->oldSync = atomic->object.sync;
    atomic->object.sync = WorldAtomicSync;

    return object;
}

static void *WorldCopyAtomicExt(void *dstObject, const void *srcObject, RwInt32 offset, RwInt32 size)
{
    return dstObject;
}

static void *WorldDeInitAtomicExt(void *object, RwInt32 offset, RwInt32 size)
{
    RpWorldAtomicExt *atomicExt = WORLDATOMICEXTFROMATOMIC(object);
    RpAtomic *atomic = (RpAtomic *)object;

    AtomicDestroyTies(atomic);

    atomic->object.sync = atomicExt->oldSync;

    return object;
}

static void *WorldInitClumpExt(void *object, RwInt32 offset, RwInt32 size)
{
    RpWorldClumpExt *clumpExt = WORLDCLUMPEXTFROMCLUMP(object);

    clumpExt->world = NULL;
    clumpExt->unk4 = RWWORLDOBJGLOBAL(unk8);

    return object;
}

static void *WorldCopyClumpExt(void *dstObject, const void *srcObject, RwInt32 offset, RwInt32 size)
{
    const RpWorldClumpExt *srcClumpExt = WORLDCLUMPEXTFROMCLUMP(srcObject);

    if (srcClumpExt->world)
    {
        RpWorldAddClump(srcClumpExt->world, (RpClump *)dstObject);
    }

    return dstObject;
}

static void *WorldDeInitClumpExt(void *object, RwInt32 offset, RwInt32 size)
{
    return object;
}

static void LightDestroyTies(RpLight *light)
{
    RwLLLink *cur, *end;
    RpLightTie *tie;

    cur = rwLinkListGetFirstLLLink(&light->WorldSectorsInLight);
    end = rwLinkListGetTerminator(&light->WorldSectorsInLight);
    while (cur != end)
    {
        tie = rwLLLinkGetData(cur, RpLightTie, WorldSectorInLight);
        cur = rwLLLinkGetNext(cur);
        _rpLightTieDestroy(tie);
    }
}

static RwObjectHasFrame *WorldLightSync(RwObjectHasFrame *object)
{
    RpLight *light = (RpLight *)object;
    RpWorldLightExt *lightExt = WORLDLIGHTEXTFROMLIGHT(light);

    if (lightExt->oldSync(object))
    {
        RpWorld *world;
        RwFrame *lightFrame;
        RpLightType type = RpLightGetType(light);

        if (type >= rpLIGHTPOINT)
        {
            world = lightExt->world;
            lightFrame = RpLightGetFrame(light);

            if (world && lightFrame)
            {
                RpSector *sect;
                RpSector *spaStack[rpWORLDMAXBSPDEPTH] = {NULL};
                RwInt32 nStack = 0;
                RwV3d inf, sup;
                RwReal radius;

                radius = light->radius;

                LightDestroyTies(light);

                sup = inf = RwFrameGetLTM(lightFrame)->pos;
                sup.x += radius;
                sup.y += radius;
                sup.z += radius;
                inf.x -= radius;
                inf.y -= radius;
                inf.z -= radius;

                sect = world->rootSector;

                do
                {
                    if (sect->type < 0)
                    {
                        RpLightTie *tie = (RpLightTie *)RwFreeListAlloc(RWWORLDOBJGLOBAL(lightTieFreeList),
                                                                        rwMEMHINTDUR_EVENT | rwID_WORLDMODULE);

                        tie->sect = (RpWorldSector *)sect;
                        tie->light = light;

                        rwLinkListAddLLLink(&((RpWorldSector *)sect)->lightsInWorldSector, &tie->lightInWorldSector);
                        rwLinkListAddLLLink(&light->WorldSectorsInLight, &tie->WorldSectorInLight);

                        sect = spaStack[nStack--];
                    }
                    else
                    {
                        RpPlaneSector *pspPlane = (RpPlaneSector *)sect;

                        if (GETCOORD(inf, pspPlane->type) < pspPlane->leftValue)
                        {
                            sect = pspPlane->leftSubTree;
                            if (pspPlane->rightValue < GETCOORD(sup, pspPlane->type))
                            {
                                spaStack[++nStack] = pspPlane->rightSubTree;
                            }
                        }
                        else if (pspPlane->rightValue < GETCOORD(sup, pspPlane->type))
                        {
                            sect = pspPlane->rightSubTree;
                        }
                        else
                        {
                            sect = spaStack[nStack--];
                        }
                    }
                } while (nStack >= 0);
            }
        }

        return object;
    }

    RWERROR((E_RW_NULLP));
    return object;
}

static void *WorldInitLightExt(void *object, RwInt32 offset, RwInt32 size)
{
    RpLight *light = (RpLight *)object;
    RpWorldLightExt *lightExt = WORLDLIGHTEXTFROMLIGHT(light);

    lightExt->world = NULL;

    lightExt->oldSync = light->object.sync;
    light->object.sync = WorldLightSync;

    return object;
}

static void *WorldCopyLightExt(void *dstObject, const void *srcObject, RwInt32 offset, RwInt32 size)
{
    const RpWorldLightExt *srcLightExt = WORLDLIGHTEXTFROMLIGHT(srcObject);

    if (srcLightExt->world)
    {
        RpWorldAddLight(srcLightExt->world, (RpLight *)dstObject);
    }

    return dstObject;
}

static void *WorldDeInitLightExt(void *object, RwInt32 offset, RwInt32 size)
{
    RpLight *light = (RpLight *)object;

    LightDestroyTies(light);

    return object;
}

/* Preinstanced MBR payloads have no PC decoder. Do not silently accept
 * a nonempty device chunk or claim to have emitted one. */
static RwStream *nativeRecord(RwStream *s, RwInt32 n, void *o, RwInt32 offset, RwInt32 size)
{ return n == 0 ? s : NULL; }
static RwStream *readGeometryMesh(RwStream *s, RwInt32 bytes, void *o, RwInt32 offset, RwInt32 size)
{
    RpGeometry *g = o;
    if (g->mesh) return NULL;
    g->mesh = _rpMeshRead(s, g, &g->matList);
    return g->mesh && _rpMeshSize(g->mesh, g) == bytes ? s : NULL;
}
static RwStream *writeGeometryMesh(RwStream *s, RwInt32 n, const void *o, RwInt32 offset, RwInt32 size)
{
    const RpGeometry *g = o;
    return g->mesh ? _rpMeshWrite(g->mesh, g, s, &g->matList) : NULL;
}
static RwInt32 sizeGeometryMesh(const void *o, RwInt32 offset, RwInt32 size)
{
    const RpGeometry *g = o;
    return g->mesh ? _rpMeshSize(g->mesh, g) : 0;
}
static RwStream *readSectorMesh(RwStream *s, RwInt32 bytes, void *o, RwInt32 offset, RwInt32 size)
{
    RpWorldSector *leaf = o;
    RpWorld *w = RpWorldSectorGetWorld(leaf);
    if (!w || leaf->mesh) return NULL;
    leaf->mesh = _rpMeshRead(s, w, &w->matList);
    return leaf->mesh && _rpMeshSize(leaf->mesh, w) == bytes ? s : NULL;
}
static RwStream *writeSectorMesh(RwStream *s, RwInt32 n, const void *o, RwInt32 offset, RwInt32 size)
{
    const RpWorldSector *leaf = o;
    RpWorld *w = RpWorldSectorGetWorld(leaf);
    return w && leaf->mesh ? _rpMeshWrite(leaf->mesh, w, s, &w->matList) : NULL;
}
static RwInt32 sizeSectorMesh(const void *o, RwInt32 offset, RwInt32 size)
{
    const RpWorldSector *leaf = o;
    RpWorld *w = RpWorldSectorGetWorld(leaf);
    return w && leaf->mesh ? _rpMeshSize(leaf->mesh, w) : 0;
}
RwBool _rpWorldObjRegisterExtensions(void)
{
    if (RwEngineRegisterPlugin(sizeof(rpWorldObjGlobals), rwID_WORLDOBJMODULE, WorldObjectOpen, WorldObjectClose) < 0 ||
        !LibrwRegisterWorldCameras()) return FALSE;
    atomicExtOffset = RpAtomicRegisterPlugin(sizeof(RpWorldAtomicExt), rwID_WORLDOBJMODULE, WorldInitAtomicExt,
                                            WorldDeInitAtomicExt, WorldCopyAtomicExt);
    if (atomicExtOffset < 0) return FALSE;
    clumpExtOffset = RpClumpRegisterPlugin(sizeof(RpWorldClumpExt), rwID_WORLDOBJMODULE, WorldInitClumpExt,
                                          WorldDeInitClumpExt, WorldCopyClumpExt);
    if (clumpExtOffset < 0) return FALSE;
    lightExtOffset = RpLightRegisterPlugin(sizeof(RpWorldLightExt), rwID_WORLDOBJMODULE, WorldInitLightExt,
                                          WorldDeInitLightExt, WorldCopyLightExt);
    if (lightExtOffset < 0) return FALSE;
    const struct {
        RwPluginRegistry *registry;
        RwUInt32 id;
        RwPluginDataChunkReadCallBack read;
        RwPluginDataChunkWriteCallBack write;
        RwPluginDataChunkGetSizeCallBack size;
    } entries[] = {
        {LibrwRpGeometryRegistry(), rwID_BINMESHPLUGIN, readGeometryMesh, writeGeometryMesh, sizeGeometryMesh},
        {&sectorTKList, rwID_BINMESHPLUGIN, readSectorMesh, writeSectorMesh, sizeSectorMesh},
        {LibrwRpGeometryRegistry(), rwID_NATIVEDATAPLUGIN, nativeRecord, NULL, NULL},
        {&sectorTKList, rwID_NATIVEDATAPLUGIN, nativeRecord, NULL, NULL},
        {LibrwRpAtomicRegistry(), rwID_RIGHTTORENDER, _rpReadAtomicRights, _rpWriteAtomicRights, _rpSizeAtomicRights},
        {&worldTKList, rwID_RIGHTTORENDER, _rpReadWorldRights, _rpWriteWorldRights, _rpSizeWorldRights},
        {&sectorTKList, rwID_RIGHTTORENDER, _rpReadSectRights, _rpWriteSectRights, _rpSizeSectRights},
        {LibrwMaterialRegistry(), rwID_RIGHTTORENDER, _rpReadMaterialRights, _rpWriteMaterialRights, _rpSizeMaterialRights}
    };
    for (unsigned i = 0; i < sizeof(entries)/sizeof(*entries); ++i) {
        RwPluginRegistry *r = entries[i].registry;
        if (_rwPluginRegistryAddPlugin(r, 0, entries[i].id, NULL, NULL, NULL) < 0 ||
            _rwPluginRegistryAddPluginStream(r, entries[i].id, entries[i].read, entries[i].write, entries[i].size) < 0)
            return FALSE;
    }
    return TRUE;
}
RpWorld *RpWorldAddAtomic(RpWorld *world, RpAtomic *atomic)
{
    RpWorldAtomicExt *atomicExt = WORLDATOMICEXTFROMATOMIC(atomic);
    RwFrame *frame = RpAtomicGetFrame(atomic);

    if (frame)
    {
        RwFrameUpdateObjects(frame);
    }

    atomicExt->world = world;

    return world;
}

RpWorld *RpWorldRemoveAtomic(RpWorld *world, RpAtomic *atomic)
{
    RpWorldAtomicExt *atomicExt = WORLDATOMICEXTFROMATOMIC(atomic);

    if (atomic->repEntry)
    {
        RwResourcesFreeResEntry(atomic->repEntry);
    }

    AtomicDestroyTies(atomic);

    atomicExt->world = NULL;

    return world;
}

RpWorld *RpAtomicGetWorld(const RpAtomic *atomic)
{
    const RpWorldAtomicExt *atomicExt = WORLDATOMICEXTFROMCONSTATOMIC(atomic);

    return atomicExt->world;
}

RpAtomic *RpAtomicForAllWorldSectors(RpAtomic *atomic, RpWorldSectorCallBack callback, void *data)
{
    RwLLLink *cur, *end;

    cur = rwLinkListGetFirstLLLink(&atomic->llWorldSectorsInAtomic);
    end = rwLinkListGetTerminator(&atomic->llWorldSectorsInAtomic);
    while (cur != end)
    {
        RpTie *tie = rwLLLinkGetData(cur, RpTie, lWorldSectorInAtomic);
        RwLLLink *next = rwLLLinkGetNext(cur);

        if (!callback(tie->worldSector, data))
        {
            return atomic;
        }
        cur = next;
    }

    return atomic;
}

RpWorldSector *RpWorldSectorForAllAtomics(RpWorldSector *sector, RpAtomicCallBack callback, void *data)
{
    RwLLLink *cur, *end;
    RpTie dummyTie;

    dummyTie.apAtom = NULL;
    dummyTie.worldSector = NULL;

    cur = rwLinkListGetFirstLLLink(&sector->collAtomicsInWorldSector);
    end = rwLinkListGetTerminator(&sector->collAtomicsInWorldSector);
    while (cur != end)
    {
        RpTie *tie = rwLLLinkGetData(cur, RpTie, lAtomicInWorldSector);

        dummyTie.lAtomicInWorldSector.next = cur->next;
        dummyTie.lAtomicInWorldSector.prev = cur;
        cur->next->prev = &dummyTie.lAtomicInWorldSector;
        cur->next = &dummyTie.lAtomicInWorldSector;

        if (tie->apAtom)
        {
            if (!callback(tie->apAtom, data))
            {
                rwLinkListRemoveLLLink(&dummyTie.lAtomicInWorldSector);
                return sector;
            }
        }

        cur = dummyTie.lAtomicInWorldSector.next;
        rwLinkListRemoveLLLink(&dummyTie.lAtomicInWorldSector);
    }

    return sector;
}

RpWorldSector *RpWorldSectorForAllCollisionAtomics(RpWorldSector *sector, RpAtomicCallBack callback, void *data)
{
    RwLLLink *cur, *end;
    RpTie dummyTie;

    dummyTie.apAtom = NULL;
    dummyTie.worldSector = NULL;

    cur = rwLinkListGetFirstLLLink(&sector->collAtomicsInWorldSector);
    end = rwLinkListGetTerminator(&sector->collAtomicsInWorldSector);
    while (cur != end)
    {
        RpTie *tie = rwLLLinkGetData(cur, RpTie, lAtomicInWorldSector);

        dummyTie.lAtomicInWorldSector.next = cur->next;
        dummyTie.lAtomicInWorldSector.prev = cur;
        cur->next->prev = &dummyTie.lAtomicInWorldSector;
        cur->next = &dummyTie.lAtomicInWorldSector;

        if (tie->apAtom)
        {
            if (!callback(tie->apAtom, data))
            {
                rwLinkListRemoveLLLink(&dummyTie.lAtomicInWorldSector);
                return sector;
            }
        }

        cur = dummyTie.lAtomicInWorldSector.next;
        rwLinkListRemoveLLLink(&dummyTie.lAtomicInWorldSector);
    }

    return sector;
}

RpWorldSector *RpWorldSectorForAllLights(RpWorldSector *sector, RpLightCallBack callback, void *data)
{
    RwLLLink *cur, *end;
    RpWorld *world;
    RpLightTie dummyTie;

    dummyTie.light = NULL;
    dummyTie.sect = NULL;

    cur = rwLinkListGetFirstLLLink(&sector->lightsInWorldSector);
    end = rwLinkListGetTerminator(&sector->lightsInWorldSector);
    while (cur != end)
    {
        RpLightTie *lightTie = rwLLLinkGetData(cur, RpLightTie, lightInWorldSector);

        dummyTie.lightInWorldSector.next = cur->next;
        dummyTie.lightInWorldSector.prev = cur;
        cur->next->prev = &dummyTie.lightInWorldSector;
        cur->next = &dummyTie.lightInWorldSector;

        if (lightTie->light)
        {
            if (!callback(lightTie->light, data))
            {
                rwLinkListRemoveLLLink(&dummyTie.lightInWorldSector);
                return sector;
            }
        }

        cur = dummyTie.lightInWorldSector.next;
        rwLinkListRemoveLLLink(&dummyTie.lightInWorldSector);
    }

    world = RpWorldSectorGetWorld(sector);
    if (world)
    {
        cur = rwLinkListGetFirstLLLink(&world->directionalLightList);
        end = rwLinkListGetTerminator(&world->directionalLightList);
        while (cur != end)
        {
            RpLight *light = rwLLLinkGetData(cur, RpLight, inWorld);

            dummyTie.lightInWorldSector.next = cur->next;
            dummyTie.lightInWorldSector.prev = cur;
            cur->next->prev = &dummyTie.lightInWorldSector;
            cur->next = &dummyTie.lightInWorldSector;

            if (light)
            {
                if (!callback(light, data))
                {
                    rwLinkListRemoveLLLink(&dummyTie.lightInWorldSector);
                    return sector;
                }
            }

            cur = dummyTie.lightInWorldSector.next;
            rwLinkListRemoveLLLink(&dummyTie.lightInWorldSector);
        }
    }

    return sector;
}

static RpAtomic *WorldAddClumpAtomic(RpAtomic *atomic, void *data)
{
    RpWorldAddAtomic((RpWorld *)data, atomic);

    return atomic;
}

static RpLight *WorldAddClumpLight(RpLight *light, void *data)
{
    RpWorldAddLight((RpWorld *)data, light);

    return light;
}

static RwCamera *WorldAddClumpCamera(RwCamera *camera, void *data)
{
    RpWorldAddCamera((RpWorld *)data, camera);

    return camera;
}

RpWorld *RpWorldAddClump(RpWorld *world, RpClump *clump)
{
    RpWorldClumpExt *clumpExt = WORLDCLUMPEXTFROMCLUMP(clump);
    RwFrame *clumpFrame = RpClumpGetFrame(clump);

    rwLinkListAddLLLink(&world->clumpList, &clump->inWorldLink);
    world->numClumpsInWorld++;
    clumpExt->world = world;

    RpClumpForAllAtomics(clump, WorldAddClumpAtomic, world);
    RpClumpForAllLights(clump, WorldAddClumpLight, world);
    RpClumpForAllCameras(clump, WorldAddClumpCamera, world);

    if (clumpFrame)
    {
        RwMatrixOptimize(RwFrameGetMatrix(clumpFrame), NULL);
        RwFrameUpdateObjects(clumpFrame);
    }

    clumpExt->unk4 = RWWORLDOBJGLOBAL(unk8);

    return world;
}

static RpAtomic *WorldRemoveClumpAtomic(RpAtomic *atomic, void *data)
{
    RpWorld *const world = (RpWorld *)data;
    RpWorldAtomicExt *atomicExt = WORLDATOMICEXTFROMATOMIC(atomic);

    if (atomicExt && world == atomicExt->world)
    {
        RpWorldRemoveAtomic(world, atomic);
    }

    return atomic;
}

static RpLight *WorldRemoveClumpLight(RpLight *light, void *data)
{
    RpWorld *const world = (RpWorld *)data;
    RpWorldLightExt *lightExt = WORLDLIGHTEXTFROMLIGHT(light);

    if (lightExt && world == lightExt->world)
    {
        RpWorldRemoveLight(world, light);
    }

    return light;
}

static RwCamera *WorldRemoveClumpCamera(RwCamera *camera, void *data)
{
    RpWorld *const world = (RpWorld *)data;
    if (world == RwCameraGetWorld(camera))
    {
        RpWorldRemoveCamera(world, camera);
    }

    return camera;
}

RpWorld *RpWorldRemoveClump(RpWorld *world, RpClump *clump)
{
    RpWorldClumpExt *clumpExt = WORLDCLUMPEXTFROMCLUMP(clump);

    if (clumpExt->world)
    {
        clumpExt->world->numClumpsInWorld--;

        if (&clump->inWorldLink == clumpExt->world->currentClumpLink)
        {
            clumpExt->world->currentClumpLink = rwLLLinkGetNext(&clump->inWorldLink);
        }

        rwLinkListRemoveLLLink(&clump->inWorldLink);

        RpClumpForAllAtomics(clump, WorldRemoveClumpAtomic, world);
        RpClumpForAllLights(clump, WorldRemoveClumpLight, world);
        RpClumpForAllCameras(clump, WorldRemoveClumpCamera, world);

        clumpExt->world = NULL;

        return world;
    }

    RWERROR((E_RP_WORLD_CLUMPNOTINWORLD));
    return NULL;
}

RpWorld *RpClumpGetWorld(const RpClump *clump)
{
    const RpWorldClumpExt *clumpExt = WORLDCLUMPEXTFROMCONSTCLUMP(clump);

    return clumpExt->world;
}

RwCamera *RwCameraForAllClumpsInFrustum(RwCamera *camera, void *data)
{
    RpWorldSector **frustumSectors;
    RwInt32 i;
    RwInt32 renderFrame;

    RWWORLDOBJGLOBAL(unk8)++;
    renderFrame = RWWORLDOBJGLOBAL(unk8);

    for (i = LibrwCameraSectors(camera, &frustumSectors); i; i--, frustumSectors++)
    {
        RwLLLink *cur, *end;
        RpTie dummyTie;
        RwLinkList *list = &(*frustumSectors)->collAtomicsInWorldSector;

        dummyTie.apAtom = NULL;
        dummyTie.worldSector = NULL;

        cur = rwLinkListGetFirstLLLink(list);
        end = rwLinkListGetTerminator(list);
        while (cur != end)
        {
            RpTie *tie = rwLLLinkGetData(cur, RpTie, lAtomicInWorldSector);
            RpClump *clump = tie->apAtom->clump;

            dummyTie.lAtomicInWorldSector.next = cur->next;
            dummyTie.lAtomicInWorldSector.prev = cur;
            cur->next->prev = &dummyTie.lAtomicInWorldSector;
            cur->next = &dummyTie.lAtomicInWorldSector;

            if (clump)
            {
                RpWorldClumpExt *clumpExt = WORLDCLUMPEXTFROMCLUMP(clump);

                if (clumpExt->unk4 != renderFrame)
                {
                    const RwSphere *sphere = RpAtomicGetWorldBoundingSphere(tie->apAtom);

                    if (RwCameraFrustumTestSphere(camera, sphere) != rwSPHEREOUTSIDE)
                    {
                        clumpExt->unk4 = renderFrame;
                        if (!clump->callback(clump, data))
                        {
                            rwLinkListRemoveLLLink(&dummyTie.lAtomicInWorldSector);
                            return camera;
                        }
                    }
                }
            }

            cur = dummyTie.lAtomicInWorldSector.next;
            rwLinkListRemoveLLLink(&dummyTie.lAtomicInWorldSector);
        }
    }

    return camera;
}

RwCamera *RwCameraForAllAtomicsInFrustum(RwCamera *camera, RpAtomicCallBack callback, void *data)
{
    RpWorldSector **frustumSectors;
    RwInt32 i;
    RwInt32 renderFrame;

    RWWORLDOBJGLOBAL(unk8)++;
    renderFrame = RWWORLDOBJGLOBAL(unk8);

    for (i = LibrwCameraSectors(camera, &frustumSectors); i; i--, frustumSectors++)
    {
        RwLinkList *list;
        RwLLLink *cur, *end;
        RpTie dummyTie;

        dummyTie.apAtom = NULL;
        dummyTie.worldSector = NULL;

        list = &(*frustumSectors)->collAtomicsInWorldSector;
        cur = rwLinkListGetFirstLLLink(list);
        end = rwLinkListGetTerminator(list);
        while (cur != end)
        {
            RpTie *tie = rwLLLinkGetData(cur, RpTie, lAtomicInWorldSector);
            RpAtomic *atomic = tie->apAtom;

            dummyTie.lAtomicInWorldSector.next = cur->next;
            dummyTie.lAtomicInWorldSector.prev = cur;
            cur->next->prev = &dummyTie.lAtomicInWorldSector;
            cur->next = &dummyTie.lAtomicInWorldSector;

            if (atomic && atomic->renderFrame != renderFrame)
            {
                const RwSphere *sphere = RpAtomicGetWorldBoundingSphere(tie->apAtom);

                if (RwCameraFrustumTestSphere(camera, sphere) != rwSPHEREOUTSIDE)
                {
                    atomic->renderFrame = (RwUInt16)renderFrame;
                    if (!callback(atomic, data))
                    {
                        rwLinkListRemoveLLLink(&dummyTie.lAtomicInWorldSector);
                        return camera;
                    }
                }
            }

            cur = dummyTie.lAtomicInWorldSector.next;
            rwLinkListRemoveLLLink(&dummyTie.lAtomicInWorldSector);
        }
    }

    return camera;
}

#pragma GCC visibility pop
