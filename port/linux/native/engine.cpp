// The engine: rw::Engine owns the globals, the modules and the memory. RwEngineInstance is rw::engine, with PC's
// globals after librw's fields and the engine plugins after those.
#include "native.h"
#include "../librw/device_abi.h"
extern "C" {
#include "../librw/engine_abi.h"
#include "../librw/raster_abi.h"
#include "../librw/services_abi.h"
#include "../librw/pools.h"
#include "RenderWare/src/plcore/badevice.h"
#include "../librw/attach_abi.h"
#include "../librw/camera_abi.h"
#include "../librw/images_abi.h"
#include "../librw/immediate_abi.h"
#include "../librw/resources_abi.h"
#include "../librw/textures_abi.h"
#include "RenderWare/src/pipe/p2/bapipe.h"
#include "RenderWare/src/plcore/bamatrix.h"
#include "RenderWare/src/plcore/bavector.h"
}
#include <cstddef>
#include <cstdlib>
#include <cstring>

extern "C" { __attribute__((visibility("default"))) void *RwEngineInstance; }

namespace {
static_assert(offsetof(RwGlobals, curCamera) == sizeof(rw::Engine), "RwGlobals starts with rw::Engine");
const size_t own = sizeof(rw::Engine), globals = sizeof(RwGlobals) - own;

RwGlobals closed; // The globals before the engine opens and after it closes.
RwError pending = {0, E_RW_NOERROR};
LibrwDevice device;
rwFnFopen openFile;
LibrwFrameImport importFrame;

char *tail(void *instance) { return static_cast<char *>(instance) + own; }
bool in(RwEngineStatus status) { return RwEngineInstance && RWSRCGLOBAL(engineStatus) == status; }
RwBool fail(RwInt32 code)
{
    native::error(code);
    return FALSE;
}
RwBool ask(RwInt32 request, void *out = NULL, void *inOut = NULL, RwInt32 n = 0)
{
    return _rwDeviceSystemRequest(&RWSRCGLOBAL(dOpenDevice), request, out, inOut, n);
}
RwInt32 number(RwInt32 request)
{
    RwInt32 value;
    return ask(request, &value) ? value : -1;
}

// librw frees and grows NULL, which the game's allocator needn't.
void *allocate(size_t bytes, rw::uint32 hint) { return bytes ? closed.memoryFuncs.rwmalloc(bytes, hint) : NULL; }
void *resize(void *p, size_t bytes, rw::uint32 hint)
{
    return p ? closed.memoryFuncs.rwrealloc(p, bytes, hint) : allocate(bytes, hint);
}
void release(void *p) { if (p) closed.memoryFuncs.rwfree(p); }

void *systemMalloc(size_t bytes, RwUInt32) { return malloc(bytes); }
void *systemRealloc(void *p, size_t bytes, RwUInt32) { return realloc(p, bytes); }
void *systemCalloc(size_t n, size_t bytes, RwUInt32) { return calloc(n, bytes); }

bool attachModules()
{
    return RwEngineRegisterPlugin(sizeof(rwVectorGlobals), rwID_VECTORMODULE, _rwVectorOpen, _rwVectorClose) >= 0 &&
           RwEngineRegisterPlugin(sizeof(rwMatrixGlobals), rwID_MATRIXMODULE, _rwMatrixOpen, _rwMatrixClose) >= 0 &&
           LibrwRegisterFrames(importFrame) && LibrwRegisterCameras() && LibrwRegisterImages() &&
           LibrwRegisterRasters() && LibrwRegisterTextures() &&
           RwEngineRegisterPlugin(sizeof(rwPipeGlobals), rwID_PIPEMODULE, _rwRenderPipelineOpen,
                                  _rwRenderPipelineClose) >= 0 &&
           RwEngineRegisterPlugin(sizeof(rwImmediGlobals), rwID_IMMEDIATEMODULE, _rwIm3DOpen, _rwIm3DClose) >= 0 &&
           RwEngineRegisterPlugin(sizeof(rwResourcesGlobals), rwID_RESOURCESMODULE, _rwResourcesOpen,
                                  _rwResourcesClose) >= 0;
}
}

void native::error(RwInt32 code, RwUInt32 plugin)
{
    RwError e = {RwInt32(plugin), code};
    RwErrorSet(&e);
}
NATIVE RwError *RwErrorSet(RwError *error)
{
    // The first error is kept until it is read.
    if (pending.errorCode == E_RW_NOERROR && !pending.pluginID) {
        pending = *error;
        if (RwUInt32(pending.errorCode) & 0x80000000u) pending.pluginID = 0;
    }
    return error;
}
NATIVE RwError *RwErrorGet(RwError *error)
{
    *error = pending;
    pending.pluginID = 0;
    pending.errorCode = E_RW_NOERROR;
    return error;
}

