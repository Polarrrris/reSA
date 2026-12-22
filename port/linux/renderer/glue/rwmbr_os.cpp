// What RWMBR's driver (driver/mbr, rq, rq/es2 or rq/vulkan, gl2toes2) calls outside itself, on Linux: Android's OS
// layer (OS_*: threads, mutexes, semaphores, the screen), the texture database's string hash, and the start-up
// Android's osw.cpp does before RenderWare opens (the render queue, its thread, rqInit); and what both backends share
// (the back buffer's size, the screenshots' frames, the gamma ramp's table, the swap's vsync). Each backend's own
// part, the context, the back buffer and the swap, is in rwmbr_gl.cpp (GL ES 2) or rq/vulkan/RQVKDevice.cpp (Vulkan).
#include <rwcore.h>

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
// the clang-built Windows exe's (#4688): the same layer on Win32's threads, critical sections and semaphores
#include <windows.h>
#else
#include <pthread.h>
#include <unistd.h>
#include "../../platform/port_semaphore.h"
#endif

#include "../../platform/platform.h"
#include "../OSWrapper/OS_BASE/OS/OSDebug.h"
#include "../OSWrapper/OS_BASE/OS/OSMutex.h"
#include "../OSWrapper/OS_BASE/OS/OSSemaphore.h"
#include "../OSWrapper/OS_BASE/OS/OSSystem.h"
#include "../OSWrapper/OS_BASE/OS/OSThread.h"
#include "../RWMBR/SDK/rq/RenderQueue.h"
#include "../RWMBR/SDK/rq/RQBackend.h"
#include "renderer_glue.h"

// gl2toes2/ImplShader.cpp's (PC): the shader list's sets built before the game asks for them
void emu_ShaderListPrebuild();

// ---- what Android's other units define and the driver reads ----

// Code/Core/Main.cpp's frames not to swap (Android skips some after a resume); PC never skips one
extern "C" int skipFrame = 0;
// OS_AND/ANDMain.cpp's: the GL thread waits while the activity is paused; a PC window never pauses it
extern "C" int IsAndroidPaused = 0;

// The game's mobile quality setting (Android's Visuals, 0 to 3). PC has none: 0, so the driver takes none of its
// mobile-only effects (docs/linux-port.md#what-not-to-take-from-android, the quality gates)
int GetMobileEffectSetting() { return 0; }
// Android turns distance fog off at Visuals 0; PC always has it
bool AllowDistanceFog() { return true; }
// Code/RwStuff/lights.cpp's on Android: the shader's ambient for camera-based normals (rwRASTERCAMERANORMALS), which
// PC's rasters never have
RwRGBAReal DirectionalLightColourFromDay;

// src/texdb/batexdb_runtime.cpp's: PC is no low-spec phone (the render queue's size, RQES2Texture's mip limits)
bool IsLowSpecDevice() { return false; }

// src/texdb/batexdb.cpp's string hash, which the shader cache keys on (copied as it is)
unsigned int HashMem(const unsigned char *mem, unsigned int size)
{
    const unsigned char *end = mem + size;

    unsigned int h = 0;
    for (const unsigned char *p = mem; p != end; p++)
    {
        h = h * 33 + *p;
    }

    return h + (h >> 5);
}

unsigned int HashString(const char *name) { return HashMem((const unsigned char *)name, strlen(name)); }

#if defined(_WIN32)
// ---- OS_BASE/OS on Win32 (the clang-built Windows exe, #4688) ----

OSMutex OS_MutexCreate(const char *)
{
    CRITICAL_SECTION *mutex = new CRITICAL_SECTION;
    InitializeCriticalSection(mutex);
    return mutex;
}

void OS_MutexDelete(OSMutex toDelete)
{
    DeleteCriticalSection((CRITICAL_SECTION *)toDelete);
    delete (CRITICAL_SECTION *)toDelete;
}

void OS_MutexObtain(OSMutex onMutex) { EnterCriticalSection((CRITICAL_SECTION *)onMutex); }
void OS_MutexRelease(OSMutex fromMutex) { LeaveCriticalSection((CRITICAL_SECTION *)fromMutex); }

