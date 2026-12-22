/* Reader module state is valid only between WorldOpen and WorldClose.
 * Keep PC sector links and render callbacks, not the executable service table. */
#include "registry.h"
#include "engine_abi.h"
#include "camera_abi.h"
#include <stdint.h>
#define WORLD_ABI __attribute__((visibility("default")))
#include <rwcore.h>
#include <rpworld.h>

#include <string.h>

#include "balight.h"
#include "baworobj.h"
#include "world_abi.h"
#include "host_objects.h"
static LibrwObjectStore *worldStore;
#include "pipe/p2/mbr/wrldpipe.h"

#include <rpdbgerr.h>

#include "baclump.h"

typedef struct RpListedWorld RpListedWorld;

struct RpListedWorld
{
    RpWorld *world;
    RwUInt32 memorySize;
    RwLLLink nextEl;
};

typedef struct rpWorldGlobals rpWorldGlobals;

struct rpWorldGlobals
{
    RwFreeList *worldListFreeList;
    RwLinkList worldListHead;
};

#include "bamateri.h"
#include "bageomet.h"
#include "basector.h"
#include "babinwor.h"
#include "pipe/p2/bapipew.h"

#define RWWORLDGLOBAL(var) (RWPLUGINOFFSET(rpWorldGlobals, RwEngineInstance, worldModule.globalsOffset)->var)

static RwModuleInfo worldModule;
static RwFreeList _rpWorldListFreeList;

#define rpWORLDLISTFREELISTBLOCKSIZE 8
#define rpWORLDLISTFREELISTALIGNMENT sizeof(void *)
#define rpWORLDLISTFREELISTPREALLOCBLOCKS 1

#pragma GCC visibility push(default)
RwPluginRegistry worldTKList = {sizeof(RpWorld), sizeof(RpWorld), 0, 0, NULL, NULL};

static void *allocateWorldMemory(RwUInt32 bytes)
{
    return RwMalloc(bytes, rwMEMHINTDUR_EVENT | rwID_WORLD);
}
RpWorldSector *_rpSectorDefaultRenderCallBack(RpWorldSector *sector);
/* Streamed worlds own one allocation, unlike separately created sectors. */
static void releaseWorld(RpWorld *world)
{
    if (worldStore) LibrwObjectFree(worldStore, world);
    else RwFree(world);
}

WORLD_ABI RwBool RpWorldDestroy(RpWorld *world)
{
    LibrwCameraForgetWorld(world);
    _rpWorldUnregisterWorld(world);

    RpWorldLock(world);

    _rpMaterialListDeinitialize(&world->matList);

    if (rwObjectTestPrivateFlags(world, rpWORLDSINGLEMALLOC))
    {
        /* not in Android: the game tests for a world without sectors, here and below */
        if (world->rootSector)
        {
            _rpWorldSectorDeinstanceAll(world->rootSector);
        }
        LibrwRegistryDestroy(&worldTKList, world);
        RwFree(world);
    }
    else
    {
        if (world->rootSector)
        {
            _rpWorldSectorDestroyRecurse(world->rootSector);
        }
        LibrwRegistryDestroy(&worldTKList, world);
        releaseWorld(world);
    }

    return TRUE;
}

WORLD_ABI RpWorld *RpWorldSetSectorRenderCallBack(RpWorld *world, RpWorldSectorCallBackRender fpCallBack)
{
    if (fpCallBack == NULL)
    {
        fpCallBack = _rpSectorDefaultRenderCallBack;
    }

    world->renderCallBack = fpCallBack;

    return world;
}

WORLD_ABI RpWorldSectorCallBackRender RpWorldGetSectorRenderCallBack(const RpWorld *world)
{
    return world->renderCallBack;
}

