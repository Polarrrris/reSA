// Exercise the producer against a recording queue. No window or GPU required.
#include "glue/renderer_glue.h"
#include "RWMBR/SDK/rq/RQRenderTarget.h"
#include "RWMBR/SDK/rq/RenderQueue.h"
#include "stream.h"
#include <cassert>
#include <cstdio>
#include <string>

extern "C" { int skipFrame; }
static std::string trace;
static bool smooth;
static int flags;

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
void RenderQueue::Finish() { trace += '|'; }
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
bool LibrwThreaded() { return renderQueue->multiThread; }
void LibrwQueueCommand(RwvkOp op, const void *data, uint32_t bytes)
{
    assert(op == RWVK_PRESENT && bytes == sizeof(unsigned) && *static_cast<const unsigned *>(data) == 0);
    trace += 'V';
}

static void checkFrames()
{
    RenderQueue queue;
    renderQueue = &queue;
    for (int bits = 0; bits < 16; ++bits) {
        queue.multiThread = bits & 1;
        smooth = bits & 2;
        flags = ((bits & 4) ? rwRASTERFLIPWAITVSYNC : 0) | ((bits & 8) ? 0x100 : 0);
        skipFrame = 2;
        for (int left = 2; left >= 0; --left) {
            std::string expected = "|";
            if (!left) {
                expected += "FGS";
                expected += queue.multiThread ? 'V' : 'Q';
            }
            expected += 'D';
            trace.clear();
            assert(PortShowRaster(NULL, NULL, flags));
            assert(trace == expected && skipFrame == (left ? left - 1 : 0));
            assert(queue.mainWorkPointer == queue.queueStart);
        }
    }
    renderQueue = NULL;
    puts("48 frame transitions passed");
}

int main() { checkFrames(); }
