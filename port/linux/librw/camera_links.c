#include "camera_abi.h"
#include <limits.h>
#include <stddef.h>

/* Camera plugins own the two associations independently. The world borrows
 * cameras, whereas clump destruction visits and releases its cameras. */
typedef struct {
    RpClump *owner;
    RwLLLink link;
} ClumpLink;

typedef struct WorldView {
    RpWorld *world;
    RpWorldSector **sectors;
    RwInt32 count, capacity;
    struct WorldView *next, **previous;
} WorldView;
static WorldView *attached;

static ClumpLink *clumpLink(const RwCamera *camera)
{
    RwInt32 offset = RwCameraGetPluginOffset(rwID_CLUMP);
    return offset < 0 ? NULL : RWPLUGINOFFSET(ClumpLink, camera, offset);
}
static WorldView *worldView(const RwCamera *camera)
{
    RwInt32 offset = RwCameraGetPluginOffset(rwID_WORLDOBJMODULE);
    return offset < 0 ? NULL : RWPLUGINOFFSET(WorldView, camera, offset);
}
static void *initClump(void *object, RwInt32 offset, RwInt32 size)
{
    *RWPLUGINOFFSET(ClumpLink, object, offset) = (ClumpLink){0};
    return object;
}
static void *releaseClump(void *object, RwInt32 offset, RwInt32 size)
{
    ClumpLink *link = RWPLUGINOFFSET(ClumpLink, object, offset);
    if (link->owner) RpClumpRemoveCamera(link->owner, object);
    return object;
}
RwBool LibrwRegisterClumpCameras(void)
{
    return RwCameraRegisterPlugin(sizeof(ClumpLink), rwID_CLUMP, initClump, releaseClump, NULL) >= 0;
}
CAMERA_ABI RpClump *RwCameraGetClump(const RwCamera *camera)
{
    ClumpLink *link = clumpLink(camera);
    return link ? link->owner : NULL;
}
CAMERA_ABI RpClump *RpClumpAddCamera(RpClump *clump, RwCamera *camera)
{
    ClumpLink *link = clumpLink(camera);
    if (!link || !clump || link->owner) return NULL;
    rwLinkListAddLLLink(&clump->cameraList, &link->link);
    link->owner = clump;
    return clump;
}
CAMERA_ABI RpClump *RpClumpRemoveCamera(RpClump *clump, RwCamera *camera)
{
    ClumpLink *link = clumpLink(camera);
    if (!link || !clump || link->owner != clump) return NULL;
    rwLinkListRemoveLLLink(&link->link);
    *link = (ClumpLink){0};
    return clump;
}
CAMERA_ABI RwInt32 RpClumpGetNumCameras(RpClump *clump)
{
    RwLLLink *end = &clump->cameraList.link;
    RwInt32 count = 0;
    for (RwLLLink *link = end->next; link != end; link = link->next) ++count;
    return count;
}
void LibrwDestroyClumpCameras(RpClump *clump)
{
    RwInt32 offset = RwCameraGetPluginOffset(rwID_CLUMP);
    if (offset < 0) return;
    while (!rwLinkListEmpty(&clump->cameraList)) {
        ClumpLink *member = rwLLLinkGetData(clump->cameraList.link.next, ClumpLink, link);
        RwCamera *camera = (RwCamera *)((RwUInt8 *)member - offset);
        RpClumpRemoveCamera(clump, camera);
        RwCameraDestroy(camera);
    }
}
CAMERA_ABI RpClump *RpClumpForAllCameras(RpClump *clump, RwCameraCallBack visit, void *data)
{
    RwInt32 offset = RwCameraGetPluginOffset(rwID_CLUMP);
    if (offset < 0) return clump;
    RwLLLink *end = &clump->cameraList.link;
    for (RwLLLink *link = end->next; link != end;) {
        ClumpLink *member = rwLLLinkGetData(link, ClumpLink, link);
        link = link->next;
        if (!visit((RwCamera *)((RwUInt8 *)member - offset), data)) break;
    }
    return clump;
}

