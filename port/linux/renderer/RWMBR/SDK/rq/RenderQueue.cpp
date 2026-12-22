#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "RenderQueue.h"
#include "RQBuffer.h"
#include "RQBackend.h"
#ifdef GTASA_WITH_RWVK
#include "stream.h"
#include "vkworker.h"
static RwvkWorker *worker;
#endif
#include "../../../OSWrapper/OS_BASE/OS/OSSemaphore.h"
#include "../../../OSWrapper/OS_BASE/OS/OSThread.h"

// defined in src/texdb/batexdb_runtime.cpp
bool IsLowSpecDevice();
// defined in OS_AND/ANDMain.cpp
extern "C" int IsAndroidPaused;

// PC: the commands are the selected backend's (RQBackend.h, #4685), but for rqFree and rqCopy, this file's
void RQ_Command_rqFree(char *&qData);
void RQ_Command_rqCopy(char *&qData);

bool commandLog;
OSThreadHandle GraphicsThreadHandle;
OSSemaphore GraphicsFlushSemaphore;
OSSemaphore GraphicsFinishSemaphore;
bool KillGraphicsThread;
RenderQueue *renderQueue;
// PC: the backend's caps and bone count, set by its rqInit (rq/es2/RQES2Misc.cpp's or rq/vulkan/RQVKDevice.cpp's), here
// so the backends share them (were RQES2Misc.cpp's)
bool RQCaps[RQC_MAXCAP];
int RQMaxBones;

// PC: $GTASA_PORT_RATE's counters (#4654): what the main thread waited on the queue's thread (flushes, finishes), and
// what the queue's thread spent drawing, swapping (rwmbr_os.cpp's OS_ScreenSwapBuffers) and idle, printed once a real
// second by the queue's thread
static bool rateTrace;
static unsigned int rateFlushes, rateFinishes, rateSleeps;
static unsigned long long rateMainWait, rateIdle;
unsigned long long rqRateSwap;
// PC: platform/platform.h's, for the rate trace's long frames: totals the main thread waited
extern unsigned long long portRateQueueWait;
extern unsigned portRateQueueFlushes, portRateQueueFinishes;

#if defined(_WIN32)
extern "C" __declspec(dllimport) int __stdcall QueryPerformanceCounter(long long *count);
extern "C" __declspec(dllimport) int __stdcall QueryPerformanceFrequency(long long *frequency);
#endif

unsigned long long RQ_Nanoseconds()
{
#if defined(_WIN32)
    // the clang-built Windows exe's (#4688)
    static long long frequency;
    long long count;
    if (!frequency)
        QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&count);
    return (unsigned long long)(count / frequency) * 1000000000ull +
           (unsigned long long)(count % frequency) * 1000000000ull / frequency;
#else
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec * 1000000000ull + now.tv_nsec;
#endif
}

static void TraceRate()
{
    static unsigned long long start;
    unsigned long long now = RQ_Nanoseconds();
    if (!start)
        start = now;
    if (now - start < 1000000000ull)
        return;
    double real = (now - start) / 1e9, ms = 1e6 * real;
    unsigned long long busy = (now - start) - rateIdle - rqRateSwap;
    fprintf(stderr,
            "rq: %.0f flushes %.0f finishes a second; main thread waited %.0f ms; queue's thread drew %.0f ms, "
            "swapped %.0f ms, idle %.0f ms (%.0f sleeps)\n",
            rateFlushes / real, rateFinishes / real, rateMainWait / ms, busy / ms, rqRateSwap / ms, rateIdle / ms,
            rateSleeps / real);
    start = now;
    rateFlushes = rateFinishes = rateSleeps = 0;
    rateMainWait = rateIdle = rqRateSwap = 0;
}

RenderQueue::RenderQueue()
    : multiThread(true),
      useMutex(true)
{
    commandMutex = OS_MutexCreate("RenderCommand");
    // 512 KB of commands on low-spec devices, else 1 MB
    queueStart = (char *)malloc(IsLowSpecDevice() ? 0x80000 : 0x100000);
    queueEnd = queueStart + (IsLowSpecDevice() ? 0x80000 : 0x100000);
    renderPointer = queueStart;
    mainPointer = queueStart;
    mainWorkPointer = queueStart;
    flushQueue = false;
    finishQueue = false;
    RQSelectedBackend();  // PC: the first linked, if none was selected
#define RQCOMMAND(name, size) \
    commands[name] = rqBackend.commands[name]; \
    commandSizes[name] = size; \
    commandNames[name] = #name;
#include "RQCommands.inl"
#undef RQCOMMAND
}

