#include "camera_abi.h"
#include "device_abi.h"
#include "engine_abi.h"
#include "framelist_abi.h"
#include "raster_abi.h"
#include "RenderWare/src/plcore/bastream.h"
#include <assert.h>
#include <math.h>
#include <string.h>

static int live, reject, calls, resets, clears;
static RQRenderTarget *selected, *texture;
static RwCamera *current;
static RQRenderTarget *target(void) { return selected; }
static void selectTarget(RQRenderTarget *rt, RwInt32 w, RwInt32 h)
{
    if (w || h) assert(w == 8 && h == 4 && rt == texture);
    selected = rt;
}
static void receive(const LibrwView *view)
{
    assert(RwCameraGetCurrentCamera() == current && selected == texture);
    assert(RWSRCGLOBAL(curWorld) == RwCameraGetWorld(current));
    assert(view->shiftX == 0.125f && view->shiftY == -0.25f && view->inverted);
    assert(view->view[0] == -1 && view->view[5] == 1 && view->view[10] == -1);
    assert(view->projection[0] == 0.5f && view->projection[5] == 1);
    const RwReal *p = view->projection;
    assert(p[8] == -0.125f && p[9] == 0.25f);
    assert(p[11] == (current->projectionType == rwPARALLEL ? 0 : -1));
    for (int i = 0; i < 2; ++i) {
        RwReal z = i ? -current->farPlane : -current->nearPlane;
        RwReal depth = (p[10] * z + p[14]) / (p[11] * z + p[15]);
        assert(fabsf(depth - (i ? 1 : -1)) < 1e-5f);
    }
    ++calls;
}
static void reset(void) { assert(!selected); ++resets; }
static void clear(const RwRGBA *color, RwInt32 mask, const RwRect *clip)
{
    assert(selected == texture && mask == rwCAMERACLEARIMAGE && color->red == 47);
    if (clip) assert(clip->x == 1 && clip->y == 2 && clip->w == 3 && clip->h == 1);
    clears += clip ? 2 : 1;
}
LibrwCameraBackend testCameraBackend(void)
{
    return (LibrwCameraBackend){target, selectTarget, receive, reset, clear};
}
static void *init(void *obj, RwInt32 offset, RwInt32 size) { ++live; return obj; }
static void *fini(void *obj, RwInt32 offset, RwInt32 size) { assert(live); --live; return obj; }
static void *check(void *obj, RwInt32 offset, RwInt32 size) { return reject == 1 ? NULL : obj; }
static void *copy(void *dst, const void *src, RwInt32 offset, RwInt32 size) { return reject == 2 ? NULL : dst; }
static RwBool always(void *obj, RwInt32 offset, RwInt32 size) { return reject != 3; }
static RwBool attach(void)
{
    return LibrwRegisterFrames(NULL) &&
        RwEngineRegisterPlugin(sizeof(rwStreamGlobals), rwID_STREAMMODULE, _rwStreamModuleOpen, _rwStreamModuleClose) >= 0 &&
        LibrwRegisterCameras() && LibrwRegisterRasters();
}
static void *noFile(const char *name, const char *mode) { return NULL; }
static RwBool gammaSet(RwReal gamma) { return TRUE; }

static void streams(RwCamera *camera)
{
    RwStream *s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMWRITE, NULL);
    RwMemory memory;
    assert(s && RwCameraStreamWrite(camera, s) && RwStreamClose(s, &memory));
    assert(memory.length == rwCHUNKHEADERSIZE + RwCameraStreamGetSize(camera));
    RwUInt32 *length = (RwUInt32 *)(memory.start + rwCHUNKHEADERSIZE + 4);
    for (int pass = 0; pass < 6; ++pass) {
        RwMemory data = memory;
        reject = pass == 1 ? 3 : 0;
        if (pass == 2) --data.length;
        *length = pass == 3 ? 31 : pass == 4 ? 4096 : pass == 5 ? 0xffffffffu : 32;
        s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &data);
        assert(s && RwStreamFindChunk(s, rwID_CAMERA, NULL, NULL));
        RwCamera *result = RwCameraStreamRead(s);
        if (!pass) {
            assert(result && result->projectionType == camera->projectionType && live == 2);
            assert(result->viewOffset.y == -0.25f && result->recipViewWindow.x == 0.5f);
            assert(result->nearPlane == 1 && result->farPlane == 9 && RwCameraDestroy(result));
        } else assert(!result);
        assert(RwStreamClose(s, NULL) && live == 1);
    }
    RwFree(memory.start);
}