WORLD_ABI RpWorld *RpWorldCreate(RwBBox *boundingBox)
{
    RpWorld *world;
    RpWorldSector *worldSector;

    if (!worldModule.numInstances || !boundingBox) return NULL;
    world = worldStore ? LibrwObjectNew(worldStore) : allocateWorldMemory(worldTKList.sizeOfStruct);
    if (!world) return NULL;
    memset(world, 0, sizeof(*world));

    rwObjectInitialize(world, rpWORLD, 0);

    /* Zero initialization creates the empty material list. */

    world->renderOrder = rpWORLDRENDERBACK2FRONT;
    world->flags = 0;

    worldSector = (RpWorldSector *)allocateWorldMemory(sectorTKList.sizeOfStruct);
    if (!worldSector)
    {
        releaseWorld(world);
        return NULL;
    }

    memset(worldSector, 0, sizeof(*worldSector));
    worldSector->type = rwSECTORATOMIC;
    worldSector->repEntry = NULL;
    worldSector->mesh = NULL;
    rwLinkListInitialize(&worldSector->collAtomicsInWorldSector);
    rwLinkListInitialize(&worldSector->lightsInWorldSector);
    worldSector->numVertices = 0;
    worldSector->numTriangles = 0;
    worldSector->vertices = NULL;
    worldSector->triangles = NULL;
    worldSector->normals = NULL;
    memset(worldSector->texCoords, 0, sizeof(worldSector->texCoords));
    worldSector->preLitLum = NULL;
    worldSector->boundingBox.inf = boundingBox->inf;
    worldSector->boundingBox.sup = boundingBox->sup;
    worldSector->tightBoundingBox.inf = boundingBox->inf;
    worldSector->tightBoundingBox.sup = boundingBox->sup;
    worldSector->pipeline = NULL;

    world->rootSector = (RpSector *)worldSector;
    world->numTexCoordSets = 0;
    world->worldOrigin.x = world->worldOrigin.y = world->worldOrigin.z = 0.0f;
    world->boundingBox.inf = boundingBox->inf;
    world->boundingBox.sup = boundingBox->sup;
    rwLinkListInitialize(&world->clumpList);
    world->numClumpsInWorld = 0;
    world->currentClumpLink = &world->clumpList.link;
    rwLinkListInitialize(&world->lightList);
    rwLinkListInitialize(&world->directionalLightList);
    RpWorldSetSectorRenderCallBack(world, NULL);
    world->pipeline = NULL;

    /* Registry init unwinds only its own constructed prefix on failure. */
    if (!LibrwRegistryInit(&worldTKList, world)) {
        RwFree(worldSector);
        releaseWorld(world);
        return NULL;
    }
    if (!LibrwRegistryInit(&sectorTKList, worldSector)) {
        /* Keep the owner and root valid while world destructors run. */
        LibrwRegistryDestroy(&worldTKList, world);
        RwFree(worldSector);
        releaseWorld(world);
        return NULL;
    }
    if (!LibrwTrackWorld(world, worldTKList.sizeOfStruct)) {
        RpWorldDestroy(world);
        return NULL;
    }

    if (!RpWorldUnlock(world))
    {
        RpWorldDestroy(world);
        return NULL;
    }

    return world;
}

WORLD_ABI RpWorld *RpWorldForAllClumps(RpWorld *world, RpClumpCallBack fpCallBack, void *pData)
{
    if (rwLinkListGetFirstLLLink(&world->clumpList) != rwLinkListGetTerminator(&world->clumpList))
    {
        RwLLLink *cur, *next, *term;

        cur = rwLinkListGetFirstLLLink(&world->clumpList);
        term = rwLinkListGetTerminator(&world->clumpList);
        while (term != cur)
        {
            RpClump *clump = rwLLLinkGetData(cur, RpClump, inWorldLink);

            next = rwLLLinkGetNext(cur);
            if (!fpCallBack(clump, pData))
            {
                return world;
            }
            cur = next;
        }
    }

    return world;
}

