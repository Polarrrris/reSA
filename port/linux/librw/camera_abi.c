#include "camera_abi.h"
#include "registry.h"
#include "engine_abi.h"
#include "host_objects.h"
#include <limits.h>
#include <stddef.h>

#define rwCAMERADEFAULTNEARPLANE 0.05f
#define rwCAMERADEFAULTFARPLANE 10.0f
#define rwCAMERADEFAULTFOGPLANE 5.0f
#define rwCAMERAZRANGEINSET 0.0001f

static RwPluginRegistry plugins = {sizeof(RwCamera), sizeof(RwCamera)};
static LibrwObjectStore *store;
static RwFreeList *pool;
static RwLinkList pooled;
static RwInt32 blockSize = 4, preallocate = 1;
static RwBool closing;

CAMERA_ABI void RwCameraSetFreeListCreateParams(RwInt32 count, RwInt32 blocks)
{
    blockSize = count;
    preallocate = blocks;
}

static void *openCameras(void *instance, RwInt32 offset, RwInt32 size)
{
    RwInt32 bytes = plugins.sizeOfStruct;
    if (bytes < (RwInt32)sizeof(RwCamera) || bytes > INT_MAX - (RwInt32)sizeof(RwLLLink)) return NULL;
    if (LibrwUseObjectStores()) {
        store = LibrwObjectsOpen(LIBRW_CAMERA, bytes);
        if (!store) return NULL;
    } else {
        pool = RwFreeListCreateAndPreallocateSpace(bytes + sizeof(RwLLLink), blockSize, sizeof(void *),
                                                  preallocate, NULL, rwMEMHINTDUR_GLOBAL | rwID_CAMERA);
        if (!pool) return NULL;
        rwLinkListInitialize(&pooled);
    }
    return instance;
}

static void destroyCamera(void *camera, void *unused) { RwCameraDestroy(camera); }
static void *closeCameras(void *instance, RwInt32 offset, RwInt32 size)
{
    closing = TRUE;
    LibrwCameraStopView();
    if (store) {
        LibrwObjectsClose(store, destroyCamera);
        store = NULL;
    } else {
        while (!rwLinkListEmpty(&pooled)) {
            RwLLLink *first = rwLinkListGetFirstLLLink(&pooled);
            RwCameraDestroy((RwCamera *)(first + 1));
        }
        RwFreeListDestroy(pool);
        pool = NULL;
    }
    closing = FALSE;
    return instance;
}

RwBool LibrwRegisterCameras(void)
{
    return RwEngineRegisterPlugin(0, rwID_CAMERAMODULE, openCameras, closeCameras) >= 0;
}

/* The direct-malloc path has no pool walk. Keep tracking outside plugin bytes. */
static RwCamera *allocateCamera(void)
{
    if (closing) return NULL;
    if (store) return LibrwObjectNew(store);
    if (!pool) return NULL;
    RwLLLink *link = RwFreeListAlloc(pool, rwMEMHINTDUR_EVENT | rwID_CAMERA);
    if (!link) return NULL;
    rwLinkListAddLLLink(&pooled, link);
    return (RwCamera *)(link + 1);
}

static void releaseCamera(RwCamera *camera)
{
    if (store) LibrwObjectFree(store, camera);
    else {
        RwLLLink *link = (RwLLLink *)camera - 1;
        rwLinkListRemoveLLLink(link);
        RwFreeListFree(pool, link);
    }
}

static RwObjectHasFrame *syncCamera(RwObjectHasFrame *object)
{
    RwCamera *camera = (RwCamera *)object;
    const RwMatrix *ltm = &RwCameraGetFrame(camera)->ltm;
    LibrwCameraProjection(camera, ltm);
    LibrwCameraSyncWorld(camera, &ltm->pos);
    return object;
}

static RwCamera *beginCamera(RwCamera *camera)
{
    RwUInt32 frame = RWSRCGLOBAL(renderFrame);
    void *world = RWSRCGLOBAL(curWorld);
    if (RWSRCGLOBAL(curCamera)) return NULL;
    RWSRCGLOBAL(curCamera) = camera;
    if (RwCameraGetPluginOffset(rwID_WORLDOBJMODULE) >= 0) {
        RWSRCGLOBAL(curWorld) = RwCameraGetWorld(camera);
        ++RWSRCGLOBAL(renderFrame);
    }
    _rwFrameSyncDirty();
    if (LibrwCameraStartView(camera)) return camera;
    RWSRCGLOBAL(renderFrame) = frame;
    RWSRCGLOBAL(curCamera) = NULL;
    RWSRCGLOBAL(curWorld) = world;
    return NULL;
}