extern "C" RwBool LibrwUseObjectStores(void) { return FALSE; }
NATIVE RwBool LibrwBindGameEngine(rwFnFopen open, RwBool, LibrwFrameImport import)
{
    if (!open || rw::Engine::state != rw::Engine::Dead) return FALSE;
    openFile = open;
    importFrame = import;
    PortDescribeAnimation();
    PortDescribeHAnim();
    PortDescribeSkin();
    PortDescribeFX();
    PortDescribeWorld();
    PortDescribeUV();
    return TRUE;
}
NATIVE RwBool LibrwBindDevice(const LibrwDevice *d)
{
    if (rw::Engine::state != rw::Engine::Dead ||
        (d && (!d->driver.fpSystem || !d->raster.createTarget || !d->raster.deleteTarget || !d->raster.deleteTexture ||
               !d->raster.upload || !d->raster.readRow || !d->raster.restoreViewport))) return FALSE;
    if (d) device = *d;
    else memset(&device, 0, sizeof(device));
    return TRUE;
}
NATIVE RwDevice *_rwDeviceGetHandle(void) { return rw::Engine::state != rw::Engine::Dead ? &device.driver : NULL; }
NATIVE const LibrwDevice *LibrwActiveDevice(void) { return rw::Engine::state != rw::Engine::Dead ? &device : NULL; }

NATIVE RwBool _rwDeviceSystemRequest(RwDevice *d, RwInt32 request, void *out, void *inOut, RwInt32 n)
{
    if (d->fpSystem(request, out, inOut, n)) return TRUE;
    // What a device with one subsystem needn't answer.
    switch (request) {
    case rwDEVICESYSTEMGETNUMSUBSYSTEMS: *static_cast<RwInt32 *>(out) = 1; return TRUE;
    case rwDEVICESYSTEMGETCURRENTSUBSYSTEM: *static_cast<RwInt32 *>(out) = 0; return TRUE;
    case rwDEVICESYSTEMGETSUBSYSTEMINFO:
        if (n) break;
        strcpy(static_cast<RwSubSystemInfo *>(out)->name, "Only rendering sub system");
        return TRUE;
    case rwDEVICESYSTEMSETSUBSYSTEM:
        if (n) break;
        return TRUE;
    case rwDEVICESYSTEMFINALIZESTART: case rwDEVICESYSTEMINITIATESTOP: return TRUE;
    }
    return fail(E_RW_SYSTEMREQUEST);
}

NATIVE RwUInt32 _rwGetNumEngineInstances(void) { return rw::engine != NULL; }
NATIVE RwFileFunctions *RwOsGetFileInterface(void) { return &RWSRCGLOBAL(fileFuncs); }
NATIVE RwInt32 RwEngineRegisterPlugin(RwInt32 bytes, RwUInt32 id, RwPluginObjectConstructor open,
                                      RwPluginObjectDestructor close)
{
    return _rwPluginRegistryAddPlugin(game(&rw::Engine::s_plglist), bytes, id, open, close, NULL);
}
NATIVE RwInt32 RwEngineGetPluginOffset(RwUInt32 id) { return rw::Engine::s_plglist.getPluginOffset(id); }

NATIVE RwInt32 RwEngineGetNumSubSystems(void) { return number(rwDEVICESYSTEMGETNUMSUBSYSTEMS); }
NATIVE RwInt32 RwEngineGetCurrentSubSystem(void) { return number(rwDEVICESYSTEMGETCURRENTSUBSYSTEM); }
NATIVE RwBool RwEngineSetSubSystem(RwInt32 i) { return ask(rwDEVICESYSTEMSETSUBSYSTEM, NULL, NULL, i); }
NATIVE RwSubSystemInfo *RwEngineGetSubSystemInfo(RwSubSystemInfo *info, RwInt32 i)
{
    return ask(rwDEVICESYSTEMGETSUBSYSTEMINFO, info, NULL, i) ? info : NULL;
}
NATIVE RwInt32 RwEngineGetNumVideoModes(void) { return number(rwDEVICESYSTEMGETNUMMODES); }
NATIVE RwInt32 RwEngineGetCurrentVideoMode(void) { return number(rwDEVICESYSTEMGETMODE); }
NATIVE RwBool RwEngineSetVideoMode(RwInt32 i) { return ask(rwDEVICESYSTEMUSEMODE, NULL, NULL, i); }
NATIVE RwVideoMode *RwEngineGetVideoModeInfo(RwVideoMode *info, RwInt32 i)
{
    return ask(rwDEVICESYSTEMGETMODEINFO, info, NULL, i) ? info : NULL;
}
NATIVE RwInt32 RwEngineGetMaxTextureSize(void) { return number(rwDEVICESYSTEMGETMAXTEXTURESIZE); }

