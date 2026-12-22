// Exercise both device callbacks and the raster rectangle with a recording stream.
// The emulator's matrix stack is only the oracle for the transform.
#include "screen.h"
#include "vulkan/queue.h"
#include "RWMBR/SDK/gl2toes2/emuinternal.h"
#include "RWMBR/SDK/rq/RQMatrix.h"
#include <cassert>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>

static RwGlobals globals = {};
void *RwEngineInstance = &globals;
static RwIm2DVertex input[4];
static RwImVertexIndex order[] = {3, 2, 0, 1};
static unsigned draws, material;
static bool full;
static RwvkScreen last;
static RwIm2DVertex copied[4];

unsigned PortScreenMaterial(float fog[4], float *alphaRef)
{
    for (int i = 0; i < 4; ++i) fog[i] = .125f * (i + 1);
    *alphaRef = .25f;
    return material;
}
RwvkStreamResult PortTrySend(RwvkOp op, const void *record, uint32_t bytes)
{
    assert(op == RWVK_SCREEN && bytes == sizeof(last));
    memcpy(&last, record, bytes);
    assert(last.vertexCount == 4);
    memcpy(copied, last.vertices, sizeof(copied));
    if (full) return RWVK_STREAM_INVALID;
    ++draws;
    return RWVK_STREAM_OK;
}

static RQMatrix Oracle(const RwRaster *target)
{
    emu_glMatrixMode(GL_PROJECTION);
    emu_glLoadIdentity();
    const double inside = 1.0 - 1.0 / 1048576.0;
    emu_glScaled(1, 1, 2 * inside);
    emu_glTranslated(0, 0, -0.5);
    if (target) {
        const double bias = 0.5 - 1.0 / 128.0;
        const double y = target->cType == rwRASTERTYPECAMERATEXTURE ? 2.0 : -2.0;
        emu_glScaled(2.0 / target->width, y / target->height, 1);
        emu_glTranslated(bias - 0.5 * target->width, bias - 0.5 * target->height, 0);
    }
    return *GetCurrentProjectionMatrix();
}

static void Check(const RwRaster *target, unsigned type, bool indexed)
{
    const RQMatrix m = Oracle(target);
    const RwvkScreenBlock &b = last.block;
    assert(b.scale[0] == m.f11 && b.scale[1] == m.f22 && b.offset[0] == m.f14 && b.offset[1] == m.f24);
    // GL's -1..1 depth, mapped to Vulkan's 0..1.
    assert(fabsf(b.scale[2] - m.f33 * .5f) < 1e-7f && fabsf(b.offset[2] - (m.f34 + 1) * .5f) < 1e-7f);
    assert(b.offset[2] > 0 && b.scale[2] + b.offset[2] < 1);
    assert(b.fog[0] == .125f && b.fog[3] == .5f && b.alphaRef == .25f);
    assert(last.primitive == type && last.flags == material && last.vertices == input);
    assert(last.indices == (indexed ? order : NULL) && last.indexCount == (indexed ? 4u : 0u));
}

int main()
{
    RwDevice device = {};
    PortInitIm2D(&device);
    RwCamera camera = {};
    RwRaster raster = {}, parent = {};
    parent.parent = &parent;
    parent.width = 1280;
    parent.height = 800;
    raster.parent = &parent;
    camera.frameBuffer = &raster;
    const int sizes[][2] = {{321, 181}, {1280, 800}, {640, 480}, {1, 1}};
    for (const auto &size : sizes)
        for (int target = 0; target < 3; ++target) {
            raster.width = size[0];
            raster.height = size[1];
            RWSRCGLOBAL(curCamera) = target ? &camera : NULL;
            raster.cType = target == 2 ? rwRASTERTYPECAMERATEXTURE : rwRASTERTYPECAMERA;
            for (unsigned t = 1; t < 6; ++t) {
                material = t % 4;
                assert(device.fpIm2DRenderPrimitive(RwPrimitiveType(t), input, 4));
                Check(target ? &raster : NULL, t, false);
                assert(device.fpIm2DRenderIndexedPrimitive(RwPrimitiveType(t), input, 4, order, 4));
                Check(target ? &raster : NULL, t, true);
            }
        }
    assert(draws == 120);
    const auto submit = device.fpIm2DRenderIndexedPrimitive;
    const RwPrimitiveType fan = rwPRIMTYPETRIFAN;
    assert(!submit(fan, input, 4, NULL, 4));
    assert(!submit(fan, input, 4, order, -1) && !submit(fan, input, 4, order, 0));
    assert(!submit(fan, input, 3, order, 4) && !submit(fan, input, 0, order, 4));
    assert(!submit(rwPRIMTYPEPOINTLIST, input, 4, order, 4) && !submit(rwPRIMTYPENAPRIMTYPE, input, 4, order, 4));
    assert(!device.fpIm2DRenderPrimitive(fan, NULL, 4) && !device.fpIm2DRenderPrimitive(fan, input, INT_MIN));
    raster.width = 0;
    assert(!submit(fan, input, 4, order, 4));
    camera.frameBuffer = NULL;
    assert(!submit(fan, input, 4, order, 4));
    RWSRCGLOBAL(curCamera) = NULL;
    RwEngineInstance = NULL;
    assert(!submit(fan, input, 4, order, 4));
    RwEngineInstance = &globals;
    assert(draws == 120);
    full = true;
    assert(!submit(fan, input, 4, order, 4));
    full = false;

    const LibrwRasterQuad q = {-1, 1, 2, -2, .25f, .5f, .5f, .25f, TRUE};
    assert(PortScreenQuad(&q) && draws == 121);
    assert(last.primitive == 5 && last.flags == RWVK_SCREEN_TEXTURED && !last.indices && !last.indexCount);
    assert(last.block.scale[0] == 1 && last.block.scale[1] == 1 && !last.block.offset[0] && !last.block.fog[3]);
    const float expected[][4] = {{-1, 1, .25f, .5f}, {-1, -1, .25f, .75f}, {1, -1, .75f, .75f}, {1, 1, .75f, .5f}};
    for (int i = 0; i < 4; ++i)
        assert(copied[i].x == expected[i][0] && copied[i].y == expected[i][1] && copied[i].u == expected[i][2] &&
               copied[i].v == expected[i][3] && copied[i].emissiveColor == 0xffffffff);
    puts("120 screen draws, transforms, rejection and the raster rectangle passed");
}
