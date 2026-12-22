// Exercise the producer against a recording queue. No window or GPU required.
#include "glue/renderer_glue.h"
#include "RWMBR/SDK/gl2toes2/emuinternal.h"
#include "RWMBR/SDK/rq/RQBuffer.h"
#include "RWMBR/SDK/rq/RQRenderTarget.h"
#ifdef GTASA_WITH_RWVK
#include "stream.h"
#endif
#include <cassert>
#include <cstdio>
#include <string>

extern "C" { int skipFrame; }
static std::string trace;
static bool alternate, nextAlternate, smooth;
static int flags;

int emu_IsAltRenderTarget() { return alternate; }
void emu_SwapAltRenderTarget() { trace += 'A'; }
void emu_BindAltRenderTarget() { trace += 'B'; }
void RQRenderTarget::Select(RQRenderTarget *target, bool force)
{
    assert(!target && force);
    trace += 'D';
}
void PortRendererSetSwapFlags(RwInt32 value) { assert(value == flags); trace += 'F'; }
extern "C" int PortSmoothGradients() { trace += 'G'; return smooth ? 2 : 0; }
void PortRendererSetSmoothGradients(bool value) { assert(value == smooth); trace += 'S'; }

static RQCommand words[512];
RenderQueue *renderQueue;
RenderQueue::RenderQueue()
{
    useMutex = multiThread = false;
    mainPointer = mainWorkPointer = queueStart = reinterpret_cast<char *>(words);
    queueEnd = queueStart + sizeof(words);
}
RenderQueue::~RenderQueue() {}
void RenderQueue::Finish() { trace += '|'; alternate = nextAlternate; }
void RenderQueue::Flush() { assert(false); }
void OS_MutexObtain(OSMutex) { assert(false); }
void OS_MutexRelease(OSMutex) { assert(false); }
bool RenderQueue::Process()
{
    assert(mainPointer == queueStart + sizeof(RQCommand) && words[0] == rqSwapBuffers);
    mainPointer = mainWorkPointer = queueStart;
    trace += 'Q';
    return true;
}
void PortRenderQueueWake() { renderQueue->Process(); }
#ifdef GTASA_WITH_RWVK
bool LibrwThreaded() { return renderQueue->multiThread; }
void LibrwQueueCommand(RwvkOp op, const void *data, uint32_t bytes)
{
    assert(op == RWVK_PRESENT && bytes == sizeof(unsigned) && *static_cast<const unsigned *>(data) == 0);
    trace += 'V';
}
#endif

static void checkFrames()
{
    RenderQueue queue;
    renderQueue = &queue;
    for (int bits = 0; bits < 64; ++bits) {
        queue.multiThread = bits & 1;
        alternate = bits & 2;
        nextAlternate = bits & 4;
        smooth = bits & 8;
        flags = ((bits & 16) ? rwRASTERFLIPWAITVSYNC : 0) | ((bits & 32) ? 0x100 : 0);
        skipFrame = 2;
        for (int left = 2; left >= 0; --left) {
            std::string expected = alternate ? "A|" : "|";
            if (!left) {
                expected += "FGS";
#ifdef GTASA_WITH_RWVK
                expected += queue.multiThread ? 'V' : 'Q';
#else
                expected += 'Q';
#endif
            }
            expected += nextAlternate ? 'B' : 'D';
            trace.clear();
            assert(PortShowRaster(NULL, NULL, flags));
            assert(trace == expected && skipFrame == (left ? left - 1 : 0));
            assert(queue.mainWorkPointer == queue.queueStart);
        }
    }
    renderQueue = NULL;
    puts("192 frame transitions passed");
}

// Use the actual stored-array owner, including its preallocated buffer pages.
void emu_ArraysShareResource(GLboolean);
static int vertices, indices, uploads;
RQVertexBuffer *RQVertexBuffer::Create(const void *, unsigned) { ++vertices; return new RQVertexBuffer; }
RQIndexBuffer *RQIndexBuffer::Create(RQIndexBufferFormat f, const void *, unsigned) { ++indices; return new RQIndexBuffer(f); }
void RQVertexBuffer::Delete(RQVertexBuffer *p) { --vertices; delete p; }
void RQIndexBuffer::Delete(RQIndexBuffer *p) { --indices; delete p; }
void RQVertexBuffer::Update(const void *, unsigned) { ++uploads; }
void RQIndexBuffer::Update(const void *, unsigned) { ++uploads; }
void RQVertexState::Delete(RQVertexState *) { assert(false); }

static void checkRelease()
{
    float data[4] = {};
    GLushort elements[2] = {};
    emu_ArraysReset();
    emu_ArraysVertex(data, sizeof(data), 1, sizeof(data));
    emu_ArraysIndices(elements, GL_UNSIGNED_SHORT, 2);
    emu_ArraysShareResource(true);
    u_native first = emu_ArraysStore(false, false);
    u_native middle = emu_ArraysStore(false, false);
    u_native last = emu_ArraysStore(false, false);
    emu_ArraysShareResource(false);
    emu_ArraysDelete(middle);
    emu_ArraysDelete(last);
    assert(!uploads && vertices && indices);
    // A non-shared allocation constructs the surviving batch and its own.
    u_native separate = emu_ArraysStore(false, false);
    assert(uploads == 4);
    emu_ArraysDelete(separate);
    assert(vertices && indices);
    emu_ArraysDelete(first);
    assert(!vertices && !indices);

    emu_ArraysShareResource(true);
    u_native only = emu_ArraysStore(false, false);
    emu_ArraysDelete(only);
    emu_ArraysShareResource(false);
    assert(!vertices && !indices && uploads == 4);
    emu_ArraysReset();
    puts("Shared array cancellation and final release passed");
}

int main()
{
    checkFrames();
    checkRelease();
}
