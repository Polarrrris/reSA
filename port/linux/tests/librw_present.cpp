// The order of a frame's end against a recording queue. No window or GPU required.
#include "glue/renderer_glue.h"
#include "vkrenderer.h"
#include <cassert>
#include <cstdio>
#include <string>

extern "C" { int skipFrame; }
static std::string trace;
static bool smooth;
static int flags;

void rwvkSelectTarget(RwvkTarget *target, bool force)
{
    assert(!target && force);
    trace += 'D';
}
void PortRendererSetSwapFlags(RwInt32 value) { assert(value == flags); trace += 'F'; }
void PortTakePs2Options() { trace += 'P'; }
extern "C" int PortSmoothGradients() { trace += 'G'; return smooth ? 2 : 0; }
void PortRendererSetSmoothGradients(bool value) { assert(value == smooth); trace += 'S'; }
void rwvkFinish() { trace += '|'; }
void rwvkSend(RwvkOp op, const void *data, uint32_t bytes)
{
    assert(op == RWVK_PRESENT && bytes == sizeof(unsigned) && *static_cast<const unsigned *>(data) == 0);
    trace += 'V';
}

int main()
{
    for (int bits = 0; bits < 8; ++bits) {
        smooth = bits & 1;
        flags = ((bits & 2) ? rwRASTERFLIPWAITVSYNC : 0) | ((bits & 4) ? 0x100 : 0);
        skipFrame = 2;
        for (int left = 2; left >= 0; --left) {
            trace.clear();
            assert(PortShowRaster(NULL, NULL, flags));
            assert(trace == (left ? "|D" : "|FGSPVD") && skipFrame == (left ? left - 1 : 0));
        }
    }
    puts("24 frame transitions passed");
}