WORLD_ABI RpWorld *RpWorldForAllMaterials(RpWorld *world, RpMaterialCallBack fpCallBack, void *pData)
{
    RwInt32 numMaterials = world->matList.numMaterials;
    RwInt32 i;

    for (i = 0; i < numMaterials; i++)
    {
        RpMaterial *material = world->matList.materials[i];

        if (!fpCallBack(material, pData))
        {
            break;
        }
    }

    return world;
}

WORLD_ABI RpWorld *RpWorldForAllLights(RpWorld *world, RpLightCallBack fpCallBack, void *pData)
{
    RwLLLink *cur, *next, *term;

    if (rwLinkListGetFirstLLLink(&world->directionalLightList) != rwLinkListGetTerminator(&world->directionalLightList))
    {
        cur = rwLinkListGetFirstLLLink(&world->directionalLightList);
        term = rwLinkListGetTerminator(&world->directionalLightList);
        while (term != cur)
        {
            RpLight *light = rwLLLinkGetData(cur, RpLight, inWorld);

            next = rwLLLinkGetNext(cur);
            if (!fpCallBack(light, pData))
            {
                return world;
            }
            cur = next;
        }
    }

    if (rwLinkListGetFirstLLLink(&world->lightList) != rwLinkListGetTerminator(&world->lightList))
    {
        cur = rwLinkListGetFirstLLLink(&world->lightList);
        term = rwLinkListGetTerminator(&world->lightList);
        while (term != cur)
        {
            RpLight *light = rwLLLinkGetData(cur, RpLight, inWorld);

            next = rwLLLinkGetNext(cur);
            if (!fpCallBack(light, pData))
            {
                return world;
            }
            cur = next;
        }
    }

    return world;
}

/* Explicit pending-node count avoids reading an uninitialized stack slot
 * after the final leaf, and accepts the empty roots supported by PC worlds. */
WORLD_ABI RpWorld *RpWorldForAllWorldSectors(RpWorld *world, RpWorldSectorCallBack visit, void *data)
{
    RpSector *pending[rpWORLDMAXBSPDEPTH];
    RwInt32 count = 0;
    RpSector *sector = world->rootSector;
    while (sector || count) {
        if (!sector) { sector = pending[--count]; continue; }
        if (sector->type < 0) {
            if (!visit((RpWorldSector *)sector, data)) break;
            sector = NULL;
        } else {
            RpPlaneSector *plane = (RpPlaneSector *)sector;
            if (plane->rightSubTree) {
                /* Valid RenderWare BSPs never exceed this depth. */
                if (count == rpWORLDMAXBSPDEPTH) return NULL;
                pending[count++] = plane->rightSubTree;
            }
            sector = plane->leftSubTree;
        }
    }
    return world;
}

static void releaseSectors(RpSector *root, RwBool owned)
{
    if (!root) return;
    if (root->type == rwSECTORATOMIC) {
        RpWorldSector *s = (RpWorldSector *)root;
        if (s->repEntry) RwResourcesFreeResEntry(s->repEntry);
        while (!rwLinkListEmpty(&s->collAtomicsInWorldSector))
            _rpTieDestroy(rwLLLinkGetData(s->collAtomicsInWorldSector.link.next, RpTie, lAtomicInWorldSector));
        while (!rwLinkListEmpty(&s->lightsInWorldSector))
            _rpLightTieDestroy(rwLLLinkGetData(s->lightsInWorldSector.link.next, RpLightTie, lightInWorldSector));
        LibrwRegistryDestroy(&sectorTKList, s);
        if (s->mesh) _rpMeshDestroy(s->mesh);
        s->mesh = NULL;
        if (owned) {
            if (s->vertices) RwFree(s->vertices);
            if (s->normals) RwFree(s->normals);
            if (s->preLitLum) RwFree(s->preLitLum);
            if (s->triangles) RwFree(s->triangles);
            for (int i = 0; i < rwMAXTEXTURECOORDS; ++i) if (s->texCoords[i]) RwFree(s->texCoords[i]);
        }
    } else if (root->type != rwSECTORBUILD) {
        RpPlaneSector *p = (RpPlaneSector *)root;
        releaseSectors(p->leftSubTree, owned);
        releaseSectors(p->rightSubTree, owned);
    }
    if (owned) RwFree(root);
}
void _rpWorldSectorDestroyRecurse(RpSector *root) { releaseSectors(root, TRUE); }
void _rpWorldSectorDeinstanceAll(RpSector *root) { releaseSectors(root, FALSE); }
RpWorldSector *_rpSectorDefaultRenderCallBack(RpWorldSector *sector)
{
    RxPipeline *pipeline;

    if (sector->numTriangles <= 0)
    {
        return sector;
    }

    pipeline = sector->pipeline;
    if (!pipeline)
    {
        pipeline = ((RpWorld *)RWSRCGLOBAL(curWorld))->pipeline;
        if (!pipeline)
        {
            pipeline = RXPIPELINEGLOBAL(currentWorldSectorPipeline);
        }
    }

    if (!RxPipelineExecute(pipeline, sector, TRUE))
    {
        return NULL;
    }

    return sector;
}