NATIVE RwBool RwEngineInit(const RwMemoryFunctions *memory, RwUInt32, RwUInt32 arena)
{
    if (!openFile || !device.driver.fpSystem || rw::Engine::state != rw::Engine::Dead) return fail(E_RW_BADENGINESTATE);
    const RwMemoryFunctions system = {systemMalloc, free, systemRealloc, systemCalloc};
    memset(&closed, 0, sizeof(closed));
    RwEngineInstance = &closed;
    pending.pluginID = 0;
    pending.errorCode = E_RW_NOERROR;
    closed.resArenaInitSize = arena;
    if (!LibrwServicesOpen(memory ? memory : &system, openFile, TRUE, FALSE)) return FALSE;
    closed.memoryAlloc = LibrwPoolAlloc; // Of the C modules.
    closed.memoryFree = LibrwPoolRelease;
    native::sizeObjects();
    rw::MemoryFunctions functions = {allocate, resize, release, NULL, NULL};
    if (rw::Engine::init(&functions)) {
        if (attachModules()) {
            closed.engineStatus = rwENGINESTATUSINITED;
            return TRUE;
        }
        rw::Engine::term();
    }
    LibrwServicesClose();
    return FALSE;
}

static void close()
{
    memcpy(tail(&closed), tail(RwEngineInstance), globals);
    RwEngineInstance = &closed;
    closed.engineStatus = rwENGINESTATUSINITED;
    rw::Engine::close();
}
NATIVE RwBool RwEngineOpen(RwEngineOpenParams *params)
{
    if (!in(rwENGINESTATUSINITED)) return fail(E_RW_BADENGINESTATE);
    if (!params) return fail(E_RW_NULLP);
    if (!rw::Engine::open(NULL)) return fail(E_RW_NOMEM);
    memset(tail(rw::engine), 0, rw::Engine::s_plglist.size - own);
    memcpy(tail(rw::engine), tail(&closed), globals);
    RwEngineInstance = rw::engine;
    if (!_rwDeviceSystemRequest(&device.driver, rwDEVICESYSTEMREGISTER, &RWSRCGLOBAL(dOpenDevice),
                                &RWSRCGLOBAL(memoryFuncs), 0) ||
        !_rwDeviceSystemRequest(&device.driver, rwDEVICESYSTEMOPEN, NULL, params, 0)) {
        close();
        return FALSE;
    }
    _rwDeviceSystemRequest(&device.driver, rwDEVICESYSTEMSTANDARDS, RWSRCGLOBAL(stdFunc), NULL,
                           sizeof(RWSRCGLOBAL(stdFunc)) / sizeof(*RWSRCGLOBAL(stdFunc)));
    RWSRCGLOBAL(engineStatus) = rwENGINESTATUSOPENED;
    return TRUE;
}
NATIVE RwBool RwEngineStart(void)
{
    if (!in(rwENGINESTATUSOPENED)) return fail(E_RW_BADENGINESTATE);
    if (!ask(rwDEVICESYSTEMSTART) || !rw::Engine::start()) return FALSE;
    RwImageSetGamma(RWSRCGLOBAL(dOpenDevice).gammaCorrection);
    ask(rwDEVICESYSTEMFINALIZESTART);
    RWSRCGLOBAL(engineStatus) = rwENGINESTATUSSTARTED;
    return TRUE;
}
NATIVE RwBool RwEngineStop(void)
{
    if (!in(rwENGINESTATUSSTARTED)) return fail(E_RW_BADENGINESTATE);
    ask(rwDEVICESYSTEMINITIATESTOP);
    rw::Engine::stop();
    RWSRCGLOBAL(engineStatus) = rwENGINESTATUSOPENED;
    return ask(rwDEVICESYSTEMSTOP);
}
NATIVE RwBool RwEngineClose(void)
{
    if (!in(rwENGINESTATUSOPENED)) return fail(E_RW_BADENGINESTATE);
    if (!ask(rwDEVICESYSTEMCLOSE)) return FALSE;
    close();
    return TRUE;
}
NATIVE RwBool RwEngineTerm(void)
{
    if (!in(rwENGINESTATUSINITED) || rw::engine) return FALSE;
    rw::Engine::term();
    LibrwServicesClose();
    closed.engineStatus = rwENGINESTATUSIDLE;
    return TRUE;
}
