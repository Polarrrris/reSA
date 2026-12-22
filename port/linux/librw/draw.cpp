#include "draw.h"
#include "../renderer/draw_state.h"
#include "../renderer/render_state.h"
#include <vector>

// Im3D: one draw of the reader's expanded vertices, in the world of its matrix.
static std::vector<LibrwDrawVertex> batch;
static uint32_t primitive;
static bool textured;

static int beginDraw(LibrwTopology topology, int alpha, const float *matrix)
{
    if (unsigned(topology) > LIBRW_TRIANGLE_FAN) return 0;
    PortSetState(rwRENDERSTATEVERTEXALPHAENABLE, alpha != 0);
    if (matrix) PortSetWorld(reinterpret_cast<const RwMatrix *>(matrix));
    primitive = topology + rwPRIMTYPELINELIST;
    textured = false;
    batch.clear();
    return 1;
}

static void vertices(const LibrwDrawVertex *span, unsigned count, int hasCoordinates)
{
    textured |= hasCoordinates != 0;
    batch.insert(batch.end(), span, span + count);
}

static void endDraw(int popMatrix)
{
    RwvkMeshLayout layout = {};
    layout.stride = sizeof(LibrwDrawVertex);
    PortSetInput(layout, RWVK_IN_POSITION, VK_FORMAT_R32G32B32_SFLOAT, offsetof(LibrwDrawVertex, xyz));
    PortSetInput(layout, RWVK_IN_COLOR, VK_FORMAT_R8G8B8A8_UNORM, offsetof(LibrwDrawVertex, rgba));
    if (textured) PortSetInput(layout, RWVK_IN_TEXCOORD0, VK_FORMAT_R32G32_SFLOAT, offsetof(LibrwDrawVertex, uv));
    PortDrawVertices(primitive, batch.data(), uint32_t(batch.size()), NULL, 0, layout);
    if (popMatrix) PortSetWorld(NULL);
}

extern "C" const LibrwDrawSink *PortImmediateSink(void)
{
    static const LibrwDrawSink sink = {beginDraw, vertices, endDraw};
    return &sink;
}
