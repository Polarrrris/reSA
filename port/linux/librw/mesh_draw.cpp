// Render thread: records the reader's self-contained 3D draws on the host's Vulkan device.
// The stream owns the uniform block. Uses no emulator state, vertex state or translated shader.
#include "../renderer/RWMBR/SDK/rq/vulkan/RQVK.h"
#include "borrowed.h"
#include "mesh_draw.h"
#include "vkstream.h"
#include <stdio.h>
#include <string.h>
#include <unordered_map>

namespace {
struct Geometry { VKBuffer buffer; VkDeviceSize indices; };

std::unordered_map<uint32_t, VKShader *> programs;
RwvkUniformSlice uniforms[2]; // The block alone, and with the bones after it.
bool dirty[2] = {true, true};
VKSlice missing;
unsigned missingFrame = ~0u;

VKShader *Program(uint32_t flags)
{
    const auto found = programs.find(flags);
    if (found != programs.end()) return found->second;
    RwvkProgram built = {};
    if (!rwvkWorldMesh(PortLibrwWorld(), flags, &built)) return NULL;
    VKShader *program = new VKShader();
    program->vertexModule = built.vertex;
    program->pixelModule = built.fragment;
    program->id = built.id;
    program->flags = 0xffffffff; // The pipeline list finds it by its two keys.
    char name[32];
    snprintf(name, sizeof(name), "rwvk mesh 1 %05x", flags);
    program->vertexKey = vk::SPIRVKey(name, true);
    program->pixelKey = vk::SPIRVKey(name, false);
    program->attributeMask = flags & RWVK_MESH_SKIN ? RWVK_MESH_SKIN_INPUTS : RWVK_MESH_INPUTS;
    program->samplerMask = (flags & RWVK_MESH_TEXTURED ? 1 : 0) | (flags & RWVK_MESH_ENV ? 2 : 0);
    programs[flags] = program;
    vk::WarmPipelines(program);
    return program;
}

bool Uniforms(const RwvkMesh *draw, bool skin, VkDescriptorBufferInfo &out)
{
    // The palette follows the block in the stream's copy.
    const VkResult result = rwvkGpuUniform(vk::borrowedGpu, draw->block, skin ? RWVK_MESH_SKIN_BLOCK : sizeof(*draw->block),
                                           dirty[skin], &uniforms[skin]);
    if (result != VK_SUCCESS) {
        fprintf(stderr, "rwvk: mesh uniform upload failed (%d)\n", int(result));
        return false;
    }
    dirty[skin] = false;
    out = uniforms[skin].descriptor;
    return true;
}

// What a vertex shader reads of an input the vertices lack.
VKSlice Missing()
{
    if (missingFrame != vkFrameSerial) {
        static const float value[4] = {0, 0, 0, 1};
        missing = vk::Allocate(sizeof(value), 16);
        memcpy(missing.mapped, value, sizeof(value));
        missingFrame = vkFrameSerial;
    }
    return missing;
}
} // namespace