RenderQueue::~RenderQueue()
{
    free(queueStart);
    queueStart = queueEnd = NULL;
}

#ifdef GTASA_WITH_RWVK
bool LibrwThreaded()
{
    return vk::clientStream && renderQueue && renderQueue->multiThread;
}

void LibrwQueueCommand(RwvkOp op, const void *value, uint32_t bytes)
{
    RwvkStreamRef ref;
    RwvkStreamResult result = rwvkStreamEnqueue(vk::clientStream, op, value, bytes, &ref);
    if (result == RWVK_STREAM_FULL)
    {
        renderQueue->Flush();
        result = rwvkStreamEnqueue(vk::clientStream, op, value, bytes, &ref);
    }
    if (result != RWVK_STREAM_OK)
    {
        fprintf(stderr, "rwvk: rejected dispatch command %u (%u bytes)\n", unsigned(op), bytes);
        abort();
    }
    PortRenderQueueWake();
}

bool LibrwQueueScreen(const RwvkScreen *draw)
{
    if (!vk::clientStream || !renderQueue)
        return false;
    if (!renderQueue->multiThread)
    {
        LibrwDrawScreen(draw);
        return true;
    }
    RwvkStreamRef ref;
    RwvkStreamResult result = rwvkStreamEnqueue(vk::clientStream, RWVK_SCREEN, draw, sizeof(*draw), &ref);
    if (result == RWVK_STREAM_FULL)
    {
        renderQueue->Flush();
        result = rwvkStreamEnqueue(vk::clientStream, RWVK_SCREEN, draw, sizeof(*draw), &ref);
    }
    if (result != RWVK_STREAM_OK)
    {
        fprintf(stderr, "rwvk: rejected screen draw (%u vertices, %u indices)\n", draw->vertexCount, draw->indexCount);
        return false;
    }
    PortRenderQueueWake();
    return true;
}

// The consumer owns the read cursor. Reset on that same thread while the
// producer is waiting at Flush, never after waking the producer.
static const RwvkDispatch *LibrwDispatchTarget()
{
    static const RwvkResourceDispatch resources = {
        LibrwBuild, LibrwInitTexture, LibrwMip, LibrwCopyBack,
        LibrwCreateTarget, LibrwSelectTarget, LibrwViewport, LibrwClear,
        LibrwStart, LibrwPresent, LibrwReadback};
    static const RwvkDispatch target = {LibrwApplyLayout, LibrwDispatchDraw, LibrwSelectTexture, LibrwSelectShader,
                                        LibrwState, LibrwClientBuffer, LibrwBindBuffer, LibrwReleaseBuffer,
                                        LibrwUploadBuffer, &resources, LibrwDrawScreen, LibrwDrawMesh,
                                        LibrwPrepareMesh, LibrwUploadGeometry, LibrwReleaseGeometry};
    return &target;
}

static bool DrainLibrw()
{
    if (!rwvkStreamPending(vk::clientStream))
        return false;
    if (!rwvkStreamDrain(vk::clientStream, LibrwDispatchTarget()))
    {
        fprintf(stderr, "rwvk: invalid stream record\n");
        abort();
    }
    return true;
}

// With no thread behind the stream, run the command here and leave the stream empty.
static RwvkStreamResult SendMesh(RwvkOp op, const void *value, uint32_t bytes)
{
    RwvkStreamRef ref;
    RwvkStreamResult result = rwvkStreamEnqueue(vk::clientStream, op, value, bytes, &ref);
    if (result == RWVK_STREAM_FULL && renderQueue->multiThread)
    {
        renderQueue->Flush();
        result = rwvkStreamEnqueue(vk::clientStream, op, value, bytes, &ref);
    }
    if (result != RWVK_STREAM_OK)
        return result;
    if (renderQueue->multiThread)
        PortRenderQueueWake();
    else
    {
        DrainLibrw();
        rwvkStreamReset(vk::clientStream);
    }
    return result;
}

bool LibrwQueueMesh(const RwvkMesh *draw)
{
    if (!vk::clientStream || !renderQueue)
        return false;
    if (SendMesh(RWVK_MESH, draw, sizeof(*draw)) == RWVK_STREAM_OK)
        return true;
    fprintf(stderr, "rwvk: rejected mesh draw (flags %05x, %u vertices, %u indices)\n", draw->flags,
            draw->vertexCount, draw->indexCount);
    return false;
}

void LibrwQueuePrepareMesh(uint32_t flags)
{
    if (vk::clientStream && renderQueue)
        SendMesh(RWVK_PREPARE_MESH, &flags, sizeof(flags));
}