static void detach(WorldView *view)
{
    if (view->previous) *view->previous = view->next;
    if (view->next) view->next->previous = view->previous;
    view->previous = NULL;
    view->next = NULL;
    view->world = NULL;
    view->count = 0;
}
void LibrwCameraForgetWorld(RpWorld *world)
{
    for (WorldView *view = attached, *next; view; view = next) {
        next = view->next;
        if (view->world == world) detach(view);
    }
    if (RWSRCGLOBAL(curWorld) == world) RWSRCGLOBAL(curWorld) = NULL;
}
static void *initView(void *object, RwInt32 offset, RwInt32 size)
{
    *RWPLUGINOFFSET(WorldView, object, offset) = (WorldView){0};
    return object;
}
static void *copyView(void *dst, const void *src, RwInt32 offset, RwInt32 size)
{
    const WorldView *view = RWPLUGINOFFSET(WorldView, src, offset);
    if (view->world && !RpWorldAddCamera(view->world, dst)) return NULL;
    return dst;
}
static void *releaseView(void *object, RwInt32 offset, RwInt32 size)
{
    WorldView *view = RWPLUGINOFFSET(WorldView, object, offset);
    detach(view);
    if (view->sectors) RwFree(view->sectors);
    return object;
}
RwBool LibrwRegisterWorldCameras(void)
{
    return RwCameraRegisterPlugin(sizeof(WorldView), rwID_WORLDOBJMODULE, initView, releaseView, copyView) >= 0;
}
CAMERA_ABI RpWorld *RpWorldAddCamera(RpWorld *world, RwCamera *camera)
{
    WorldView *view = worldView(camera);
    if (!view || !world) return NULL;
    detach(view);
    view->world = world;
    view->previous = &attached;
    view->next = attached;
    if (attached) attached->previous = &view->next;
    attached = view;
    RwFrame *frame = RwCameraGetFrame(camera);
    if (frame) RwFrameUpdateObjects(frame);
    return world;
}
CAMERA_ABI RpWorld *RpWorldRemoveCamera(RpWorld *world, RwCamera *camera)
{
    WorldView *view = worldView(camera);
    if (!view || !world || view->world != world) return NULL;
    detach(view);
    return world;
}
CAMERA_ABI RpWorld *RwCameraGetWorld(const RwCamera *camera)
{
    WorldView *view = worldView(camera);
    return view ? view->world : NULL;
}
RwInt32 LibrwCameraSectors(RwCamera *camera, RpWorldSector ***sectors)
{
    WorldView *view = worldView(camera);
    *sectors = view ? view->sectors : NULL;
    return view ? view->count : 0;
}
CAMERA_ABI RwCamera *RwCameraForAllSectorsInFrustum(RwCamera *camera, RpWorldSectorCallBack visit, void *data)
{
    WorldView *view = worldView(camera);
    for (int i = 0; view && i < view->count; ++i)
        if (!visit(view->sectors[i], data)) break;
    return camera;
}

static RwBool append(WorldView *view, RpWorldSector *sector)
{
    if (view->count == view->capacity) {
        if (view->capacity > (int)(INT_MAX / sizeof(*view->sectors)) - 50) return FALSE;
        RwUInt32 bytes = (view->capacity + 50) * sizeof(*view->sectors);
        RwUInt32 hint = rwMEMHINTFLAG_RESIZABLE | rwMEMHINTDUR_EVENT | rwID_WORLDMODULE;
        void *p = view->sectors ? RwRealloc(view->sectors, bytes, hint) : RwMalloc(bytes, hint);
        if (!p) return FALSE;
        view->sectors = p;
        view->capacity += 50;
    }
    view->sectors[view->count++] = sector;
    return TRUE;
}
static RwBool visible(const RwCamera *camera, const RwBBox *box)
{
    for (int i = 0; i < 6; ++i) {
        const RwFrustumPlane *p = &camera->frustumPlanes[i];
        RwV3d v = {p->closestX ? box->inf.x : box->sup.x,
                   p->closestY ? box->inf.y : box->sup.y,
                   p->closestZ ? box->inf.z : box->sup.z};
        if (RwV3dDotProduct(&v, &p->plane.normal) > p->plane.distance) return FALSE;
    }
    return TRUE;
}
void LibrwCameraSyncWorld(RwCamera *camera, const RwV3d *eye)
{
    WorldView *view = worldView(camera);
    if (!view || !view->world) return;
    RpWorld *world = view->world;
    RwBool reverse = world->renderOrder == rpWORLDRENDERBACK2FRONT;
    RpSector *stack[rpWORLDMAXBSPDEPTH], *node = world->rootSector;
    int pending = 0;
    RwError error = {rwID_WORLDPLUGIN, E_RW_BADPARAM};
    view->count = 0;
    while (node) {
        if (node->type < 0) {
            RpWorldSector *sector = (RpWorldSector *)node;
            if (visible(camera, &sector->boundingBox) && !append(view, sector)) {
                error.errorCode = E_RW_NOMEM;
                goto fail;
            }
            node = pending ? stack[--pending] : NULL;
            continue;
        }
        RpPlaneSector *split = (RpPlaneSector *)node;
        int axis = split->type;
        if (axis != 0 && axis != 4 && axis != 8) goto fail;
        RwBool left = GETCOORD(camera->frustumBoundBox.inf, axis) < split->leftValue;
        RwBool right = GETCOORD(camera->frustumBoundBox.sup, axis) > split->rightValue;
        if (left && right) {
            if (pending == rpWORLDMAXBSPDEPTH) goto fail;
            left = (GETCOORD(*eye, axis) > split->value) == reverse;
            stack[pending++] = left ? split->rightSubTree : split->leftSubTree;
        }
        node = left ? split->leftSubTree : split->rightSubTree;
    }
    RwStandardFunc hint = RWSRCGLOBAL(stdFunc[rwSTANDARDHINTRENDERF2B]);
    if (hint) hint(NULL, NULL, world->renderOrder == rpWORLDRENDERFRONT2BACK);
    return;
fail:
    view->count = 0;
    RwErrorSet(&error);
}
