// Linux borrowed Im2D ABI test. The executable supplies a recording Vulkan
// command sink, so no physical device or SDL initialization is needed.
#include "vkborrow.h"
#include <cassert>
#include <cstdio>
#include <cstring>

static int token;
static VkBuffer buffer = reinterpret_cast<VkBuffer>(&token);
static VkCommandBuffer cmd = reinterpret_cast<VkCommandBuffer>(&token);
static unsigned prepares, binds, draws, indexedDraws, indexBinds;
static bool failPrepare;
static VkPrimitiveTopology expected;

static VkCommandBuffer prepare(VkPrimitiveTopology topology, const RwvkIm2DLayout *layout)
{
    ++prepares;
    assert(topology == expected);
    assert(layout->stride == 28 && layout->uv == 20 && layout->color == 16);
    return failPrepare ? VK_NULL_HANDLE : cmd;
}

extern "C" VKAPI_ATTR void VKAPI_CALL vkCmdBindVertexBuffers(VkCommandBuffer c, uint32_t first, uint32_t n,
                                                           const VkBuffer *buffers, const VkDeviceSize *offsets)
{
    assert(c == cmd && buffers[0] == buffer);
    if (first == 0)
        assert(n == 2 && buffers[1] == buffer && offsets[0] == 64 && offsets[1] == 84);
    else
        assert(first == 3 && n == 1 && offsets[0] == 80);
    ++binds;
}
extern "C" VKAPI_ATTR void VKAPI_CALL vkCmdBindIndexBuffer(VkCommandBuffer c, VkBuffer b, VkDeviceSize offset,
                                                          VkIndexType type)
{
    assert(c == cmd && b == buffer && offset == 64 + 3 * 28 && type == VK_INDEX_TYPE_UINT16);
    ++indexBinds;
}
extern "C" VKAPI_ATTR void VKAPI_CALL vkCmdDraw(VkCommandBuffer c, uint32_t count, uint32_t instances,
                                               uint32_t first, uint32_t instance)
{
    assert(c == cmd && count == 3 && instances == 1 && !first && !instance);
    ++draws;
}
extern "C" VKAPI_ATTR void VKAPI_CALL vkCmdDrawIndexed(VkCommandBuffer c, uint32_t count, uint32_t instances,
                                                      uint32_t first, int32_t offset, uint32_t instance)
{
    assert(c == cmd && count == 3 && instances == 1 && !first && !instance && !offset);
    ++indexedDraws;
}

int main()
{
    struct Vertex { float x, y, z, rhw; uint32_t argb; float u, v; };
    Vertex v[] = {{2, 3, -1, 0, 0xaa112233, .25f, .5f}, {}, {}};
    v[1].z = .75f;
    v[2].z = 2;
    uint16_t indices[] = {2, 1, 0};
    unsigned char dst[96];
    memset(dst, 0xcc, sizeof(dst));
    RwvkIm2DBatch b = {1, v, sizeof(v), nullptr, 0, 0, buffer, 64, sizeof(dst), dst, prepare};
    for (unsigned kind = 1; kind <= 5; ++kind) {
        b.primitive = kind;
        expected = VkPrimitiveTopology(kind);
        assert(rwvkSubmitIm2D(&b));
    }
    Vertex got[3];
    memcpy(got, dst, sizeof(got));
    assert(got[0].x == 2 && got[0].y == 3 && got[0].rhw == 1 && got[0].argb == 0xaa332211);
    assert(got[0].u == .25f && got[0].v == .5f && got[0].z == 0 && got[1].z == .75f && got[2].z == 1);
    b.indices = indices;
    b.indexCount = 3;
    b.indexBytes = sizeof(indices);
    b.capacity = sizeof(v) + sizeof(indices);
    assert(rwvkSubmitIm2D(&b));
    assert(!memcmp(dst + sizeof(v), indices, sizeof(indices)) && dst[b.capacity] == 0xcc);
    indices[2] = 3;
    assert(!rwvkSubmitIm2D(&b));
    indices[2] = 0;
    --b.capacity;
    assert(!rwvkSubmitIm2D(&b));
    ++b.capacity;
    --b.indexBytes;
    assert(!rwvkSubmitIm2D(&b));
    ++b.indexBytes;
    --b.vertexBytes;
    assert(!rwvkSubmitIm2D(&b));
    ++b.vertexBytes;
    b.primitive = 6;
    assert(!rwvkSubmitIm2D(&b));
    b.primitive = 5;
    failPrepare = true;
    assert(!rwvkSubmitIm2D(&b));
    assert(prepares == 7 && binds == 12 && draws == 5 && indexedDraws == 1 && indexBinds == 1);
    puts("Im2D: topology, layout, pixel data, bounds, command stream and failed preparation OK");
}
