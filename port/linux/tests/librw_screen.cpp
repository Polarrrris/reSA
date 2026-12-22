// Exercise both device callbacks with real matrix stacks and a recording array sink.
#include "display_abi.h"
#include "RWMBR/SDK/gl2toes2/emuinternal.h"
#include "RWMBR/SDK/rq/RQMatrix.h"
#include <cassert>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>

void PortInitIm2D(RwDevice *);
static RwGlobals globals = {};
void *RwEngineInstance = &globals;
static char storage[4096];
RenderQueue *renderQueue;
RenderQueue::RenderQueue() { queueStart = storage; queueEnd = storage + sizeof(storage); }
RenderQueue::~RenderQueue() {}
static RwIm2DVertex input[4], packed[4];
static RwImVertexIndex order[] = {3, 2, 0, 1};
static RwPrimitiveType topology;
static bool borrowed, indexed, rejectPack;
static unsigned draws, attributes, packs;
static GLenum mode;
static RQMatrix projection;
static const char *backend = "gles2";
const char *PortRenderSelected() { return backend; }

RwIm2DVertex *LibrwPackIm2D(RwPrimitiveType type, const RwIm2DVertex *v, RwInt32 n)
{
    ++packs;
    if (rejectPack) return NULL;
    assert(!borrowed && v == input && n == 4 && topology == type);
    return packed;
}
void emu_ArraysReset() { attributes = 0; }
void emu_ArraysVertex(void *v, unsigned bytes, unsigned n, unsigned stride)
{
    assert(!borrowed && v == packed && bytes == sizeof(packed) && n == 4 && stride == 28);
    attributes |= 1;
}
void emu_ArraysIndices(void *p, GLenum type, unsigned n)
{
    assert(indexed && p == order && type == GL_UNSIGNED_SHORT && n == 4);
    attributes |= 2;
}
void emu_ArraysVertexAttrib(unsigned slot, int components, GLenum type, GLboolean norm, GLsizei offset)
{
    if (slot == 0) assert(components == 3 && type == GL_FLOAT && !norm && !offset);
    else if (slot == 1) assert(components == 2 && type == GL_FLOAT && !norm && offset == 20);
    else assert(slot == 3 && components == 4 && type == GL_UNSIGNED_BYTE && norm && offset == 16);
    attributes |= 4u << slot;
}
static void record()
{
    // A flipped axis can produce negative zero in the off-diagonal entries.
    for (int i = 0; i < 16; ++i) assert(GetCurrentProjectionMatrix()->arr[i] == projection.arr[i]);
    assert(*GetCurrentViewMatrix() == RQMatrix::Identity);
    assert(*GetCurrentObjectMatrix() == RQMatrix::Identity);
    ++draws;
}
void emu_ArraysDrawCurrent(GLenum primitive)
{
    assert(primitive == mode && attributes == (1u | (indexed ? 2u : 0u) | 4u | 8u | 32u));
    record();
}
void emu_QueueIm2D(unsigned primitive, const void *v, unsigned n, const void *i, unsigned count)
{
    assert(borrowed && primitive == unsigned(topology) && v == input && n == 4);
    assert(i == (indexed ? order : NULL) && count == (indexed ? 4u : 0u));
    record();
}

static void exercise(RwDevice &device)
{
    RwCamera camera = {};
    RwRaster raster = {}, parent = {};
    parent.parent = &parent;
    parent.width = 1280;
    parent.height = 800;
    raster.parent = &parent;
    raster.width = 321;
    raster.height = 181;
    camera.frameBuffer = &raster;
    RQMatrix *current[] = {GetCurrentProjectionMatrix(), GetCurrentViewMatrix(), GetCurrentObjectMatrix()};
    for (int i = 0; i < 3; ++i) current[i]->f14 = float(i + 5);
    const GLenum modes[] = {GL_LINES, GL_LINE_STRIP, GL_TRIANGLES, GL_TRIANGLE_STRIP, GL_TRIANGLE_FAN};
    unsigned before = draws, oldPacks = packs;
    for (int target = 0; target < 3; ++target) {
        RWSRCGLOBAL(curCamera) = target ? &camera : NULL;
        raster.cType = target == 2 ? rwRASTERTYPECAMERATEXTURE : rwRASTERTYPECAMERA;
        projection = RQMatrix::Identity;
        projection.f33 = 2.0f - 1.0f / 524288;
        projection.f34 = -0.5f * projection.f33;
        if (target) {
            projection.f11 = 2.0f / 321;
            projection.f22 = (target == 2 ? 2.0f : -2.0f) / 181;
            projection.f14 = projection.f11 * (-160.5f + 63.0f / 128);
            projection.f24 = projection.f22 * (-90.5f + 63.0f / 128);
        }
        for (unsigned t = 0; t < 5; ++t) {
            topology = RwPrimitiveType(t + 1);
            mode = modes[t];
            indexed = false;
            assert(device.fpIm2DRenderPrimitive(topology, input, 4));
            indexed = true;
            assert(device.fpIm2DRenderIndexedPrimitive(topology, input, 4, order, 4));
            assert(GetCurrentProjectionMatrix() == current[0] && GetCurrentViewMatrix() == current[1] &&
                   GetCurrentObjectMatrix() == current[2]);
            for (int i = 0; i < 3; ++i) assert(current[i]->f14 == float(i + 5));
        }
    }
    assert(draws == before + 30 && packs == oldPacks + (borrowed ? 0 : 30));
    puts(borrowed ? "30 raw draws passed" : "30 packed draws passed");
    RWSRCGLOBAL(curCamera) = NULL;
    const auto submit = device.fpIm2DRenderIndexedPrimitive;
    assert(!submit(topology, input, 4, NULL, 4));
    assert(!submit(topology, input, 4, order, -1));
    assert(!submit(topology, input, 4, order, INT_MAX));
    assert(!submit(topology, input, INT_MAX, order, 4));
    assert(!submit(topology, input, 3, order, 4));
    assert(!submit(rwPRIMTYPEPOINTLIST, input, 4, order, 4));
    assert(!device.fpIm2DRenderPrimitive(topology, NULL, 4));
    RWSRCGLOBAL(curCamera) = &camera;
    raster.width = 0;
    assert(!submit(topology, input, 4, order, 4));
    RWSRCGLOBAL(curCamera) = NULL;
    assert(packs == oldPacks + (borrowed ? 0 : 30));
    if (!borrowed) {
        rejectPack = true;
        assert(!submit(topology, input, 4, order, 4));
        rejectPack = false;
    }
    assert(draws == before + 30 && GetCurrentProjectionMatrix() == current[0]);
}

int main()
{
    RenderQueue queue;
    renderQueue = &queue;
    RwDevice device = {};
    setenv("GTASA_LIBRW_VK", "1", 1);
    PortInitIm2D(&device);
    exercise(device);
#ifdef GTASA_WITH_RWVK
    backend = "vulkan";
    borrowed = true;
    PortInitIm2D(&device);
    exercise(device);
#endif
    puts("Im2D matrix restore, routing and rejection passed");
}