static RwCamera *endCamera(RwCamera *camera)
{
    if (!LibrwCameraFinishView(camera)) return NULL;
    RWSRCGLOBAL(curCamera) = NULL;
    RWSRCGLOBAL(curWorld) = NULL;
    return camera;
}

static RwCamera *CameraUpdateZShiftScale(RwCamera *camera)
{
    RwReal zOutInf, zOutSup;
    RwReal zInInf, zInSup;

    zOutInf = RwIm2DGetNearScreenZ();
    zOutSup = RwIm2DGetFarScreenZ();

    /* libGTASA's rows have both planes loaded in each arm and the divisors bracketed (#459) */
    switch (camera->projectionType)
    {
        case rwPARALLEL:
            {
                zInSup = camera->farPlane;
                zInInf = camera->nearPlane;
                break;
            }
        default:
            {
                zInSup = ((RwReal)1) / (camera->farPlane);
                zInInf = ((RwReal)1) / (camera->nearPlane);
                break;
            }
    }

    {
        RwReal zScale, zShift;
        RwSplitBits zInWid;
        RwReal zOutWid;
        /* keep the depth range a little inside the device's near and far screen Z */
        const RwReal zDelta = (zOutSup - zOutInf) * rwCAMERAZRANGEINSET;

        zOutSup -= zDelta;
        zOutInf += zDelta;

        zOutWid = zOutSup - zOutInf;

        zInWid.nReal = zInSup - zInInf;

        zScale = zOutWid / zInWid.nReal;
        zShift = 0.5f * ((zOutSup + zOutInf) - (zScale * (zInSup + zInInf)));

        camera->zScale = zScale;
        camera->zShift = zShift;
    }

    return camera;
}

CAMERA_ABI RwCamera *RwCameraEndUpdate(RwCamera *camera)
{
    RwCamera *result;

    result = camera->endUpdate(camera);

    return result;
}

CAMERA_ABI RwCamera *RwCameraBeginUpdate(RwCamera *camera)
{
    return camera->beginUpdate(camera);
}

CAMERA_ABI RwCamera *RwCameraSetViewOffset(RwCamera *camera, const RwV2d *offset)
{
    RwFrame *frame;

    camera->viewOffset = *offset;

    frame = RwCameraGetFrame(camera);
    if (frame)
    {
        RwFrameUpdateObjects(frame);
    }

    return camera;
}

CAMERA_ABI RwCamera *RwCameraSetNearClipPlane(RwCamera *camera, RwReal nearClip)
{
    RwFrame *frame;

    camera->nearPlane = nearClip;

    CameraUpdateZShiftScale(camera);

    frame = RwCameraGetFrame(camera);
    if (frame)
    {
        RwFrameUpdateObjects(frame);
    }

    return camera;
}

CAMERA_ABI RwCamera *RwCameraSetFarClipPlane(RwCamera *camera, RwReal farClip)
{
    RwFrame *frame;

    camera->farPlane = farClip;

    CameraUpdateZShiftScale(camera);

    frame = RwCameraGetFrame(camera);
    if (frame)
    {
        RwFrameUpdateObjects(frame);
    }

    return camera;
}

CAMERA_ABI RwFrustumTestResult RwCameraFrustumTestSphere(const RwCamera *camera, const RwSphere *sphere)
{
    const RwFrustumPlane *frustumPlane;
    RwInt32 numPlanes;
    RwFrustumTestResult result;

    result = rwSPHEREINSIDE;
    frustumPlane = camera->frustumPlanes;
    numPlanes = (RwInt32)(sizeof(camera->frustumPlanes) / sizeof(camera->frustumPlanes[0]));

    while (numPlanes--)
    {
        RwReal nDot;

        nDot = RwV3dDotProduct(&sphere->center, &frustumPlane->plane.normal);
        nDot -= frustumPlane->plane.distance;

        if (nDot > sphere->radius)
        {
            return rwSPHEREOUTSIDE;
        }

        if (nDot > -sphere->radius)
        {
            result = rwSPHEREBOUNDARY;
        }

        frustumPlane++;
    }

    return result;
}

CAMERA_ABI RwCamera *RwCameraSetProjection(RwCamera *camera, RwCameraProjection projection)
{
    /* the original tests the range (test, jle, cmp 2, jg), where Android has == rwPERSPECTIVE || == rwPARALLEL */
    if ((projection > rwNACAMERAPROJECTION) && (projection <= rwPARALLEL))
    {
        RwFrame *frame;

        camera->projectionType = projection;

        frame = RwCameraGetFrame(camera);
        if (frame)
        {
            RwFrameUpdateObjects(frame);
        }

        CameraUpdateZShiftScale(camera);

        return camera;
    }

    RwError error = {rwID_COREPLUGIN, E_RW_BADPARAM};
    RwErrorSet(&error);
    return NULL;
}