void *LibrwQueueGeometry(const void *vertices, uint32_t vertexBytes, const uint16_t *indices, uint32_t indexCount)
{
    if (!vk::clientStream || !renderQueue)
        return NULL;
    RwvkGeometry geometry = {LibrwNewGeometry(), vertices, indices, vertexBytes, indexCount * 2};
    if (SendMesh(RWVK_GEOMETRY, &geometry, sizeof(geometry)) == RWVK_STREAM_OK)
        return geometry.handle;
    LibrwReleaseGeometry(geometry.handle);
    return NULL; // Too large for the stream: the caller keeps its arrays.
}

void LibrwQueueReleaseGeometry(void *handle)
{
    if (!handle)
        return;
    if (vk::clientStream && renderQueue)
        SendMesh(RWVK_RELEASE_GEOMETRY, &handle, sizeof(handle));
    else
        LibrwReleaseGeometry(handle);
}

bool LibrwWakeWorker()
{
    if (!worker) return false;
    // ApplyQueued publishes the host cursor before waking us. No consumer
    // services that queue while the stream worker owns the graphics thread.
    if (renderQueue->mainPointer != renderQueue->queueStart) {
        fprintf(stderr, "rwvk: rejected host packet %s on stream worker\n",
                renderQueue->commandNames[renderQueue->curQueueingCommand]);
        abort();
    }
    rwvkWorkerNotify(worker);
    return true;
}

static void PreserveViews()
{
    RQIndexBuffer::SetSafe();
    RQVertexBuffer::SetSafe();
}

static void WorkerBarrier(RwvkBarrier request)
{
    if (!rwvkWorkerBarrier(worker, request)) {
        fprintf(stderr, "rwvk: invalid worker barrier %u\n", unsigned(request));
        abort();
    }
}

bool LibrwJoinWorker()
{
    if (!worker) return false;
    WorkerBarrier(RWVK_STOP);
    OS_ThreadWait(GraphicsThreadHandle);
    OS_ThreadClose(GraphicsThreadHandle);
    GraphicsThreadHandle = NULL;
    RwvkWorkerStats stats;
    rwvkWorkerClose(worker, &stats);
    worker = NULL;
    if (getenv("GTASA_PORT_TRACE"))
    {
        fprintf(stderr, "rwvk: worker host bytes=%zu\n", size_t(renderQueue->mainPointer - renderQueue->queueStart));
        fprintf(stderr, "rwvk: worker joined batches=%llu finishes=%llu flushes=%llu\n",
                (unsigned long long)stats.batches, (unsigned long long)stats.finishes,
                (unsigned long long)stats.flushes);
    }
    return true;
}

bool LibrwQueueState(RQCommand cmd, unsigned a, unsigned b, unsigned c)
{
    if (!vk::clientStream || !renderQueue->multiThread)
        return false;
    static_assert(RBF_Zero == 0 && RBF_One == 1 && RBF_SrcColor == 2 && RBF_InvSrcColor == 3 &&
                  RBF_SrcAlpha == 4 && RBF_InvSrcAlpha == 5 && RBF_DstAlpha == 6 && RBF_InvDstAlpha == 7 &&
                  RBF_DstColor == 8 && RBF_InvDstColor == 9, "Unexpected blend factor order");
    static_assert(RDF_Never == 0 && RDF_Less == 1 && RDF_Equal == 2 && RDF_LEqual == 3 && RDF_Greater == 4 &&
                  RDF_NEqual == 5 && RDF_GEqual == 6 && RDF_Always == 7, "Unexpected depth comparison order");
    static_assert(RSO_Keep == 0 && RSO_Zero == 1 && RSO_Replace == 2 && RSO_IncrSat == 3 && RSO_DecrSat == 4 &&
                  RSO_Invert == 5 && RSO_Incr == 6 && RSO_Decr == 7, "Unexpected stencil operation order");
    RwvkStateKey key;
    switch (cmd)
    {
    case rqEnableDepthRead: key = RWVK_DEPTH_TEST; break;
    case rqEnableDepthWrite: key = RWVK_DEPTH_WRITE; break;
    case rqEnableBlend: key = RWVK_BLEND; break;
    case rqBlendFunc: key = RWVK_BLEND_FUNC; break;
    case rqDepthFunc: key = RWVK_DEPTH_FUNC; break;
    case rqEnableStencil: key = RWVK_STENCIL; break;
    case rqStencilFunc: key = RWVK_STENCIL_FUNC; break;
    case rqStencilOp: key = RWVK_STENCIL_OP; break;
    case rqStencilWriteMask: key = RWVK_STENCIL_WRITE_MASK; break;
    case rqSetCull: key = RWVK_CULL; break;
    case rqDisableCull: key = RWVK_DISABLE_CULL; break;
    case rqSetAlphaTest: key = RWVK_ALPHA_TEST; break;
    case rqSetZBias: key = RWVK_DEPTH_BIAS; break;
    case rqSetWindingOrder: key = RWVK_WINDING; break;
    case rqColorWriteMask: key = RWVK_COLOR_MASK; break;
    default: return false;
    }
    const RwvkStateChange change = {key, a, b, c};
    LibrwQueueCommand(RWVK_STATE, &change, sizeof(change));
    return true;
}
#endif