OSSemaphore OS_SemaphoreCreate() { return CreateSemaphoreA(NULL, 0, 0x7fffffff, NULL); }
void OS_SemaphoreDelete(OSSemaphore toDelete) { CloseHandle((HANDLE)toDelete); }
void OS_SemaphorePost(OSSemaphore onSem) { ReleaseSemaphore((HANDLE)onSem, 1, NULL); }

// The main thread's waits on the render queue's thread (rq/RenderQueue.cpp's Flush and Finish, its end) answer the
// messages other threads send to the window while they wait (#4763). The window is osw.cpp's, made on the main thread,
// but the queue's thread presents to it: a driver whose present (SwapBuffers, a Vulkan swapchain's) sends the window a
// message and waits for the answer would wait on the main thread, which waits on it in a plain WaitForSingleObject.
// Only sent messages are dispatched here (PM_QS_SENDMESSAGE): posted input stays for osw.cpp's message loop, as on
// Linux (#4742, where the wait reads the window system's events into SDL's queue)
namespace {

void WaitAnsweringWindow(HANDLE handle)
{
    for (;;) {
        DWORD result = MsgWaitForMultipleObjects(1, &handle, FALSE, INFINITE, QS_SENDMESSAGE);
        if (result == WAIT_OBJECT_0 + 1) {
            MSG message;
            PeekMessageA(&message, NULL, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
            continue;
        }
        if (result != WAIT_OBJECT_0)
            WaitForSingleObject(handle, INFINITE);
        return;
    }
}

}  // namespace

void OS_SemaphoreWait(OSSemaphore forSem) { WaitAnsweringWindow((HANDLE)forSem); }

// The queue's sleep (#4654, as the pthreads form below): an auto-reset event in place of the condition, which keeps a
// signal given between the thread's last look for work and its wait, so none is lost
namespace {

HANDLE queueWakeEvent = CreateEventA(NULL, FALSE, FALSE, NULL);
volatile LONG queueSleeping;

}  // namespace

void PortRenderQueueSleep(bool (*hasWork)())
{
    InterlockedExchange(&queueSleeping, 1);
    while (!hasWork())
        WaitForSingleObject(queueWakeEvent, INFINITE);
    InterlockedExchange(&queueSleeping, 0);
}

void PortRenderQueueWake()
{
    if (InterlockedCompareExchange(&queueSleeping, 0, 0))
        SetEvent(queueWakeEvent);
}

namespace {

struct ThreadStart
{
    OSThreadFunction function;
    void *data;
};

DWORD WINAPI ThreadMain(void *startIn)
{
    ThreadStart start = *(ThreadStart *)startIn;
    delete (ThreadStart *)startIn;
    return (DWORD)start.function(start.data);
}

__declspec(thread) void *threadValue;

}  // namespace

OSThreadHandle OS_ThreadLaunch(OSThreadFunction function, void *functionData, unsigned int, const char *, int,
                               OSThreadPriority)
{
    ThreadStart *start = new ThreadStart;
    start->function = function;
    start->data = functionData;
    // as osw.cpp makes the game's own threads (CdStream's): CreateThread
    HANDLE thread = CreateThread(NULL, 0, ThreadMain, start, 0, NULL);
    if (!thread) {
        delete start;
        return NULL;
    }
    return thread;
}

void OS_ThreadClose(OSThreadHandle thread) { CloseHandle((HANDLE)thread); }
// the queue's thread's end (RenderQueue::Kill, PortRendererClose), which may present a last frame
void OS_ThreadWait(OSThreadHandle untilFinished) { WaitAnsweringWindow((HANDLE)untilFinished); }
void OS_ThreadSetValue(void *value) { threadValue = value; }
void OS_ThreadSleep(int uS) { Sleep(uS / 1000); }

#else
// ---- OS_BASE/OS on pthreads ----

OSMutex OS_MutexCreate(const char *)
{
    pthread_mutex_t *mutex = new pthread_mutex_t;
    pthread_mutex_init(mutex, NULL);
    return mutex;
}

void OS_MutexDelete(OSMutex toDelete)
{
    pthread_mutex_destroy((pthread_mutex_t *)toDelete);
    delete (pthread_mutex_t *)toDelete;
}

void OS_MutexObtain(OSMutex onMutex)
{
    // the hang watchdog's note (#4843), only when it must wait
    if (pthread_mutex_trylock((pthread_mutex_t *)onMutex) == 0)
        return;
    PortWaitNote("a render queue mutex (OS_MutexObtain)", onMutex);
    pthread_mutex_lock((pthread_mutex_t *)onMutex);
    PortWaitNote(NULL);
}
void OS_MutexRelease(OSMutex fromMutex) { pthread_mutex_unlock((pthread_mutex_t *)fromMutex); }

OSSemaphore OS_SemaphoreCreate()
{
    return new PortSemaphore(0);
}

void OS_SemaphoreDelete(OSSemaphore toDelete)
{
    delete (PortSemaphore *)toDelete;
}

void OS_SemaphorePost(OSSemaphore onSem) { ((PortSemaphore *)onSem)->Post(); }
// PC: the main thread's waits are on the render queue's thread (rq/RenderQueue.cpp's Flush and Finish): a frame's
// draw and swap, or longer when the backend makes its pipelines or the swapchain. The window system's events are read
// every 100 ms of one, as osw.cpp's thread is never blocked on D3D9 for long, so the window keeps answering the
// compositor's pings (#4742)
void OS_SemaphoreWait(OSSemaphore forSem)
{
    PortWaitNote("the render queue's thread: a flush or finish (OS_SemaphoreWait)", forSem);
    while (!((PortSemaphore *)forSem)->WaitFor(100))
        PortWindowKeepAlive("a wait on the render queue");
    PortWaitNote(NULL);
}

// PC: the render queue's thread sleeps until the main thread has work for it (#4654). Android's polls its queue with a
// 30 us sleep (rq/RenderQueue.cpp's GraphicsThread): a wake-up each 30-80 us whether or not there is work, and up to
// that long before a flush or finish is seen. The flag is read without the mutex by the main thread, on each queued
// command, so a wake costs a lock and a signal only while the thread sleeps; the thread sets it before it last looks
// for work, under the mutex, so a command queued after that look finds it set and signals once the thread waits
namespace {

pthread_mutex_t queueWakeMutex = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t queueWakeCondition = PTHREAD_COND_INITIALIZER;
int queueSleeping;

}  // namespace

void PortRenderQueueSleep(bool (*hasWork)())
{
    PortWaitNote("work from the main thread (the render queue's sleep)");
    pthread_mutex_lock(&queueWakeMutex);
    __atomic_store_n(&queueSleeping, 1, __ATOMIC_SEQ_CST);
    while (!hasWork())
        pthread_cond_wait(&queueWakeCondition, &queueWakeMutex);
    __atomic_store_n(&queueSleeping, 0, __ATOMIC_SEQ_CST);
    pthread_mutex_unlock(&queueWakeMutex);
    PortWaitNote(NULL);
}

void PortRenderQueueWake()
{
    if (!__atomic_load_n(&queueSleeping, __ATOMIC_SEQ_CST))
        return;
    pthread_mutex_lock(&queueWakeMutex);
    pthread_cond_signal(&queueWakeCondition);
    pthread_mutex_unlock(&queueWakeMutex);
}

namespace {

struct ThreadStart
{
    OSThreadFunction function;
    void *data;
    char name[16];  // macOS names only the calling thread (docs/macos-port.md#platform-layer)
};

void *ThreadMain(void *startIn)
{
    ThreadStart start = *(ThreadStart *)startIn;
    delete (ThreadStart *)startIn;
#if defined(__APPLE__)
    if (start.name[0])
        pthread_setname_np(start.name);
#endif
    return (void *)(size_t)start.function(start.data);
}

__thread void *threadValue;

}  // namespace

OSThreadHandle OS_ThreadLaunch(OSThreadFunction function, void *functionData, unsigned int, const char *threadName,
                               int, OSThreadPriority)
{
    ThreadStart *start = new ThreadStart;
    start->function = function;
    start->data = functionData;
    start->name[0] = '\0';
    if (threadName)
        snprintf(start->name, sizeof(start->name), "%s", threadName);
    pthread_t *thread = new pthread_t;
    if (pthread_create(thread, NULL, ThreadMain, start) != 0) {
        delete start;
        delete thread;
        return NULL;
    }
#if !defined(__APPLE__)
    if (threadName)
        pthread_setname_np(*thread, threadName);
#endif
    return thread;
}

void OS_ThreadClose(OSThreadHandle thread) { delete (pthread_t *)thread; }
void OS_ThreadWait(OSThreadHandle untilFinished) { pthread_join(*(pthread_t *)untilFinished, NULL); }
void OS_ThreadSetValue(void *value) { threadValue = value; }
void OS_ThreadSleep(int uS) { usleep(uS); }

#endif

// The renderer's context follows the render queue: the main thread lets go of it, the queue's thread takes it (GL's;
// Vulkan's device has no current thread)
void OS_ThreadMakeCurrent() { PortRendererMakeCurrent(true); }

void OS_ThreadUnmakeCurrent() { PortRendererMakeCurrent(false); }

// ---- OS_BASE/OS/OSSystem: a desktop, at the game's mode ----

OSDeviceChip OS_SystemChip() { return OSDC_UnknownAndroid; }

unsigned int OS_ScreenGetWidth() { return PortRendererBackBufferWidth(); }
unsigned int OS_ScreenGetHeight() { return PortRendererBackBufferHeight(); }

// ---- OS_BASE/OS/OSDebug ----

void OS_DebugBreak() {}
void OS_DebugOut(const char *str) { fputs(str, stderr); }

// ---- start-up ----

// Android's OS_ApplicationStartup does this before rsRWINITIALIZE; PC's RenderWare opens its device in RwEngineOpen,
// which comes here (_rwOpenGLOpen)
bool PortRendererOpen()
{
    // opened again after a close: the queue already runs on this thread (PortRendererClose)
    if (renderQueue)
        return true;
    // a backend that couldn't start keeps its reason (PortRendererFailed), which main reports (#4745)
    PortRendererReadSettings();
    if (!PortRendererCreateContext())
        return false;
    OS_ThreadMakeCurrent();
    RenderQueue::Initialize();
    {
        renderQueue->QueueCommand(rqInit);
        renderQueue->ApplyQueued();
    }
    renderQueue->Flush();
    // PC (#4427, pipeA): the shaders of the sets the cache folder's list and the compiled-in one name, queued now, so
    // the render queue's thread builds them (GL's programs, Vulkan's SPIR-V and pipelines) while the game starts,
    // not at the first draw that needs each in play. The Metal backend compiles every set in the background itself
    // (rq/metal/RQMTLShader.mm, #5171)
    if (!RQBackendWantsMetalWindow())
        emu_ShaderListPrebuild();
    return true;
}

// defined in rq/RenderQueue.cpp
extern bool KillGraphicsThread;
extern OSThreadHandle GraphicsThreadHandle;

// RwEngineClose (_rwOpenGLClose): the render queue's thread runs what's queued and stops, and what RenderWare queues
// from then on runs on this thread, which takes the GL context. Android's never stops while RenderWare closes (its OS
// layer flushes and kills the queue after rsTERMINATE, and owns the EGL context beyond that); PC's window layer
// deletes the context right after rsRWTERMINATE, while the thread could still be deleting the buffers the game's
// shutdown queued, in a context that no longer existed (#4601)
void PortRendererClose()
{
    if (!renderQueue || !renderQueue->multiThread)
        return;
    renderQueue->Flush();
    {
        __atomic_store_n(&KillGraphicsThread, true, __ATOMIC_SEQ_CST);
        PortRenderQueueWake();
        OS_ThreadWait(GraphicsThreadHandle);
        OS_ThreadClose(GraphicsThreadHandle);
        GraphicsThreadHandle = NULL;
    }
    renderQueue->multiThread = false;
    OS_ThreadMakeCurrent();
}
