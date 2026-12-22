#include "engine_abi.h"
#include "attach_abi.h"
#include "camera_abi.h"
#include "images_abi.h"
#include "immediate_abi.h"
#include "raster_abi.h"
#include "resources_abi.h"
#include "textures_abi.h"
#include "RenderWare/src/plcore/baerr.h"
#include "RenderWare/src/plcore/bamatrix.h"
#include "RenderWare/src/plcore/bastream.h"
#include "RenderWare/src/plcore/bavector.h"
#include "RenderWare/src/pipe/p2/bapipe.h"
#include "device_abi.h"
#include "registry.h"
#include "services_abi.h"
#include "pools.h"
#include "RenderWare/src/plcore/batkreg.h"
#include <string.h>

/* This slot is the game ABI, not rw::engine. There is exactly one owner
 * across the executable, the renderer and the CPU reader. */
ENGINE_ABI void *RwEngineInstance;
static RwGlobals bootstrap;
static RwPluginRegistry engineTKList = {sizeof(RwGlobals), sizeof(RwGlobals)};
static RwUInt32 engineInstancesOpened;
static LibrwEngineHost host;
static RwError pending = {0, E_RW_NOERROR};

static LibrwDevice devicePlan;
static RwBool deviceActive;

RwBool LibrwUseObjectStores(void) { return host.nativePages; }

RwBool LibrwBindDevice(const LibrwDevice *device)
{
    if (engineInstancesOpened || bootstrap.engineStatus != rwENGINESTATUSIDLE ||
        (device && (!device->driver.fpSystem || !device->raster.createTarget ||
                    !device->raster.deleteTarget || !device->raster.deleteTexture ||
                    !device->raster.upload || !device->raster.readRow || !device->raster.restoreViewport))) return FALSE;
    devicePlan = device ? *device : (LibrwDevice){0};
    return TRUE;
}

RwDevice *_rwDeviceGetHandle(void)
{
    return deviceActive ? &devicePlan.driver : NULL;
}

const LibrwDevice *LibrwActiveDevice(void)
{
    return _rwDeviceGetHandle() ? &devicePlan : NULL;
}

void LibrwBindEngine(const LibrwEngineHost *services)
{
    if (!engineInstancesOpened && bootstrap.engineStatus == rwENGINESTATUSIDLE)
        host = services ? *services : (LibrwEngineHost){0};
}

ENGINE_ABI RwError *RwErrorSet(RwError *error)
{
    if (pending.errorCode == E_RW_NOERROR && !pending.pluginID) {
        pending = *error;
        if ((RwUInt32)pending.errorCode & 0x80000000u) pending.pluginID = 0;
    }
    return error;
}
ENGINE_ABI RwError *RwErrorGet(RwError *error)
{
    *error = pending;
    pending = (RwError){0, E_RW_NOERROR};
    return error;
}
static RwBool report(RwInt32 code)
{
    RwError error = {rwID_COREPLUGIN, code};
    RwErrorSet(&error);
    return FALSE;
}

ENGINE_ABI RwFileFunctions *RwOsGetFileInterface(void)
{
    return &RWSRCGLOBAL(fileFuncs);
}

static void *MallocWrapper(RwFreeList *fl, RwUInt32 hint)
{
    return RwMalloc(fl->entrySize, hint);
}

static RwFreeList *FreeWrapper(RwFreeList *fl, void *pData)
{
    RwFree(pData);

    return fl;
}

ENGINE_ABI RwBool _rwDeviceSystemRequest(RwDevice *device, RwInt32 requestID, void *pOut, void *pInOut, RwInt32 numIn)
{
    RwBool result;

    result = device->fpSystem(requestID, pOut, pInOut, numIn);
    if (!result)
    {
        /* requests the device doesn't handle: the defaults for a device with a single sub system */
        switch (requestID)
        {
        case rwDEVICESYSTEMGETNUMSUBSYSTEMS:
            *(RwInt32 *)pOut = 1;
            result = TRUE;
            break;

        case rwDEVICESYSTEMGETSUBSYSTEMINFO:
            result = (numIn == 0);
            if (result)
            {
                RwSubSystemInfo *subSystemInfo = (RwSubSystemInfo *)pOut;

                strcpy(subSystemInfo->name, "Only rendering sub system");
            }
            break;

        case rwDEVICESYSTEMGETCURRENTSUBSYSTEM:
            *(RwInt32 *)pOut = 0;
            result = TRUE;
            break;

        case rwDEVICESYSTEMSETSUBSYSTEM:
            result = (numIn == 0);
            break;

        case rwDEVICESYSTEMFINALIZESTART:
        case rwDEVICESYSTEMINITIATESTOP:
            result = TRUE;
            break;

        default:
            break;
        }

        if (!result)
        {
            report(E_RW_SYSTEMREQUEST);
        }
    }

    return result;
}

