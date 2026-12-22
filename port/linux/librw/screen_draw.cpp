// Render thread: records the reader's self-contained 2D draws on the host's Vulkan device.
// Uses no emulator state, client buffer, vertex layout or translated shader.
#include "../renderer/RWMBR/SDK/rq/vulkan/RQVK.h"
#include "borrowed.h"
#include "screen_draw.h"
#include <stdio.h>
#include <string.h>

namespace {
VKShader *programs[RWVK_SCREEN_VARIANTS], *active;
const RwvkScreenBlock empty = {};

VKShader *Program(unsigned flags)
{
    VKShader *&program = programs[flags];
    if (program) return program;
    RwvkProgram built = {};
    if (!rwvkWorldScreen(PortLibrwWorld(), flags, &built)) return NULL;
    program = new VKShader();
    program->vertexModule = built.vertex;
    program->pixelModule = built.fragment;
    program->id = built.id;
    program->flags = 0xffffffff; // The pipeline list finds it by its two keys.
    char name[32];
    snprintf(name, sizeof(name), "rwvk screen 1 %u", flags);
    program->vertexKey = vk::SPIRVKey(name, true);
    program->pixelKey = vk::SPIRVKey(name, false);
    program->attributeMask = 1u << VAT_Position | 1u << VAT_Color | (flags & RWVK_SCREEN_TEXTURED ? 1u << VAT_TexCoord : 0);
    program->samplerMask = flags & RWVK_SCREEN_TEXTURED ? 1 : 0;
    const unsigned char *bytes = reinterpret_cast<const unsigned char *>(&empty);
    program->block.assign(bytes, bytes + sizeof(empty));
    vk::WarmPipelines(program);
    return program;
}

VkCommandBuffer Prepare(VkPrimitiveTopology topology, const RwvkIm2DLayout *layout)
{
    static_assert(VAT_Position == 0 && VAT_TexCoord == 1 && VAT_Color == 3, "Screen input locations");
    vk::PrepareTextures(active);
    vk::BeginRendering();
    uint32_t strides[VAT_MAX] = {};
    VkFormat formats[VAT_MAX] = {};
    strides[VAT_Position] = strides[VAT_Color] = layout->stride;
    formats[VAT_Position] = VK_FORMAT_R32G32B32_SFLOAT;
    formats[VAT_Color] = VK_FORMAT_R8G8B8A8_UNORM;
    if (active->samplerMask) {
        strides[VAT_TexCoord] = layout->stride;
        formats[VAT_TexCoord] = VK_FORMAT_R32G32_SFLOAT;
    }
    return vk::PrepareDraw(active, topology, strides, formats) ? vk::Cmd() : VK_NULL_HANDLE;
}
} // namespace

void LibrwDrawScreen(const RwvkScreen *draw)
{
    active = Program(draw->flags);
    if (!active) {
        fprintf(stderr, "rwvk: rejected screen program %u\n", draw->flags);
        return;
    }
    if (memcmp(Data(active->block), &draw->block, sizeof(draw->block))) {
        memcpy(Data(active->block), &draw->block, sizeof(draw->block));
        active->blockDirty = true;
    }
    const uint32_t bytes = draw->vertexCount * RWVK_SCREEN_VERTEX, indices = draw->indexCount * 2;
    const VKSlice slice = vk::Allocate(VkDeviceSize(bytes) + indices, 16);
    const RwvkIm2DBatch batch = {draw->primitive, draw->vertices, bytes, draw->indices, draw->indexCount, indices,
                                 slice.buffer, slice.offset, VkDeviceSize(bytes) + indices, slice.mapped, Prepare};
    if (!rwvkSubmitIm2D(&batch)) {
        fprintf(stderr, "rwvk: rejected Im2D batch (primitive %u, %u vertices)\n", draw->primitive, draw->vertexCount);
        return;
    }
    static bool traced[2];
    const bool indexed = draw->indexCount != 0;
    if (!traced[indexed] && getenv("GTASA_PORT_TRACE")) {
        fprintf(stderr, "rwvk: librw Im2D draw (%s), %u vertices, %u indices\n", indexed ? "indexed" : "non-indexed",
                draw->vertexCount, draw->indexCount);
        traced[indexed] = true;
    }
}

// The world owns the modules. Call before it closes, after the warm-up worker has joined.
void LibrwCloseScreen()
{
    for (VKShader *&program : programs) {
        delete program;
        program = NULL;
    }
    active = NULL;
}
