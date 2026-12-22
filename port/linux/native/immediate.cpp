// Immediate mode in the world: librw keeps no state of its own for it, the device does.
#include "native.h"
#include "raster.h"

namespace {
struct {
    const RwIm3DVertex *vertices;
    RwUInt32 count;
    const RwMatrix *world;
    RwUInt32 flags;
} now;

void transform(void *vertices, rw::int32 count, rw::Matrix *world, rw::uint32 flags)
{
    now.vertices = static_cast<const RwIm3DVertex *>(vertices);
    now.count = count;
    now.world = game(world);
    now.flags = flags;
}
void end() { now.vertices = NULL; }

void draw(RwUInt32 type, const RwIm3DVertex *vertices, RwUInt32 count, const RwUInt16 *indices, RwUInt32 numIndices)
{
    RwUInt32 &used = indices ? numIndices : count;
    if (type == rwPRIMTYPELINELIST) used -= used % 2;
    if (type == rwPRIMTYPETRILIST) used -= used % 3;
    if (used) LibrwActiveDevice()->draw3D(type, vertices, count, indices, numIndices, now.world, now.flags);
}
void renderPrimitive(rw::PrimitiveType type)
{
    if (now.vertices) draw(type, now.vertices, now.count, NULL, 0);
}
void renderIndexed(rw::PrimitiveType type, void *data, rw::int32 numIndices)
{
    const RwUInt16 *indices = static_cast<const RwUInt16 *>(data);
    if (!now.vertices || numIndices <= 0) return;
    RwUInt32 last = 0;
    for (int i = 0; i < numIndices; ++i)
        if (indices[i] > last) last = indices[i];
    if (last < now.count) draw(type, now.vertices, last + 1, indices, numIndices);
}
}

void native::bindImmediate()
{
    rw::Device &device = rw::engine->device;
    device.im3DTransform = transform;
    device.im3DRenderPrimitive = renderPrimitive;
    device.im3DRenderIndexedPrimitive = renderIndexed;
    device.im3DEnd = end;
}

NATIVE void *RwIm3DTransform(RwIm3DVertex *vertices, RwUInt32 count, RwMatrix *world, RwUInt32 flags)
{
    if (count > 65536) return NULL;
    rw::im3d::Transform(vertices, count, lib(world), flags);
    return vertices;
}
NATIVE RwBool RwIm3DEnd(void)
{
    rw::im3d::End();
    return TRUE;
}
NATIVE RwBool RwIm3DRenderPrimitive(RwPrimitiveType type)
{
    rw::im3d::RenderPrimitive(rw::PrimitiveType(type));
    return TRUE;
}
NATIVE RwBool RwIm3DRenderIndexedPrimitive(RwPrimitiveType type, RwImVertexIndex *indices, RwInt32 count)
{
    rw::im3d::RenderIndexedPrimitive(rw::PrimitiveType(type), indices, count);
    return TRUE;
}
// Only its two vertices: the game draws many lines of one transform.
NATIVE RwBool RwIm3DRenderLine(RwInt32 a, RwInt32 b)
{
    if (!now.vertices || RwUInt32(a) >= now.count || RwUInt32(b) >= now.count) return FALSE;
    const RwIm3DVertex line[2] = {now.vertices[a], now.vertices[b]};
    draw(rwPRIMTYPELINELIST, line, 2, NULL, 0);
    return TRUE;
}