ENGINE_ABI RwUInt32 _rwGetNumEngineInstances(void)
{
    return engineInstancesOpened;
}

ENGINE_ABI RwUInt32 RwEngineGetVersion(void)
{
    return rwLIBRARYCURRENTVERSION;
}

ENGINE_ABI RwInt32 RwEngineRegisterPlugin(RwInt32 size, RwUInt32 pluginID, RwPluginObjectConstructor initCB,
                               RwPluginObjectDestructor termCB)
{
    RwInt32 plug;

    plug = _rwPluginRegistryAddPlugin(&engineTKList, size, pluginID, initCB, termCB, NULL);

    return plug;
}

ENGINE_ABI RwInt32 RwEngineGetPluginOffset(RwUInt32 pluginID)
{
    RwInt32 offset;

    RwPluginRegEntry *entry = LibrwRegistryFind(&engineTKList, pluginID);
    offset = entry ? entry->offset : -1;

    return offset;
}

ENGINE_ABI RwInt32 RwEngineGetNumSubSystems(void)
{
    RwInt32 numSubSystems = 1;

    /* PC's doesn't test the result, as Android's does */
    _rwDeviceSystemRequest(&RWSRCGLOBAL(dOpenDevice), rwDEVICESYSTEMGETNUMSUBSYSTEMS, &numSubSystems, NULL, 0);

    return numSubSystems;
}

/* Clearing the argument and returning it once is the SDK's own idiom, as HAnimOpen and UVAnimOpen write it; Android's
   returns NULL from the test, which cl 13 makes branchless (neg, sbb, and) */
ENGINE_ABI RwSubSystemInfo *RwEngineGetSubSystemInfo(RwSubSystemInfo *subSystemInfo, RwInt32 subSystemIndex)
{
    if (!_rwDeviceSystemRequest(&RWSRCGLOBAL(dOpenDevice), rwDEVICESYSTEMGETSUBSYSTEMINFO, subSystemInfo, NULL,
                                subSystemIndex))
    {
        subSystemInfo = NULL;
    }

    return subSystemInfo;
}

ENGINE_ABI RwInt32 RwEngineGetCurrentSubSystem(void)
{
    RwInt32 subSystemNumber;

    if (_rwDeviceSystemRequest(&RWSRCGLOBAL(dOpenDevice), rwDEVICESYSTEMGETCURRENTSUBSYSTEM, &subSystemNumber, NULL,
                                0))
    {
        return subSystemNumber;
    }

    return -1;
}

ENGINE_ABI RwBool RwEngineSetSubSystem(RwInt32 subSystemIndex)
{
    if (!_rwDeviceSystemRequest(&RWSRCGLOBAL(dOpenDevice), rwDEVICESYSTEMSETSUBSYSTEM, NULL, NULL, subSystemIndex))
    {
        return FALSE;
    }

    return TRUE;
}

ENGINE_ABI RwInt32 RwEngineGetNumVideoModes(void)
{
    RwInt32 numModes;

    if (_rwDeviceSystemRequest(&RWSRCGLOBAL(dOpenDevice), rwDEVICESYSTEMGETNUMMODES, &numModes, NULL, 0))
    {
        return numModes;
    }

    return -1;
}

/* The SDK's idiom, as RwEngineGetSubSystemInfo */
ENGINE_ABI RwVideoMode *RwEngineGetVideoModeInfo(RwVideoMode *modeinfo, RwInt32 modeIndex)
{
    if (!_rwDeviceSystemRequest(&RWSRCGLOBAL(dOpenDevice), rwDEVICESYSTEMGETMODEINFO, modeinfo, NULL, modeIndex))
    {
        modeinfo = NULL;
    }

    return modeinfo;
}

ENGINE_ABI RwInt32 RwEngineGetCurrentVideoMode(void)
{
    RwInt32 curMode;

    if (_rwDeviceSystemRequest(&RWSRCGLOBAL(dOpenDevice), rwDEVICESYSTEMGETMODE, &curMode, NULL, 0))
    {
        return curMode;
    }

    return -1;
}

ENGINE_ABI RwBool RwEngineSetVideoMode(RwInt32 modeIndex)
{
    if (!_rwDeviceSystemRequest(&RWSRCGLOBAL(dOpenDevice), rwDEVICESYSTEMUSEMODE, NULL, NULL, modeIndex))
    {
        return FALSE;
    }

    return TRUE;
}