RwBool _rpWorldForAllGlobalLights(RpLightCallBack callBack, void *pData)
{
    RpWorld *world;
    RwLLLink *cur, *end, *next;

    world = (RpWorld *)RWSRCGLOBAL(curWorld);

    cur = rwLinkListGetFirstLLLink(&world->directionalLightList);
    end = rwLinkListGetTerminator(&world->directionalLightList);
    while (cur != end)
    {
        RpLight *light = rwLLLinkGetData(cur, RpLight, inWorld);

        next = rwLLLinkGetNext(cur);
        if (light)
        {
            if (!callBack(light, pData))
            {
                break;
            }
        }
        cur = next;
    }

    return TRUE;
}

RpWorldSector *_rpWorldSectorForAllLocalLights(RpWorldSector *sector, RpLightCallBack callBack, void *pData)
{
    RwLLLink *cur, *end, *next;

    cur = rwLinkListGetFirstLLLink(&sector->lightsInWorldSector);
    end = rwLinkListGetTerminator(&sector->lightsInWorldSector);
    while (cur != end)
    {
        RpLightTie *lightTie = rwLLLinkGetData(cur, RpLightTie, lightInWorldSector);

        next = rwLLLinkGetNext(cur);
        if (lightTie->light)
        {
            if (!callBack(lightTie->light, pData))
            {
                return sector;
            }
        }
        cur = next;
    }

    return sector;
}

RwBool _rpWorldFindBBox(RpWorld *world, RwBBox *boundingBox)
{
    RpSector *sector;
    RpSector *sectorStack[rpWORLDMAXBSPDEPTH] = {NULL};
    RwInt32 stack;
    RwBool doneFirst;

    sector = world->rootSector;
    stack = 0;
    doneFirst = FALSE;

    do
    {
        if (sector->type < 0)
        {
            RpWorldSector *worldSector = (RpWorldSector *)sector;

            if (!doneFirst)
            {
                RwBBoxInitialize(boundingBox, &worldSector->tightBoundingBox.inf);
                doneFirst = TRUE;
            }
            else
            {
                RwBBoxAddPoint(boundingBox, &worldSector->tightBoundingBox.inf);
            }
            RwBBoxAddPoint(boundingBox, &worldSector->tightBoundingBox.sup);

            sector = sectorStack[stack--];
        }
        else
        {
            RpPlaneSector *planeSector = (RpPlaneSector *)sector;

            sector = planeSector->leftSubTree;
            sectorStack[++stack] = planeSector->rightSubTree;
        }
    } while (stack >= 0);

    return TRUE;
}

