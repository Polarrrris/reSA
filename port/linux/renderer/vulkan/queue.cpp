#include "queue.h"
#include "host.h"
#include "vkworker.h"
#include "../../platform/platform.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <thread>
#include <time.h>

RwvkStream *vk::stream;
static RwvkWorker *worker;
static std::thread *renderThread;

// $GTASA_PORT_RATE: what the main thread waited for, once a second.
static bool rate;
static struct { unsigned flushes, finishes; unsigned long long waited, start; } rates;

unsigned long long vk::Nanoseconds()
{
    timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec * 1000000000ull + now.tv_nsec;
}

static const RwvkDispatch dispatch = {
    vk::RenderState, vk::BindTexture, vk::DrawScreen, vk::DrawMesh, vk::PrepareMesh, vk::UploadGeometry,
    vk::ReleaseGeometry, vk::InitTexture, vk::UploadMip, vk::CopyBack, vk::CreateTarget, vk::SelectTarget,
    vk::SetViewport, vk::Clear, vk::Present, vk::Readback};

bool PortQueueOpen()
{
    if (vk::stream) return true;
    rate = getenv("GTASA_PORT_RATE") != NULL;
    vk::stream = rwvkStreamOpen(4u << 20);
    if (!vk::stream) return false;
    const char *setting = getenv("GTASA_LIBRW_WORKER");
    if (setting && !strcmp(setting, "0")) return true;
    worker = rwvkStreamWorkerOpen(vk::stream, &dispatch);
    if (!worker) return false;
    renderThread = new std::thread([] {
        pthread_setname_np(pthread_self(), "Render");
        if (!rwvkWorkerRun(worker)) {
            fprintf(stderr, "rwvk: invalid stream record\n");
            abort();
        }
    });
    return true;
}

bool PortQueueIsOpen() { return vk::stream != NULL; }
bool PortQueueThreaded() { return worker != NULL; }

static void Report()
{
    const unsigned long long now = vk::Nanoseconds();
    if (!rates.start) rates.start = now;
    if (now - rates.start < 1000000000ull) return;
    const double seconds = (now - rates.start) / 1e9;
    fprintf(stderr, "rq: %.0f flushes %.0f finishes a second; main thread waited %.0f ms\n", rates.flushes / seconds,
            rates.finishes / seconds, rates.waited / 1e6 / seconds);
    rates = {0, 0, 0, now};
}

// The window system's events are read during a long wait, so the window keeps answering its compositor.
static void KeepAlive() { PortWindowKeepAlive("a wait on the render thread"); }

static void Wait(RwvkBarrier request)
{
    if (!worker) return;
    const unsigned long long start = rate ? vk::Nanoseconds() : 0;
    PortWaitNote("the render thread: a flush or finish");
    if (!rwvkWorkerBarrier(worker, request, KeepAlive)) {
        fprintf(stderr, "rwvk: invalid barrier %u\n", unsigned(request));
        abort();
    }
    PortWaitNote(NULL);
    if (!rate) return;
    const unsigned long long waited = vk::Nanoseconds() - start;
    (request == RWVK_FLUSH ? rates.flushes : rates.finishes)++;
    (request == RWVK_FLUSH ? portRateQueueFlushes : portRateQueueFinishes)++;
    rates.waited += waited;
    portRateQueueWait += waited;
    Report();
}

void PortFinish() { Wait(RWVK_FINISH); }
void PortFlush() { Wait(RWVK_FLUSH); }

RwvkStreamResult PortTrySend(RwvkOp op, const void *record, uint32_t bytes)
{
    if (!vk::stream) return RWVK_STREAM_INVALID;
    RwvkStreamRef ref;
    RwvkStreamResult result = rwvkStreamEnqueue(vk::stream, op, record, bytes, &ref);
    if (result == RWVK_STREAM_FULL && worker) {
        PortFlush();
        result = rwvkStreamEnqueue(vk::stream, op, record, bytes, &ref);
    }
    if (result != RWVK_STREAM_OK) return result;
    if (worker)
        rwvkWorkerNotify(worker);
    else if (!rwvkStreamDrain(vk::stream, &dispatch) || !rwvkStreamReset(vk::stream)) {
        fprintf(stderr, "rwvk: invalid stream record\n");
        abort();
    }
    return result;
}

void PortSend(RwvkOp op, const void *record, uint32_t bytes)
{
    if (PortTrySend(op, record, bytes) == RWVK_STREAM_OK) return;
    fprintf(stderr, "rwvk: rejected command %u (%u bytes)\n", unsigned(op), bytes);
    abort();
}

void PortQueueClose()
{
    if (!worker) return;
    PortFlush();
    Wait(RWVK_STOP);
    renderThread->join();
    delete renderThread;
    renderThread = NULL;
    RwvkWorkerStats stats;
    rwvkWorkerClose(worker, &stats);
    worker = NULL;
    if (vk::trace)
        fprintf(stderr, "rwvk: worker joined batches=%llu finishes=%llu flushes=%llu\n", (unsigned long long)stats.batches,
                (unsigned long long)stats.finishes, (unsigned long long)stats.flushes);
}
