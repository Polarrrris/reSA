// Renderer end of the reader's Im2D device. The reader installs line and triangle dispatch.
// Each draw carries its own transform, fog and alpha test to the Vulkan stream.
#include "screen.h"
#include "vulkan/queue.h"
#include <cstddef>
#include <cstdio>
#include <cstring>

static bool Send(const RwvkScreen &draw)
{
    if (PortTrySend(RWVK_SCREEN, &draw, sizeof(draw)) == RWVK_STREAM_OK) return true;
    fprintf(stderr, "rwvk: rejected 2D draw (%u vertices, %u indices)\n", draw.vertexCount, draw.indexCount);
    return false;
}

namespace {
static_assert(sizeof(RwIm2DVertex) == RWVK_SCREEN_VERTEX && offsetof(RwIm2DVertex, emissiveColor) == 16 &&
              offsetof(RwIm2DVertex, u) == 20 && sizeof(RwImVertexIndex) == 2, "PC Im2D layout");
static_assert(rwPRIMTYPELINELIST == 1 && rwPRIMTYPEPOLYLINE == 2 && rwPRIMTYPETRILIST == 3 &&
              rwPRIMTYPETRISTRIP == 4 && rwPRIMTYPETRIFAN == 5, "Im2D topology order");
static_assert(PORT_SCREEN_TEXTURED == RWVK_SCREEN_TEXTURED && PORT_SCREEN_ALPHA_TEST == RWVK_SCREEN_ALPHA_TEST,
              "Screen flags");

void Transform(const RwRaster *target, RwvkScreenBlock &block)
{
    // Map PC depth [0,1] just inside the clip planes (#4931).
    const double inside = 1.0 - 1.0 / 1048576.0;
    block.scale[0] = block.scale[1] = 1;
    block.scale[2] = float(inside);
    block.offset[2] = float(0.5 * (1.0 - inside));
    if (!target) return;
    // Use the camera view, not its parent. Stay 1/128 pixel off the
    // half-pixel tie on flipped targets (#4744, #4735).
    const double bias = 0.5 - 1.0 / 128.0;
    const double y = target->cType == rwRASTERTYPECAMERATEXTURE ? 2.0 : -2.0;
    block.scale[0] = float(2.0 / target->width);
    block.scale[1] = float(y / target->height);
    block.offset[0] = block.scale[0] * float(bias - 0.5 * target->width);
    block.offset[1] = block.scale[1] * float(bias - 0.5 * target->height);
}

RwBool Submit(RwPrimitiveType type, RwIm2DVertex *vertices, RwInt32 count, RwImVertexIndex *indices, RwInt32 n)
{
    if (!RwEngineInstance || type < rwPRIMTYPELINELIST || type > rwPRIMTYPETRIFAN || !vertices || count <= 0 ||
        n < 0 || (n && !indices)) return FALSE;
    for (int i = 0; i < n; ++i)
        if (indices[i] >= count) return FALSE;
    const RwCamera *camera = RwCameraGetCurrentCamera();
    const RwRaster *target = camera ? RwCameraGetRaster(camera) : NULL;
    if (camera && (!target || target->width <= 0 || target->height <= 0)) return FALSE;
    RwvkScreen draw = {};
    draw.primitive = type;
    draw.vertices = vertices;
    draw.vertexCount = count;
    draw.indices = n ? indices : NULL;
    draw.indexCount = n;
    draw.flags = PortScreenMaterial(draw.block.fog, &draw.block.alphaRef);
    Transform(target, draw.block);
    return Send(draw);
}

RwBool Primitive(RwPrimitiveType type, RwIm2DVertex *vertices, RwInt32 count)
{
    return Submit(type, vertices, count, NULL, 0);
}

RwBool Indexed(RwPrimitiveType type, RwIm2DVertex *vertices, RwInt32 count, RwImVertexIndex *indices, RwInt32 n)
{
    return n > 0 && Submit(type, vertices, count, indices, n);
}
} // namespace

bool PortScreenQuad(const LibrwRasterQuad *q)
{
    RwIm2DVertex v[4];
    memset(v, 0, sizeof(v));
    for (int i = 0; i < 4; ++i) {
        const bool right = i > 1, far = i == 1 || i == 2;
        v[i].x = right ? q->x + q->width : q->x;
        v[i].y = far ? q->y + q->height : q->y;
        v[i].u = right ? q->u + q->du : q->u;
        v[i].v = far ? q->v + q->dv : q->v;
        v[i].rhw = 1;
        v[i].emissiveColor = 0xffffffff;
    }
    RwvkScreen draw = {};
    draw.primitive = rwPRIMTYPETRIFAN;
    draw.flags = RWVK_SCREEN_TEXTURED;
    draw.vertices = v;
    draw.vertexCount = 4;
    draw.block.scale[0] = draw.block.scale[1] = 1; // Already in clip space, with no depth test.
    return Send(draw);
}

void PortInitIm2D(RwDevice *device)
{
    device->fpIm2DRenderPrimitive = Primitive;
    device->fpIm2DRenderIndexedPrimitive = Indexed;
}