RpWorld *_rpWorldSetupSectorBoundingBoxes(RpWorld *world)
{
    RwInt32 nStack;
    RpSector *sector, *sectorStack[rpWORLDMAXBSPDEPTH];
    RwBBox bbox, bboxStack[rpWORLDMAXBSPDEPTH];

    sector = world->rootSector;
    nStack = 0;
    bbox = world->boundingBox;

    while (nStack >= 0)
    {
        if (sector->type < 0)
        {
            RpWorldSector *worldSector = (RpWorldSector *)sector;

            worldSector->boundingBox = bbox;

            sector = sectorStack[nStack];
            bbox = bboxStack[nStack];
            nStack--;
        }
        else
        {
            RpPlaneSector *plane = (RpPlaneSector *)sector;

            nStack++;
            sectorStack[nStack] = plane->rightSubTree;
            bboxStack[nStack] = bbox;
            SETCOORD(bboxStack[nStack].inf, plane->type, plane->rightValue);

            SETCOORD(bbox.sup, plane->type, plane->leftValue);
            sector = plane->leftSubTree;
        }
    }

    return world;
}

__attribute__((visibility("hidden"))) RwBool LibrwTrackWorld(RpWorld *world, RwUInt32 bytes)
{
    RpListedWorld *entry = RwFreeListAlloc(RWWORLDGLOBAL(worldListFreeList), rwMEMHINTDUR_GLOBAL | rwID_WORLDMODULE);
    if (!entry) return FALSE;
    entry->world = world;
    entry->memorySize = bytes;
    rwLinkListAddLLLink(&RWWORLDGLOBAL(worldListHead), &entry->nextEl);
    return TRUE;
}
void _rpWorldRegisterWorld(RpWorld *world, RwUInt32 bytes) { (void)LibrwTrackWorld(world, bytes); }
void _rpWorldUnregisterWorld(RpWorld *world)
{
    RwLLLink *cur, *end;

    end = rwLinkListGetTerminator(&RWWORLDGLOBAL(worldListHead));
    cur = end;
    while ((cur = rwLLLinkGetNext(cur)) != end)
    {
        RpListedWorld *listedWorld = rwLLLinkGetData(cur, RpListedWorld, nextEl);

        if (listedWorld->world == world)
        {
            rwLinkListRemoveLLLink(&listedWorld->nextEl);
            RwFreeListFree(RWWORLDGLOBAL(worldListFreeList), listedWorld);
            return;
        }
    }
}

static RpWorldSector *lockLeaf(RpWorldSector *s, void *data)
{
    if (s->mesh) _rpMeshDestroy(s->mesh);
    s->mesh = NULL;
    return s;
}
RpWorld *RpWorldLock(RpWorld *world)
{ return world && world->rootSector ? RpWorldForAllWorldSectors(world, lockLeaf, NULL) : NULL; }

/* A sector window is a borrowed geometry view: share validation and the
 * topology builder without creating a geometry or taking material refs. */