CAMERA_ABI RwCamera *RwCameraSetViewWindow(RwCamera *camera, const RwV2d *viewWindow)
{
    RwFrame *frame;

    /* PC has no Android's check for a zero view window here */
    camera->viewWindow = *viewWindow;
    camera->recipViewWindow.x = 1.0f / camera->viewWindow.x;
    camera->recipViewWindow.y = 1.0f / camera->viewWindow.y;

    frame = RwCameraGetFrame(camera);
    if (frame)
    {
        RwFrameUpdateObjects(frame);
    }

    return camera;
}

CAMERA_ABI RwCamera *RwCameraClear(RwCamera *camera, RwRGBA *color, RwInt32 clearMode)
{
    return LibrwCameraClearView(camera, color, clearMode) ? camera : NULL;
}

CAMERA_ABI RwCamera *RwCameraShowRaster(RwCamera *camera, void *dev, RwUInt32 flags)
{
    return RwRasterShowRaster(camera->frameBuffer, dev, flags) ? camera : NULL;
}

CAMERA_ABI RwBool RwCameraDestroy(RwCamera *camera)
{
    if (RWSRCGLOBAL(curCamera) == camera) {
        RwCameraEndUpdate(camera);
        LibrwCameraStopView();
        RWSRCGLOBAL(curCamera) = NULL;
        RWSRCGLOBAL(curWorld) = NULL;
    }
    LibrwRegistryDestroy(&plugins, camera);
    _rwObjectHasFrameReleaseFrame(camera);
    releaseCamera(camera);
    return TRUE;
}

CAMERA_ABI RwCamera *RwCameraCreate(void)
{
    RwCamera *camera;

    camera = allocateCamera();
    if (!camera)
    {
        return NULL;
    }

    rwObjectHasFrameInitialize(camera, rwCAMERA, 0, syncCamera);

    camera->beginUpdate = beginCamera;
    camera->endUpdate = endCamera;

    camera->viewWindow.x = camera->viewWindow.y = 1.0f;
    camera->recipViewWindow.x = camera->recipViewWindow.y = 1.0f;

    camera->viewOffset.x = camera->viewOffset.y = 0.0f;
    camera->nearPlane = rwCAMERADEFAULTNEARPLANE;
    camera->farPlane = rwCAMERADEFAULTFARPLANE;
    camera->fogPlane = rwCAMERADEFAULTFOGPLANE;

    camera->frameBuffer = NULL;
    camera->zBuffer = NULL;

    camera->projectionType = rwPERSPECTIVE;
    CameraUpdateZShiftScale(camera);

    camera->viewMatrix.flags = 0;

    if (!LibrwRegistryInit(&plugins, camera)) {
        /* Registry init has already unwound the constructed plugin prefix. */
        _rwObjectHasFrameReleaseFrame(camera);
        releaseCamera(camera);
        return NULL;
    }

    return camera;
}

CAMERA_ABI RwCamera *RwCameraClone(RwCamera *camera)
{
    RwCamera *oldCamera = camera;
    RwCamera *newCamera;

    newCamera = RwCameraCreate();
    if (!newCamera)
    {
        return NULL;
    }

    RwCameraSetFrame(newCamera, RwCameraGetFrame(oldCamera));

    newCamera->beginUpdate = oldCamera->beginUpdate;
    newCamera->endUpdate = oldCamera->endUpdate;

    newCamera->viewWindow.x = oldCamera->viewWindow.x;
    newCamera->viewWindow.y = oldCamera->viewWindow.y;

    newCamera->recipViewWindow.x = oldCamera->recipViewWindow.x;
    newCamera->recipViewWindow.y = oldCamera->recipViewWindow.y;

    newCamera->viewOffset.x = oldCamera->viewOffset.x;
    newCamera->viewOffset.y = oldCamera->viewOffset.y;

    newCamera->nearPlane = oldCamera->nearPlane;
    newCamera->farPlane = oldCamera->farPlane;
    newCamera->fogPlane = oldCamera->fogPlane;

    newCamera->frameBuffer = oldCamera->frameBuffer;
    newCamera->zBuffer = oldCamera->zBuffer;

    newCamera->projectionType = oldCamera->projectionType;

    CameraUpdateZShiftScale(newCamera);

    for (RwPluginRegEntry *e = plugins.firstRegEntry; e; e = e->nextRegEntry) {
        if (e->copyCB && !e->copyCB(newCamera, oldCamera, e->offset, e->size)) {
            RwCameraDestroy(newCamera);
            return NULL;
        }
    }

    return newCamera;
}