ENGINE_ABI RwInt32 RwEngineGetTextureMemorySize(void)
{
    RwInt32 texMem;

    if (_rwDeviceSystemRequest(&RWSRCGLOBAL(dOpenDevice), rwDEVICESYSTEMGETTEXMEMSIZE, &texMem, NULL, 0))
    {
        return texMem;
    }

    return -1;
}

ENGINE_ABI RwInt32 RwEngineGetMaxTextureSize(void)
{
    RwInt32 maxTexSize;

    if (_rwDeviceSystemRequest(&RWSRCGLOBAL(dOpenDevice), rwDEVICESYSTEMGETMAXTEXTURESIZE, &maxTexSize, NULL, 0))
    {
        return maxTexSize;
    }

    return -1;
}

ENGINE_ABI RwBool RwEngineSetFocus(RwBool enable)
{
    if (!_rwDeviceSystemRequest(&RWSRCGLOBAL(dOpenDevice), rwDEVICESYSTEMFOCUS, NULL, NULL, enable))
    {
        return FALSE;
    }

    return TRUE;
}

ENGINE_ABI RwMetrics *RwEngineGetMetrics(void)
{
    return RWSRCGLOBAL(metrics);
}

static RwBool state(RwEngineStatus expected)
{
    return RwEngineInstance && RWSRCGLOBAL(engineStatus) == expected;
}

ENGINE_ABI RwBool RwEngineInit(const RwMemoryFunctions *memory, RwUInt32 flags, RwUInt32 arena)
{
    if (!host.openFile || !host.attachCore || !host.gamma || engineInstancesOpened || bootstrap.engineStatus != rwENGINESTATUSIDLE)
        return report(E_RW_BADENGINESTATE);
    RwEngineInstance = &bootstrap;
    pending = (RwError){0, E_RW_NOERROR};
    RwBool pools = !(flags & rwENGINEINITNOFREELISTS);
    bootstrap.memoryAlloc = pools ? LibrwPoolAlloc : MallocWrapper;
    bootstrap.memoryFree = pools ? LibrwPoolRelease : FreeWrapper;
    bootstrap.resArenaInitSize = arena;
    if (!LibrwServicesOpen(memory, host.openFile, pools, host.nativePages)) return FALSE;
    if (_rwPluginRegistryOpen()) {
        if (host.attachCore() && devicePlan.driver.fpSystem) {
            deviceActive = TRUE;
            bootstrap.engineStatus = rwENGINESTATUSINITED;
            return TRUE;
        }
        _rwPluginRegistryClose();
    }
    LibrwServicesClose();
    return FALSE;
}

static void restoreBootstrap(void)
{
    RwGlobals *instance = RwEngineInstance;
    bootstrap = *instance;
    RwEngineInstance = &bootstrap;
    RwFree(instance);
    bootstrap.engineStatus = rwENGINESTATUSINITED;
}

ENGINE_ABI RwBool RwEngineOpen(RwEngineOpenParams *params)
{
    if (!state(rwENGINESTATUSINITED)) return report(E_RW_BADENGINESTATE);
    if (!params) return report(E_RW_NULLP);
    RwDevice *device = _rwDeviceGetHandle();
    if (!device) return FALSE;
    RwGlobals *instance = RwMalloc(engineTKList.sizeOfStruct, rwMEMHINTDUR_GLOBAL);
    if (!instance) return report(E_RW_NOMEM);
    *instance = bootstrap;
    RwEngineInstance = instance;
    if (!_rwDeviceSystemRequest(device, rwDEVICESYSTEMREGISTER, &instance->dOpenDevice, &instance->memoryFuncs, 0) ||
        !_rwDeviceSystemRequest(device, rwDEVICESYSTEMOPEN, NULL, params, 0)) {
        restoreBootstrap();
        return FALSE;
    }
    _rwDeviceSystemRequest(device, rwDEVICESYSTEMSTANDARDS, instance->stdFunc, NULL,
                           sizeof(instance->stdFunc) / sizeof(*instance->stdFunc));
    ++engineInstancesOpened;
    instance->engineStatus = rwENGINESTATUSOPENED;
    return TRUE;
}