char *RenderQueue::ProcessCommand(char *curPointer)
{
    unsigned int command = *(unsigned int *)curPointer;
    curPointer += sizeof(unsigned int);
    unsigned short flags = command >> 16;
    RQCommand cmd = (RQCommand)(command & 0xffff);
    commands[cmd](curPointer);
    return curPointer;
}

void RenderQueue::Reset()
{
    if (useMutex)
        OS_MutexObtain(commandMutex);
    __sync_fetch_and_sub((u_native *)&mainPointer, mainPointer - queueStart);
    __sync_fetch_and_sub((u_native *)&mainWorkPointer, mainWorkPointer - queueStart);
    __sync_fetch_and_sub((u_native *)&renderPointer, renderPointer - queueStart);
    if (useMutex)
        OS_MutexRelease(commandMutex);
}

bool RenderQueue::Process()
{
    bool ret = false;
#ifdef GTASA_WITH_RWVK
    if (!worker && multiThread && vk::clientStream)
        ret = DrainLibrw();
#endif
    while (true)
    {
        if (useMutex)
            OS_MutexObtain(commandMutex);
        if (renderPointer >= mainPointer)
        {
            if (useMutex)
                OS_MutexRelease(commandMutex);
            break;
        }
        if (useMutex)
            OS_MutexRelease(commandMutex);
        renderPointer = ProcessCommand(renderPointer);
        ret = true;
    }
    return ret;
}

void RenderQueue::Flush()
{
#ifdef GTASA_WITH_RWVK
    if (worker) {
        WorkerBarrier(RWVK_FLUSH);
        return;
    }
#endif
    if (multiThread)
    {
        unsigned long long start = rateTrace ? RQ_Nanoseconds() : 0;
        // PC: seen by the queue's thread before it sleeps, or it's woken (#4654)
        __atomic_store_n(&flushQueue, true, __ATOMIC_SEQ_CST);
        PortRenderQueueWake();
        OS_SemaphoreWait(GraphicsFlushSemaphore);
        if (rateTrace)
        {
            unsigned long long waited = RQ_Nanoseconds() - start;
            rateFlushes++;
            rateMainWait += waited;
            portRateQueueFlushes++;
            portRateQueueWait += waited;
        }
    }
    else
        Reset();
}

void RenderQueue::Finish()
{
#ifdef GTASA_WITH_RWVK
    if (worker) {
        WorkerBarrier(RWVK_FINISH);
        return;
    }
#endif
    if (multiThread)
    {
        unsigned long long start = rateTrace ? RQ_Nanoseconds() : 0;
        // PC: seen by the queue's thread before it sleeps, or it's woken (#4654)
        __atomic_store_n(&finishQueue, true, __ATOMIC_SEQ_CST);
        PortRenderQueueWake();
        OS_SemaphoreWait(GraphicsFinishSemaphore);
        if (rateTrace)
        {
            unsigned long long waited = RQ_Nanoseconds() - start;
            rateFinishes++;
            rateMainWait += waited;
            portRateQueueFinishes++;
            portRateQueueWait += waited;
        }
    }
}

// PC: what wakes the queue's thread (rwmbr_os.cpp's PortRenderQueueSleep, #4654): commands, a flush, a finish or the
// kill, each stored before the main thread's PortRenderQueueWake
static bool GraphicsThreadHasWork()
{
#ifdef GTASA_WITH_RWVK
    if (rwvkStreamPending(vk::clientStream))
        return true;
#endif
    return __atomic_load_n(&KillGraphicsThread, __ATOMIC_SEQ_CST) ||
           __atomic_load_n(&renderQueue->flushQueue, __ATOMIC_SEQ_CST) ||
           __atomic_load_n(&renderQueue->finishQueue, __ATOMIC_SEQ_CST) ||
           __atomic_load_n(&renderQueue->renderPointer, __ATOMIC_SEQ_CST) <
               __atomic_load_n(&renderQueue->mainPointer, __ATOMIC_SEQ_CST);
}