static RpWorldSector *unlockLeaf(RpWorldSector *s, void *data)
{
    RpWorld **owner = data;
    RpWorld *w = *owner;
    if (s->mesh) return s;
    RpGeometry view = {.numVertices = s->numVertices, .numTriangles = s->numTriangles, .triangles = s->triangles,
                       .flags = (w->flags & rpWORLDTRISTRIP) ? rpGEOMETRYTRISTRIP : 0};
    if (s->numTriangles) {
        if (!w->matList.materials || s->matListWindowBase >= w->matList.numMaterials) goto fail;
        view.matList.numMaterials = w->matList.numMaterials - s->matListWindowBase;
        view.matList.materials = w->matList.materials + s->matListWindowBase;
    }
    if (!RpGeometryUnlock(&view)) goto fail;
    s->mesh = view.mesh;
    return s;
fail:
    *owner = NULL;
    return NULL;
}
RpWorld *RpWorldUnlock(RpWorld *world)
{
    RpWorld *result = world;
    return world && world->rootSector && RpWorldForAllWorldSectors(world, unlockLeaf, &result) ? result : NULL;
}
static RpWorldSector *findLeaf(RpWorldSector *s, void *data)
{
    const RpWorldSector **target = data;
    if (s != *target) return s;
    *target = NULL;
    return NULL;
}
RpWorld *RpWorldSectorGetWorld(const RpWorldSector *sector)
{
    if (!worldModule.numInstances || !sector) return NULL;
    RwLLLink *head = &RWWORLDGLOBAL(worldListHead).link;
    for (RwLLLink *p = head->next; p != head; p = p->next) {
        RpListedWorld *e = rwLLLinkGetData(p, RpListedWorld, nextEl);
        if (rwObjectTestPrivateFlags(e->world, rpWORLDSINGLEMALLOC)) {
            if ((uintptr_t)sector - (uintptr_t)e->world < e->memorySize) return e->world;
        } else {
            const RpWorldSector *target = sector;
            RpWorldForAllWorldSectors(e->world, findLeaf, &target);
            if (!target) return e->world;
        }
    }
    return NULL;
}
static RpWorldSector *WorldSectorRender(RpWorldSector *sector, void *pData)
{
    if (RpWorldSectorRender(sector))
    {
        RwLLLink *cur, *end;

        cur = rwLinkListGetFirstLLLink(&sector->collAtomicsInWorldSector);
        end = rwLinkListGetTerminator(&sector->collAtomicsInWorldSector);
        while (cur != end)
        {
            RpTie *tie = rwLLLinkGetData(cur, RpTie, lAtomicInWorldSector);
            RpAtomic *atomic = tie->apAtom;

            if (rwObjectTestFlags(atomic, rpATOMICRENDER))
            {
                if (atomic->renderFrame != RWSRCGLOBAL(renderFrame))
                {
                    if (RwCameraFrustumTestSphere((RwCamera *)RWSRCGLOBAL(curCamera),
                                                  RpAtomicGetWorldBoundingSphere(atomic)) != rwSPHEREOUTSIDE)
                    {
                        RpAtomicRender(atomic);
                    }

                    atomic->renderFrame = RWSRCGLOBAL(renderFrame);
                }
            }

            cur = rwLLLinkGetNext(cur);
        }
    }

    return sector;
}

RpWorld *RpWorldRender(RpWorld *world)
{
    RwCameraForAllSectorsInFrustum((RwCamera *)RWSRCGLOBAL(curCamera), WorldSectorRender, world);

    return world;
}

static RpWorldSector *WorldSectorInstance(RpWorldSector *sector, void *data)
{
    if (sector->repEntry)
    {
        RwResourcesFreeResEntry(sector->repEntry);
    }

    RpWorldSectorRender(sector);

    return sector;
}

RwBool RpWorldInstance(RpWorld *world)
{
    if (!(world->flags & rpWORLDNATIVE))
    {
        world->flags |= rpWORLDNATIVEINSTANCE;
        RpWorldForAllWorldSectors(world, WorldSectorInstance, NULL);
        world->flags = (world->flags & ~rpWORLDNATIVEINSTANCE) | rpWORLDNATIVE;
    }

    return TRUE;
}

RwInt32 RpWorldRegisterPlugin(RwInt32 size, RwUInt32 pluginID, RwPluginObjectConstructor constructCB,
                              RwPluginObjectDestructor destructCB, RwPluginObjectCopy copyCB)
{
    RwInt32 plug;

    plug = _rwPluginRegistryAddPlugin(&worldTKList, size, pluginID, constructCB, destructCB, copyCB);

    return plug;
}

RwInt32 RpWorldRegisterPluginStream(RwUInt32 pluginID, RwPluginDataChunkReadCallBack readCB,
                                    RwPluginDataChunkWriteCallBack writeCB, RwPluginDataChunkGetSizeCallBack getSizeCB)
{
    RwInt32 plug;

    plug = _rwPluginRegistryAddPluginStream(&worldTKList, pluginID, readCB, writeCB, getSizeCB);

    return plug;
}

RwInt32 RpWorldSetStreamAlwaysCallBack(RwUInt32 pluginID, RwPluginDataChunkAlwaysCallBack alwaysCB)
{
    RwInt32 plug;

    plug = _rwPluginRegistryAddPlgnStrmlwysCB(&worldTKList, pluginID, alwaysCB);

    return plug;
}