void LibrwDrawMesh(const RwvkMesh *draw, uint32_t changed)
{
    static_assert(RWVK_IN_COUNT == VAT_MAX, "Mesh input locations");
    static const VkPrimitiveTopology topology[] = {
        VK_PRIMITIVE_TOPOLOGY_LINE_LIST, VK_PRIMITIVE_TOPOLOGY_LINE_STRIP, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
        VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN};
    if (changed & RWVK_MESH_BLOCK_CHANGED) dirty[0] = dirty[1] = true;
    if (changed & RWVK_MESH_BONES_CHANGED) dirty[1] = true;
    VKShader *program = Program(draw->flags);
    if (!program) {
        fprintf(stderr, "rwvk: rejected mesh program %05x\n", draw->flags);
        return;
    }
    const Geometry *stored = static_cast<const Geometry *>(draw->geometry);
    if (stored && !stored->buffer.buffer) return;
    vk::PrepareTextures(program);
    vk::BeginRendering();

    VkBuffer source;
    VkDeviceSize base, indices;
    if (stored) {
        source = stored->buffer.buffer;
        base = 0;
        indices = stored->indices;
    } else {
        const VkDeviceSize bytes = VkDeviceSize(draw->vertexCount) * draw->layout.stride;
        indices = (bytes + 3) & ~VkDeviceSize(3);
        const VKSlice slice = vk::Allocate(indices + VkDeviceSize(draw->indexCount) * 2, 16);
        memcpy(slice.mapped, draw->vertices, size_t(bytes));
        if (draw->indexCount)
            memcpy(static_cast<char *>(slice.mapped) + indices, draw->indices, size_t(draw->indexCount) * 2);
        source = slice.buffer;
        base = slice.offset;
        indices += base;
    }
    uint32_t strides[VAT_MAX] = {};
    VkFormat formats[VAT_MAX] = {};
    VkBuffer buffers[VAT_MAX] = {};
    VkDeviceSize offsets[VAT_MAX] = {};
    for (unsigned i = 0; i < VAT_MAX; ++i) {
        if (!(program->attributeMask >> i & 1)) continue;
        if (draw->layout.mask >> i & 1) {
            formats[i] = VkFormat(draw->layout.inputs[i].format);
            strides[i] = draw->layout.stride;
            buffers[i] = source;
            offsets[i] = base + draw->layout.inputs[i].offset;
        } else {
            const VKSlice slice = Missing();
            formats[i] = VK_FORMAT_R32G32B32A32_SFLOAT;
            buffers[i] = slice.buffer;
            offsets[i] = slice.offset;
        }
    }
    VkDescriptorBufferInfo block;
    if (!Uniforms(draw, (draw->flags & RWVK_MESH_SKIN) != 0, block) ||
        !vk::PrepareDraw(program, topology[draw->primitive - 1], strides, formats, &block)) return;
    const RwvkStreams bindings = {VAT_MAX, buffers, offsets};
    if (!rwvkWorldDraw(PortLibrwWorld(), vk::Cmd(), &bindings, draw->indexCount ? source : VkBuffer(VK_NULL_HANDLE),
                       draw->indexCount ? indices : 0, 0, draw->indexCount ? draw->indexCount : draw->vertexCount, false))
        fprintf(stderr, "rwvk: rejected mesh draw\n");
}

void LibrwPrepareMesh(uint32_t flags) { Program(flags); }

void *LibrwNewGeometry() { return new Geometry(); }

// The old buffer stays for the frame's earlier draws until its fence.
bool LibrwUploadGeometry(const RwvkGeometry *g)
{
    Geometry *stored = static_cast<Geometry *>(g->handle);
    const VkDeviceSize indices = (VkDeviceSize(g->vertexBytes) + 3) & ~VkDeviceSize(3);
    static std::vector<unsigned char> joined;
    const void *data = g->vertices;
    if (g->indexBytes) {
        joined.resize(size_t(indices) + g->indexBytes);
        memcpy(&joined[0], g->vertices, g->vertexBytes);
        memcpy(&joined[size_t(indices)], g->indices, g->indexBytes);
        data = &joined[0];
    }
    VKBuffer replacement;
    if (!vk::CreateStaticBuffer(replacement, data, g->indexBytes ? indices + g->indexBytes : g->vertexBytes,
                                VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | (g->indexBytes ? VK_BUFFER_USAGE_INDEX_BUFFER_BIT : 0)))
        return false;
    vk::DestroyBuffer(stored->buffer);
    stored->buffer = replacement;
    stored->indices = indices;
    return true;
}

void LibrwReleaseGeometry(void *handle)
{
    Geometry *stored = static_cast<Geometry *>(handle);
    if (stored->buffer.buffer) vk::DestroyBuffer(stored->buffer);
    delete stored;
}

// The world owns the modules. Call before it closes, after the warm-up worker has joined.
void LibrwCloseMesh()
{
    for (const auto &entry : programs) delete entry.second;
    programs.clear();
    uniforms[0] = uniforms[1] = RwvkUniformSlice();
    dirty[0] = dirty[1] = true;
    missingFrame = ~0u;
}
