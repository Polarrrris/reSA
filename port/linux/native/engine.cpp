// The engine: rw::Engine owns the globals, the modules and the memory. RwEngineInstance is rw::engine, with PC's
// globals after librw's fields and the engine plugins after those.
#include "native.h"
#include "raster.h"
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" { __attribute__((visibility("default"))) void *RwEngineInstance; }

namespace {
static_assert(offsetof(RwGlobals, curWorld) == offsetof(rw::Engine, currentWorld) &&
              offsetof(RwGlobals, renderFrame) == sizeof(rw::Engine), "RwGlobals starts with rw::Engine");
const size_t own = sizeof(rw::Engine), globals = sizeof(RwGlobals) - own;

RwGlobals closed; // The globals before the engine opens and after it closes.
RwError pending = {0, E_RW_NOERROR};
LibrwDevice device;
rwFnFopen openFile;

char *tail(void *instance) { return static_cast<char *>(instance) + own; }
bool in(RwEngineStatus status) { return RwEngineInstance && RWSRCGLOBAL(engineStatus) == status; }
RwBool fail(RwInt32 code)
{
    native::error(code);
    return FALSE;
}
// What the window doesn't answer: there is one sub system.
RwBool ask(RwInt32 request, void *out = NULL, RwInt32 n = 0)
{
    if (device.display.window(request, out, NULL, n)) return TRUE;
    switch (request) {
    case rwDEVICESYSTEMGETNUMSUBSYSTEMS: *static_cast<RwInt32 *>(out) = 1; return TRUE;
    case rwDEVICESYSTEMGETCURRENTSUBSYSTEM: *static_cast<RwInt32 *>(out) = 0; return TRUE;
    case rwDEVICESYSTEMSETSUBSYSTEM: if (!n) return TRUE;
    }
    return fail(E_RW_SYSTEMREQUEST);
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

// The game's files. Their ends and sizes fit 32 bits.
RwBool exists(const RwChar *name)
{
    void *file = openFile(name, "rb");
    if (file) fclose(static_cast<FILE *>(file));
    return file != NULL;
}
int closeFile(void *f) { return fclose(static_cast<FILE *>(f)); }
size_t readFile(void *p, size_t size, size_t n, void *f) { return fread(p, size, n, static_cast<FILE *>(f)); }
size_t writeFile(const void *p, size_t size, size_t n, void *f) { return fwrite(p, size, n, static_cast<FILE *>(f)); }
char *getLine(char *p, int n, void *f) { return fgets(p, n, static_cast<FILE *>(f)); }
int putLine(const char *p, void *f) { return fputs(p, static_cast<FILE *>(f)); }
int atEnd(void *f) { return feof(static_cast<FILE *>(f)); }
int seekFile(void *f, long offset, int from) { return fseek(static_cast<FILE *>(f), offset, from); }
int flushFile(void *f) { return fflush(static_cast<FILE *>(f)); }
int tellFile(void *f) { return ftell(static_cast<FILE *>(f)); }

// In ASCII, whatever the locale.
int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 'a' - 'A' : c; }
int compare(const char *a, const char *b)
{
    if (!a || !b) return 0;
    while (*a && lower(*a) == lower(*b)) ++a, ++b;
    return lower(*a) - lower(*b);
}
char *upperCase(char *s)
{
    for (char *p = s; p && *p; ++p) if (*p >= 'a' && *p <= 'z') *p -= 'a' - 'A';
    return s;
}
char *lowerCase(char *s)
{
    for (char *p = s; p && *p; ++p) *p = lower(*p);
    return s;
}
char *find(const char *s, int c) { return const_cast<char *>(strchr(s, c)); }
char *findLast(const char *s, int c) { return const_cast<char *>(strrchr(s, c)); }
char *findText(const char *s, const char *text) { return const_cast<char *>(strstr(s, text)); }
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

NATIVE void LibrwBindDevice(const LibrwDevice *d, rwFnFopen open)
{
    device = *d;
    openFile = open;
}
NATIVE const LibrwDevice *LibrwActiveDevice(void) { return &device; }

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
NATIVE RwBool RwEngineSetSubSystem(RwInt32 i) { return ask(rwDEVICESYSTEMSETSUBSYSTEM, NULL, i); }
NATIVE RwInt32 RwEngineGetNumVideoModes(void) { return number(rwDEVICESYSTEMGETNUMMODES); }
NATIVE RwInt32 RwEngineGetCurrentVideoMode(void) { return number(rwDEVICESYSTEMGETMODE); }
NATIVE RwBool RwEngineSetVideoMode(RwInt32 i) { return ask(rwDEVICESYSTEMUSEMODE, NULL, i); }
NATIVE RwVideoMode *RwEngineGetVideoModeInfo(RwVideoMode *info, RwInt32 i)
{
    return ask(rwDEVICESYSTEMGETMODEINFO, info, i) ? info : NULL;
}
NATIVE RwBool RwEngineInit(const RwMemoryFunctions *memory, RwUInt32, RwUInt32)
{
    if (!openFile || rw::Engine::state != rw::Engine::Dead) return fail(E_RW_BADENGINESTATE);
    const RwMemoryFunctions system = {systemMalloc, free, systemRealloc, systemCalloc};
    const RwFileFunctions files = {exists, openFile, closeFile, readFile, writeFile, getLine, putLine, atEnd,
                                   seekFile, flushFile, tellFile};
    const RwStringFunctions strings = {sprintf, vsprintf, strcpy, strncpy, strcat, strncat, findLast, find, findText,
                                       strcmp, strncmp, compare, strlen, upperCase, lowerCase, strtok, sscanf};
    memset(&closed, 0, sizeof(closed));
    RwEngineInstance = &closed;
    pending.pluginID = 0;
    pending.errorCode = E_RW_NOERROR;
    closed.memoryFuncs = memory ? *memory : system;
    closed.fileFuncs = files;
    closed.stringFuncs = strings;
    closed.dOpenDevice = device.driver;
    native::sizeObjects();
    rw::MemoryFunctions functions = {allocate, resize, release, NULL, NULL};
    if (!rw::Engine::init(&functions)) return FALSE;
    native::registerRasters();
    native::registerScene();
    closed.engineStatus = rwENGINESTATUSINITED;
    return TRUE;
}

// librw's own file reading goes through the game's files.
static long tell(void *file) { return RWSRCGLOBAL(fileFuncs).rwftell(file); }
static void useFiles(const RwFileFunctions &files, rw::FileFunctions &out)
{
    out.rwfopen = files.rwfopen;
    out.rwfclose = files.rwfclose;
    out.rwfseek = files.rwfseek;
    out.rwftell = tell;
    out.rwfread = files.rwfread;
    out.rwfwrite = files.rwfwrite;
    out.rwfeof = files.rwfeof;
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
    useFiles(RWSRCGLOBAL(fileFuncs), rw::engine->filefuncs);
    native::bindRasters();
    if (!device.display.open()) {
        close();
        return FALSE;
    }
    native::bindCameras();
    native::bindImmediate();
    RWSRCGLOBAL(engineStatus) = rwENGINESTATUSOPENED;
    return TRUE;
}
NATIVE RwBool RwEngineStart(void)
{
    if (!in(rwENGINESTATUSOPENED)) return fail(E_RW_BADENGINESTATE);
    device.display.start();
    if (!rw::Engine::start()) return FALSE;
    // After librw's plugins, which put empty ones there.
    rw::engine->driver[rw::platform]->defaultPipeline = lib(device.atomic);
    rw::skinGlobals.pipelines[rw::platform] = lib(device.skin);
    rw::matFXGlobals.pipelines[rw::platform] = lib(device.matFX);
    RWSRCGLOBAL(engineStatus) = rwENGINESTATUSSTARTED;
    return TRUE;
}
NATIVE RwBool RwEngineStop(void)
{
    if (!in(rwENGINESTATUSSTARTED)) return fail(E_RW_BADENGINESTATE);
    rw::Engine::stop();
    RWSRCGLOBAL(engineStatus) = rwENGINESTATUSOPENED;
    device.display.stop();
    return TRUE;
}
NATIVE RwBool RwEngineClose(void)
{
    if (!in(rwENGINESTATUSOPENED)) return fail(E_RW_BADENGINESTATE);
    device.display.close();
    close();
    return TRUE;
}
NATIVE RwBool RwEngineTerm(void)
{
    if (!in(rwENGINESTATUSINITED) || rw::engine) return FALSE;
    if (getenv("GTASA_PORT_TRACE"))
        fprintf(stderr, "librw: objects left frames=%d rasters=%d textures=%d dictionaries=%d images=%d cameras=%d lights=%d "
                "materials=%d geometries=%d atomics=%d clumps=%d worlds=%d\n", rw::Frame::numAllocated,
                rw::Raster::numAllocated, rw::Texture::numAllocated, rw::TexDictionary::numAllocated,
                rw::Image::numAllocated, rw::Camera::numAllocated, rw::Light::numAllocated, rw::Material::numAllocated,
                rw::Geometry::numAllocated, rw::Atomic::numAllocated, rw::Clump::numAllocated, rw::World::numAllocated);
    rw::Engine::term();
    closed.engineStatus = rwENGINESTATUSIDLE;
    return TRUE;
}