RwInt32 RpWorldSetStreamRightsCallBack(RwUInt32 pluginID, RwPluginDataChunkRightsCallBack rightsCB)
{
    RwInt32 plug;

    plug = _rwPluginRegistryAddPlgnStrmRightsCB(&worldTKList, pluginID, rightsCB);

    return plug;
}

RwInt32 RpWorldGetPluginOffset(RwUInt32 pluginID)
{
    RwInt32 offset;

    offset = _rwPluginRegistryGetPluginOffset(&worldTKList, pluginID);

    return offset;
}

RwBool RpWorldValidatePlugins(RpWorld *world)
{
    RwBool valid = TRUE;

    return valid;
}

static void *WorldClose(void *instance, RwInt32 offset, RwInt32 size)
{

    if (worldStore)
    {
        LibrwObjectsClose(worldStore, NULL);
        worldStore = NULL;
    }
    if (RWWORLDGLOBAL(worldListFreeList))
    {
        RwFreeListDestroy(RWWORLDGLOBAL(worldListFreeList));
        RWWORLDGLOBAL(worldListFreeList) = NULL;
    }

    _rpWorldPipelineClose();

    worldModule.numInstances--;

    return instance;
}

static void *WorldOpen(void *instance, RwInt32 offset, RwInt32 size)
{
    worldModule.globalsOffset = offset;

    if (!_rpWorldPipelineOpen())
    {
        return NULL;
    }

    RWWORLDGLOBAL(worldListFreeList) = RwFreeListCreateAndPreallocateSpace(
        sizeof(RpListedWorld), rpWORLDLISTFREELISTBLOCKSIZE, rpWORLDLISTFREELISTALIGNMENT,
        rpWORLDLISTFREELISTPREALLOCBLOCKS, &_rpWorldListFreeList, rwMEMHINTDUR_GLOBAL | rwID_WORLD);
    if (!RWWORLDGLOBAL(worldListFreeList))
    {
        _rpWorldPipelineClose();
        return NULL;
    }
    if (LibrwUseObjectStores())
    {
        worldStore = LibrwObjectsOpen(LIBRW_WORLD, worldTKList.sizeOfStruct);
        if (!worldStore)
        {
            RwFreeListDestroy(RWWORLDGLOBAL(worldListFreeList));
            RWWORLDGLOBAL(worldListFreeList) = NULL;
            _rpWorldPipelineClose();
            return NULL;
        }
    }

    rwLinkListInitialize(&RWWORLDGLOBAL(worldListHead));

    worldModule.numInstances++;

    return instance;
}

#include "attach_abi.h"
#include "registry.h"
void PortDescribeWorld(void)
{
    const LibrwModulePlan plan = {
        .engine = {
            {sizeof(rpMaterialGlobals), rwID_MATERIALMODULE, _rpMaterialOpen, _rpMaterialClose},
            {sizeof(rpMeshGlobals), rwID_MESHMODULE, _rpMeshOpen, _rpMeshClose},
            {sizeof(RwFreeList *), rwID_GEOMETRYMODULE, _rpGeometryOpen, _rpGeometryClose},
            {sizeof(rpClumpGlobals), rwID_CLUMPMODULE, _rpClumpOpen, _rpClumpClose},
            {sizeof(rpLightGlobals), rwID_LIGHTMODULE, _rpLightOpen, _rpLightClose},
            {0, rwID_SECTORMODULE, _rpSectorOpen, _rpSectorClose},
            {sizeof(rpWorldGlobals), rwID_WORLDMODULE, WorldOpen, WorldClose},
            {0, rwID_BINWORLDMODULE, _rpBinaryWorldOpen, _rpBinaryWorldClose}},
        .finish = {_rpWorldObjRegisterExtensions, _rpClumpRegisterExtensions},
    };
    LibrwDescribeModule(LIBRW_WORLD_MODULE, &plan);
}

#pragma GCC visibility pop