ENGINE_ABI RwBool RwEngineStart(void)
{
    if (!state(rwENGINESTATUSOPENED)) return report(E_RW_BADENGINESTATE);
    RwDevice *device = &RWSRCGLOBAL(dOpenDevice);
    if (!_rwDeviceSystemRequest(device, rwDEVICESYSTEMSTART, NULL, NULL, 0)) return FALSE;
    if (!LibrwRegistryInit(&engineTKList, RwEngineInstance)) {
        _rwDeviceSystemRequest(device, rwDEVICESYSTEMSTOP, NULL, NULL, 0);
        return FALSE;
    }
    host.gamma(device->gammaCorrection);
    _rwDeviceSystemRequest(device, rwDEVICESYSTEMFINALIZESTART, NULL, NULL, 0);
    RWSRCGLOBAL(engineStatus) = rwENGINESTATUSSTARTED;
    return TRUE;
}

ENGINE_ABI RwBool RwEngineStop(void)
{
    if (!state(rwENGINESTATUSSTARTED)) return report(E_RW_BADENGINESTATE);
    RwDevice *device = &RWSRCGLOBAL(dOpenDevice);
    _rwDeviceSystemRequest(device, rwDEVICESYSTEMINITIATESTOP, NULL, NULL, 0);
    LibrwRegistryDestroy(&engineTKList, RwEngineInstance);
    /* A failed device stop must not lead to a second plugin teardown. */
    RWSRCGLOBAL(engineStatus) = rwENGINESTATUSOPENED;
    return _rwDeviceSystemRequest(device, rwDEVICESYSTEMSTOP, NULL, NULL, 0);
}

ENGINE_ABI RwBool RwEngineClose(void)
{
    if (!state(rwENGINESTATUSOPENED)) return report(E_RW_BADENGINESTATE);
    if (!_rwDeviceSystemRequest(&RWSRCGLOBAL(dOpenDevice), rwDEVICESYSTEMCLOSE, NULL, NULL, 0)) return FALSE;
    restoreBootstrap();
    --engineInstancesOpened;
    return TRUE;
}

ENGINE_ABI RwBool RwEngineTerm(void)
{
    if (!state(rwENGINESTATUSINITED) || engineInstancesOpened) return FALSE;
    deviceActive = FALSE;
    _rwPluginRegistryClose();
    LibrwServicesClose();
    bootstrap.engineStatus = rwENGINESTATUSIDLE;
    return TRUE;
}

static LibrwFrameImport frameImport;

static RwBool attachGameCore(void)
{
    /* Preserve the engine offsets, including the unused color and chunk slots.
     * Never register later modules after an earlier registration fails. */
    return RwEngineRegisterPlugin(sizeof(rwErrorGlobals), rwID_ERRORMODULE, NULL, NULL) >= 0 &&
        RwEngineRegisterPlugin(sizeof(rwVectorGlobals), rwID_VECTORMODULE, _rwVectorOpen, _rwVectorClose) >= 0 &&
        RwEngineRegisterPlugin(0, rwID_COLORMODULE, NULL, NULL) >= 0 &&
        RwEngineRegisterPlugin(sizeof(rwMatrixGlobals), rwID_MATRIXMODULE, _rwMatrixOpen, _rwMatrixClose) >= 0 &&
        LibrwRegisterFrames(frameImport) &&
        RwEngineRegisterPlugin(sizeof(rwStreamGlobals), rwID_STREAMMODULE, _rwStreamModuleOpen, _rwStreamModuleClose) >= 0 &&
        LibrwRegisterCameras() && LibrwRegisterImages() && LibrwRegisterRasters() && LibrwRegisterTextures() &&
        RwEngineRegisterPlugin(sizeof(rwPipeGlobals), rwID_PIPEMODULE, _rwRenderPipelineOpen, _rwRenderPipelineClose) >= 0 &&
        RwEngineRegisterPlugin(sizeof(RwFreeList *), rwID_CHUNKGROUPMODULE, NULL, NULL) >= 0 &&
        RwEngineRegisterPlugin(sizeof(rwImmediGlobals), rwID_IMMEDIATEMODULE, _rwIm3DOpen, _rwIm3DClose) >= 0 &&
        RwEngineRegisterPlugin(sizeof(rwResourcesGlobals), rwID_RESOURCESMODULE, _rwResourcesOpen, _rwResourcesClose) >= 0;
}

RwBool LibrwBindGameEngine(rwFnFopen openFile, RwBool pages, LibrwFrameImport import)
{
    if (!openFile || engineInstancesOpened || bootstrap.engineStatus != rwENGINESTATUSIDLE) return FALSE;
    frameImport = import;
    host = (LibrwEngineHost){openFile, pages, attachGameCore, RwImageSetGamma};
    PortDescribeAnimation();
    PortDescribeHAnim();
    PortDescribeSkin();
    PortDescribeFX();
    PortDescribeWorld();
    PortDescribeUV();
    return TRUE;
}