unsigned int GraphicsThread(void *data)
{
    OS_ThreadMakeCurrent();
    OS_ThreadSetValue(renderQueue);
#ifdef GTASA_WITH_RWVK
    if (worker) {
        if (!rwvkWorkerRun(worker)) {
            fprintf(stderr, "rwvk: invalid worker stream\n");
            abort();
        }
        OS_ThreadUnmakeCurrent();
        return 0;
    }
#endif
    while (!__atomic_load_n(&KillGraphicsThread, __ATOMIC_SEQ_CST))
    {
        if (IsAndroidPaused)
        {
            OS_ThreadUnmakeCurrent();
            while (IsAndroidPaused)
                OS_ThreadSleep(10000);
            OS_ThreadMakeCurrent();
        }
        bool processed = renderQueue->Process();
        if (__atomic_load_n(&renderQueue->flushQueue, __ATOMIC_SEQ_CST))
        {
            renderQueue->Process();
            RQIndexBuffer::SetSafe();
            RQVertexBuffer::SetSafe();
#ifdef GTASA_WITH_RWVK
            if (vk::clientStream && !rwvkStreamReset(vk::clientStream))
            {
                fprintf(stderr, "rwvk: invalid stream reset with outstanding references\n");
                abort();
            }
#endif
            renderQueue->Reset();
            __atomic_store_n(&renderQueue->flushQueue, false, __ATOMIC_SEQ_CST);
            OS_SemaphorePost(GraphicsFlushSemaphore);
        }
        if (__atomic_load_n(&renderQueue->finishQueue, __ATOMIC_SEQ_CST))
        {
            renderQueue->Process();
            __atomic_store_n(&renderQueue->finishQueue, false, __ATOMIC_SEQ_CST);
            OS_SemaphorePost(GraphicsFinishSemaphore);
        }
        if (!processed)
        {
            unsigned long long start = rateTrace ? RQ_Nanoseconds() : 0;
            // PC: sleeps until there is work (Android's: OS_ThreadSleep(30))
            PortRenderQueueSleep(GraphicsThreadHasWork);
            if (rateTrace)
            {
                rateSleeps++;
                rateIdle += RQ_Nanoseconds() - start;
            }
        }
        if (rateTrace)
            TraceRate();
    }
    OS_ThreadUnmakeCurrent();
    return 0;
}

void RenderQueue::Initialize()
{
    renderQueue = new RenderQueue();
    rateTrace = getenv("GTASA_PORT_RATE") != NULL;
    if (renderQueue->multiThread)
    {
        OS_ThreadUnmakeCurrent();
#ifdef GTASA_WITH_RWVK
        // Keep the host's rate instrumentation on its original worker.
        const char *setting = getenv("GTASA_LIBRW_WORKER");
#ifdef GTASA_LIBRW_ONLY_VULKAN
        const bool wanted = !setting || strcmp(setting, "0");
#else
        const bool wanted = setting && !strcmp(setting, "1");
#endif
        if (vk::clientStream && !rateTrace && wanted) {
            worker = rwvkStreamWorkerOpen(vk::clientStream, LibrwDispatchTarget(), PreserveViews);
            if (!worker) {
                fprintf(stderr, "rwvk: worker allocation failed\n");
                abort();
            }
        }
        if (!worker)
#endif
        {
            GraphicsFlushSemaphore = OS_SemaphoreCreate();
            GraphicsFinishSemaphore = OS_SemaphoreCreate();
        }
        GraphicsThreadHandle = OS_ThreadLaunch(GraphicsThread, NULL, 2, "RenderQueue", 0, OSTP_MAX);
    }
}

void RenderQueue::Kill()
{
#ifdef GTASA_WITH_RWVK
    if (worker) {
        renderQueue->Flush();
        LibrwJoinWorker();
        renderQueue->multiThread = false;
    }
#endif
    if (renderQueue->multiThread)
    {
        __atomic_store_n(&KillGraphicsThread, true, __ATOMIC_SEQ_CST);
        PortRenderQueueWake();  // PC: #4654
        OS_ThreadWait(GraphicsThreadHandle);
        OS_ThreadClose(GraphicsThreadHandle);
        GraphicsThreadHandle = NULL;
    }
    delete renderQueue;
}

void RQ_CheckThread()
{
}

void RQ_Command_rqFree(char *&qData)
{
    void *ptr = RQ_PopFromQueue<void *>(qData);
    free(ptr);
}

void RQ_Command_rqCopy(char *&qData)
{
    void *destPtr = RQ_PopFromQueue<void *>(qData);
    void *srcPtr = RQ_PopFromQueue<void *>(qData);
    unsigned int size = RQ_PopFromQueue<unsigned int>(qData);
    memcpy(destPtr, srcPtr, size);
}