static void cycle(void)
{
    reject = 1;
    assert(!RwCameraCreate() && !live);
    reject = 0;
    RwCamera *camera = RwCameraCreate();
    RwFrame *frame = RwFrameCreate();
    assert(camera && frame && !RwCameraBeginUpdate(camera) && !RwCameraGetCurrentCamera());
    RwCameraSetFrame(camera, frame);
    RwCameraSetNearClipPlane(camera, 1);
    RwCameraSetFarClipPlane(camera, 9);
    RwCameraSetViewWindow(camera, &(RwV2d){2, 1});
    RwCameraSetViewOffset(camera, &(RwV2d){0.25f, -0.25f});
    assert(!RwCameraSetProjection(camera, rwNACAMERAPROJECTION));
    RwRaster *rt = RwRasterCreate(8, 4, 0, rwRASTERTYPECAMERATEXTURE);
    assert(rt && (texture = LibrwRasterData(rt)->rt));
    camera->frameBuffer = rt;
    RpWorldSector a = {.type = -1, .boundingBox = {.inf = {-1,-1,2}, .sup = {1,1,3}}}, b = a;
    RpPlaneSector split = {.type = 0, .leftSubTree = (RpSector *)&a, .rightSubTree = (RpSector *)&b};
    RpWorld world = {.rootSector = (RpSector *)&split, .renderOrder = rpWORLDRENDERFRONT2BACK};
    RpWorld other = {.rootSector = (RpSector *)&b};
    assert(RpWorldAddCamera(&world, camera));
    current = camera;
    RwRGBA color = {47};
    calls = resets = clears = 0;
    for (int type = rwPERSPECTIVE; type <= rwPARALLEL; ++type) {
        assert(RwCameraSetProjection(camera, (RwCameraProjection)type));
        assert(RwCameraClear(camera, &color, rwCAMERACLEARIMAGE) && !selected);
        assert(RwCameraBeginUpdate(camera) && !RwCameraBeginUpdate(camera));
        assert(selected == texture && !RwRasterDestroy(rt));
        assert(!RwCameraClear(camera, NULL, rwCAMERACLEARIMAGE));
        assert(camera->frustumCorners[0].z == 1 && camera->frustumCorners[4].z == 9);
        assert(camera->frustumCorners[4].x == (type == rwPARALLEL ? 4 : 20));
        assert(camera->frustumCorners[6].y == (type == rwPARALLEL ? 1 : -7));
        assert(RwCameraFrustumTestSphere(camera, &(RwSphere){{0,0,2}, 0.1f}) == rwSPHEREINSIDE);
        assert(RwCameraFrustumTestSphere(camera, &(RwSphere){{0,0,-2}, 0.1f}) == rwSPHEREOUTSIDE);
        assert(RwCameraEndUpdate(camera) && !selected && !RwCameraGetCurrentCamera() && !RWSRCGLOBAL(curWorld));
        streams(camera);
    }
    RwRaster *sub = RwRasterSubRaster(RwRasterCreate(0, 0, 0, 0), rt, &(RwRect){1,2,3,1});
    camera->frameBuffer = sub;
    assert(sub && RwCameraClear(camera, &color, rwCAMERACLEARIMAGE) && !selected && RwRasterDestroy(sub));
    camera->frameBuffer = rt;
    assert(calls == 2 && resets == 2 && clears == 4);
    RpClump clump = {0};
    rwLinkListInitialize(&clump.cameraList);
    assert(RpClumpAddCamera(&clump, camera) && !RpClumpAddCamera(&clump, camera));
    reject = 2;
    assert(!RwCameraClone(camera) && live == 1);
    reject = 0;
    RwCamera *clone = RwCameraClone(camera);
    assert(clone && live == 2 && RwCameraGetWorld(clone) == &world && !RwCameraGetClump(clone));
    assert(RwCameraGetFrame(clone) == frame && clone->frameBuffer == rt && _rwFrameSyncDirty());
    RpWorldSector **first, **second;
    assert(LibrwCameraSectors(camera, &first) == 2 && first[0] == &a && first[1] == &b);
    assert(LibrwCameraSectors(clone, &second) == 2 && first != second);
    assert(RpWorldAddCamera(&other, clone) && !LibrwCameraSectors(clone, &second));
    assert(!RpWorldRemoveCamera(&world, clone) && _rwFrameSyncDirty());
    assert(LibrwCameraSectors(clone, &second) == 1 && second[0] == &b);
    assert(RpWorldRemoveCamera(&other, clone) && !RwCameraGetWorld(clone));
    assert(RwCameraDestroy(camera) && rwLinkListEmpty(&clump.cameraList) && live == 1);
    current = clone;
    assert(RwCameraBeginUpdate(clone));
    /* Stop owns the outstanding update, plugin, sector allocation and frame. */
}
void cameraTests(void)
{
    for (int mode = 0; mode < 3; ++mode) {
        LibrwEngineHost host = {noFile, mode == 2, attach, gammaSet};
        LibrwBindEngine(&host);
        assert(RwEngineInit(NULL, mode == 1 ? rwENGINEINITNOFREELISTS : 0, 0));
        assert(LibrwRegisterClumpCameras() && LibrwRegisterWorldCameras());
        assert(RwCameraRegisterPlugin(4, 777, init, fini, copy) >= 0);
        assert(RwCameraRegisterPlugin(0, 778, check, NULL, NULL) >= 0);
        assert(RwCameraSetStreamAlwaysCallBack(777, always) >= 0);
        RwEngineOpenParams params = {0};
        assert(RwEngineOpen(&params));
        RWSRCGLOBAL(stdFunc[rwSTANDARDHINTRENDERF2B]) = NULL;
        for (int i = 0; i < 2; ++i) {
            assert(RwEngineStart());
            cycle();
            assert(RwEngineStop() && !live && !selected && resets == 3 && !RwCameraCreate());
        }
        assert(RwEngineClose() && RwEngineTerm() && RwCameraGetPluginOffset(777) == -1);
    }
}