CAMERA_ABI RwInt32 RwCameraRegisterPlugin(RwInt32 bytes, RwUInt32 id, RwPluginObjectConstructor init,
                                         RwPluginObjectDestructor fini, RwPluginObjectCopy copy)
{
    return _rwPluginRegistryAddPlugin(&plugins, bytes, id, init, fini, copy);
}

CAMERA_ABI RwInt32 RwCameraGetPluginOffset(RwUInt32 id)
{
    return _rwPluginRegistryGetPluginOffset(&plugins, id);
}

CAMERA_ABI RwBool RwCameraValidatePlugins(const RwCamera *camera) { return TRUE; }

CAMERA_ABI RwInt32 RwCameraRegisterPluginStream(RwUInt32 id, RwPluginDataChunkReadCallBack read,
    RwPluginDataChunkWriteCallBack write, RwPluginDataChunkGetSizeCallBack size)
{
    return _rwPluginRegistryAddPluginStream(&plugins, id, read, write, size);
}

CAMERA_ABI RwInt32 RwCameraSetStreamAlwaysCallBack(RwUInt32 id, RwPluginDataChunkAlwaysCallBack cb)
{
    return _rwPluginRegistryAddPlgnStrmlwysCB(&plugins, id, cb);
}

/* Fixed-width little-endian floats on both Linux targets. */
CAMERA_ABI RwUInt32 RwCameraStreamGetSize(const RwCamera *camera)
{
    RwInt32 bytes = _rwPluginRegistryGetSize(&plugins, camera);
    return bytes < 0 ? 0 : sizeof(rwStreamCamera) + 2 * rwCHUNKHEADERSIZE + bytes;
}

CAMERA_ABI const RwCamera *RwCameraStreamWrite(const RwCamera *camera, RwStream *stream)
{
    rwStreamCamera record = {camera->viewWindow, camera->viewOffset, camera->nearPlane,
                             camera->farPlane, camera->fogPlane, camera->projectionType};
    RwUInt32 bytes = RwCameraStreamGetSize(camera);
    if (!bytes || !RwStreamWriteChunkHeader(stream, rwID_CAMERA, bytes) ||
        !RwStreamWriteChunkHeader(stream, rwID_STRUCT, sizeof(record)) ||
        !RwStreamWrite(stream, &record, sizeof(record)) ||
        !_rwPluginRegistryWriteDataChunks(&plugins, stream, camera)) return NULL;
    return camera;
}

CAMERA_ABI RwCameraChunkInfo *RwCameraChunkInfoRead(RwStream *stream, RwCameraChunkInfo *info, RwInt32 *bytes)
{
    RwUInt32 length, version;
    if (!RwStreamFindChunk(stream, rwID_STRUCT, &length, &version)) return NULL;
    if (version < rwLIBRARYBASEVERSION || version > rwLIBRARYCURRENTVERSION) {
        RwError error = {rwID_COREPLUGIN, E_RW_BADVERSION};
        RwErrorSet(&error);
        return NULL;
    }
    if (length < sizeof(*info) || length > INT_MAX - rwCHUNKHEADERSIZE ||
        RwStreamRead(stream, info, sizeof(*info)) != sizeof(*info) ||
        (length > sizeof(*info) && !RwStreamSkip(stream, length - sizeof(*info)))) return NULL;
    if (bytes) *bytes = length + rwCHUNKHEADERSIZE;
    return info;
}

CAMERA_ABI RwCamera *RwCameraStreamRead(RwStream *stream)
{
    rwStreamCamera record;
    if (!RwCameraChunkInfoRead(stream, &record, NULL) ||
        (record.projection != rwPERSPECTIVE && record.projection != rwPARALLEL)) return NULL;
    RwCamera *camera = RwCameraCreate();
    if (!camera) return NULL;
    if (!_rwPluginRegistryReadDataChunks(&plugins, stream, camera)) {
        RwCameraDestroy(camera);
        return NULL;
    }
    RwCameraSetViewWindow(camera, &record.viewWindow);
    camera->viewOffset = record.viewOffset;
    camera->nearPlane = record.nearPlane;
    camera->farPlane = record.farPlane;
    camera->fogPlane = record.fogPlane;
    return RwCameraSetProjection(camera, (RwCameraProjection)record.projection);
}
