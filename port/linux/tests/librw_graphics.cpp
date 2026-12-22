// Interpose the Vulkan entry points used by the borrowed world, not the host renderer.
#include "vkworld.h"
#include "vkpass.h"
#include "vkstream.h"
#include <cassert>
#include <cstdint>
#include <cstring>

namespace {
template <class T> T handle(unsigned i) { return reinterpret_cast<T>(uintptr_t(i)); }
const auto device = handle<VkDevice>(1);
const auto gpu = handle<VkPhysicalDevice>(2);
const auto cmd = handle<VkCommandBuffer>(3);
const auto layout = handle<VkPipelineLayout>(4);
const auto vb = handle<VkBuffer>(5);
const auto ib = handle<VkBuffer>(6);
const auto winner = handle<VkPipeline>(7);
const auto loser = handle<VkPipeline>(8);
const auto rejected = handle<VkPipeline>(9);
unsigned compiled[2], destroyed, retired, binds, indexBinds, draws, indexed, pushes, queries;

const auto dst = handle<VkBuffer>(31);
const auto memory = handle<VkDeviceMemory>(32);
const uint16_t payload[] = {1, 2, 3};
unsigned char scratch[sizeof(payload) + 2];
unsigned creates, frees, copies;
VkResult createResult = VK_SUCCESS, bindResult = VK_SUCCESS;
bool staged, reject, misaligned;

bool reserve(void *, const VkMemoryRequirements *req, RwvkStorage *s)
{
    assert(req->alignment == 16 && req->size == 32 && req->memoryTypeBits == 4);
    if (reject)
        return false;
    s->memory = memory;
    s->offset = misaligned ? 1 : 64;
    s->writable = scratch + 1;
    if (staged)
    {
        s->source = vb;
        s->sourceOffset = 80;
        s->upload = cmd;
    }
    return true;
}

void checkUploads(RwvkWorld *w)
{
    VkBuffer out = vb;
    auto upload = [&]() {
        return rwvkWorldStaticBuffer(w, payload, sizeof(payload),
                                     staged ? VK_BUFFER_USAGE_INDEX_BUFFER_BIT : VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                                     staged, reserve, nullptr, &out);
    };
    createResult = VK_ERROR_TOO_MANY_OBJECTS;
    assert(upload() == createResult && !out && !frees);
    createResult = VK_SUCCESS;
    reject = true;
    assert(upload() == VK_ERROR_OUT_OF_DEVICE_MEMORY && !out && frees == 1);
    reject = false;
    misaligned = true;
    assert(upload() == VK_ERROR_INITIALIZATION_FAILED && !out && frees == 2);
    misaligned = false;
    bindResult = VK_ERROR_OUT_OF_DEVICE_MEMORY;
    assert(upload() == bindResult && !out && frees == 3 && !copies && !scratch[1]);
    bindResult = VK_SUCCESS;
    for (unsigned i = 0; i < 2; ++i)
    {
        staged = i != 0;
        memset(scratch, 0xaa, sizeof(scratch));
        assert(upload() == VK_SUCCESS && out == dst && copies == i);
        assert(!memcmp(scratch + 1, payload, sizeof(payload)));
        assert(scratch[0] == 0xaa && scratch[sizeof(scratch) - 1] == 0xaa);
        vkDestroyBuffer(device, out, nullptr);  // Simulate host retirement after completion.
    }
    assert(creates == 5 && frees == 5);
}

VkShaderModule compile(void *, bool vertex)
{
    auto &n = compiled[vertex ? 0 : 1];
    ++n;
    if (!vertex && n == 1)
        return VK_NULL_HANDLE;
    return handle<VkShaderModule>(vertex ? 10 : 11);
}

bool constant(const float *value, VkBuffer *out, VkDeviceSize *offset)
{
    assert(value[0] == .5f && value[3] == 1.f);
    *out = vb;
    *offset = 96;
    return true;
}

VKAPI_ATTR void VKAPI_CALL push(VkCommandBuffer c, VkPipelineBindPoint point, VkPipelineLayout l, uint32_t set,
                               uint32_t count, const VkWriteDescriptorSet *writes)
{
    assert(c == cmd && point == VK_PIPELINE_BIND_POINT_GRAPHICS && l == layout && !set && count == 3);
    for (unsigned i = 0; i < count; ++i)
    {
        const auto &w = writes[i];
        assert(w.sType == VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET && w.descriptorCount == 1);
        assert(w.dstBinding == (i == 2 ? 3 : i) && w.dstArrayElement == 0);
        if (!i)
            assert(w.descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER && w.pBufferInfo->buffer == vb &&
                   w.pBufferInfo->offset == 64 && w.pBufferInfo->range == 32);
        else
            assert(w.descriptorType == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER &&
                   w.pImageInfo->imageView == handle<VkImageView>(20 + w.dstBinding));
    }
    ++pushes;
}
}  // namespace

extern "C" {
VKAPI_ATTR VkResult VKAPI_CALL vkCreateBuffer(VkDevice d, const VkBufferCreateInfo *info,
                                             const VkAllocationCallbacks *a, VkBuffer *out)
{
    assert(d == device && !a && info->sType == VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
    assert(info->size == sizeof(payload) && info->sharingMode == VK_SHARING_MODE_EXCLUSIVE);
    assert(info->usage == (staged ? VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT
                                  : VK_BUFFER_USAGE_VERTEX_BUFFER_BIT));
    *out = dst;
    creates += createResult == VK_SUCCESS;
    return createResult;
}

VKAPI_ATTR void VKAPI_CALL vkGetBufferMemoryRequirements(VkDevice d, VkBuffer buffer, VkMemoryRequirements *req)
{
    assert(d == device && buffer == dst);
    *req = {32, 16, 4};
}

VKAPI_ATTR VkResult VKAPI_CALL vkBindBufferMemory(VkDevice d, VkBuffer buffer, VkDeviceMemory m, VkDeviceSize off)
{
    assert(d == device && buffer == dst && m == memory && off == 64);
    return bindResult;
}

VKAPI_ATTR void VKAPI_CALL vkCmdCopyBuffer(VkCommandBuffer c, VkBuffer src, VkBuffer buffer, uint32_t n,
                                           const VkBufferCopy *copy)
{
    assert(c == cmd && src == vb && buffer == dst && n == 1 && copy->srcOffset == 80 && !copy->dstOffset);
    assert(copy->size == sizeof(payload) && !memcmp(scratch + 1, payload, sizeof(payload)));
    ++copies;
}

VKAPI_ATTR void VKAPI_CALL vkDestroyBuffer(VkDevice d, VkBuffer buffer, const VkAllocationCallbacks *a)
{
    assert(d == device && buffer == dst && !a && frees < creates);
    ++frees;
}

VKAPI_ATTR void VKAPI_CALL vkDestroyPipeline(VkDevice d, VkPipeline p, const VkAllocationCallbacks *a)
{
    assert(d == device && !a && !destroyed);
    const VkPipeline expected[] = {loser, rejected, winner};
    assert(retired < 3 && p == expected[retired]);
    ++retired;
}

VKAPI_ATTR void VKAPI_CALL vkDestroyShaderModule(VkDevice d, VkShaderModule m, const VkAllocationCallbacks *a)
{
    assert(d == device && !a && retired == 3 && destroyed < 2 && m == handle<VkShaderModule>(10 + destroyed));
    ++destroyed;
}

VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceFormatProperties(VkPhysicalDevice g, VkFormat f, VkFormatProperties *p)
{
    assert(g == gpu && f == VK_FORMAT_R8G8B8_UNORM);
    *p = {};
    ++queries;
}

VKAPI_ATTR void VKAPI_CALL vkCmdBindVertexBuffers(VkCommandBuffer c, uint32_t first, uint32_t n,
                                                 const VkBuffer *buffers, const VkDeviceSize *offsets)
{
    assert(c == cmd && buffers[0] == vb);
    if (binds % 2 == 0)
        assert(first == 0 && n == 2 && buffers[1] == vb && offsets[0] == 20 && offsets[1] == 28);
    else
        assert(first == 3 && n == 1 && offsets[0] == 96);
    ++binds;
}

VKAPI_ATTR void VKAPI_CALL vkCmdBindIndexBuffer(VkCommandBuffer c, VkBuffer b, VkDeviceSize off, VkIndexType type)
{
    assert(c == cmd && b == ib && off == 16 && type == VK_INDEX_TYPE_UINT16);
    ++indexBinds;
}

VKAPI_ATTR void VKAPI_CALL vkCmdDraw(VkCommandBuffer c, uint32_t n, uint32_t instances, uint32_t first, uint32_t base)
{
    assert(c == cmd && n == 4 && instances == 1 && first == 7 + 4 * draws && !base);
    ++draws;
}

VKAPI_ATTR void VKAPI_CALL vkCmdDrawIndexed(VkCommandBuffer c, uint32_t n, uint32_t instances, uint32_t first,
                                           int32_t vertex, uint32_t base)
{
    assert(c == cmd && instances == 1 && !vertex && !base);
    assert(indexed == 0 ? (n == 6 && first == 5) : (n == 4 && first == 0));
    ++indexed;
}
}

static void materialKeys()
{
    RwvkRenderState state;
    VkFormat formats[8] = {VK_FORMAT_R32G32_SFLOAT};
    uint32_t strides[8] = {8, 96};
    RwvkPipelineState st = {};
    st.samples = VK_SAMPLE_COUNT_1_BIT;
    st.colorFormat = VK_FORMAT_R8G8B8A8_UNORM;
    rwvkPipelineMaterial(&st, &state, formats, strides);
    assert(st.strides[0] == 8 && !st.strides[1]);
    RwvkPipelineKey a, b;
    rwvkPipelineKey(9, &st, &a);
    st.strides[1] = 36;
    st.src = VK_BLEND_FACTOR_SRC_ALPHA;
    rwvkPipelineKey(9, &st, &b);
    assert(!memcmp(&a, &b, sizeof(a)));
    st.blend = true;
    rwvkPipelineKey(9, &st, &b);
    assert(memcmp(&a, &b, sizeof(a)));
    VkPipelineColorBlendAttachmentState blend;
    rwvkPipelineBlend(&st, &blend);
    assert(blend.blendEnable && blend.srcColorBlendFactor == VK_BLEND_FACTOR_SRC_ALPHA);
    assert(blend.srcAlphaBlendFactor == VK_BLEND_FACTOR_ONE && blend.colorWriteMask == 15);
    st.dstAlpha = VK_BLEND_FACTOR_ONE;
    rwvkPipelineKey(9, &st, &a);
    assert(memcmp(&a, &b, sizeof(a)));
    st.colorFormat = VK_FORMAT_R16G16B16A16_UNORM;
    rwvkPipelineKey(9, &st, &b);
    assert(memcmp(&a, &b, sizeof(a)));
}

int main()
{
    materialKeys();
    assert(!rwvkWorldOpen(gpu, VK_NULL_HANDLE));
    auto *w = rwvkWorldOpen(gpu, device);
    assert(w);
    checkUploads(w);
    RwvkProgram pair = {};
    for (int i = 0; i < 3; ++i)
        assert(rwvkProgram(w, "s", 1, "s", 1, compile, nullptr, &pair) == (i != 0));
    assert(pair.id == 1 && pair.vertex != pair.fragment && compiled[0] == 1 && compiled[1] == 2);
    const char key[] = {'k', 0, 'a'};
    assert(rwvkWorldPipeline(w, key, 3, winner) == winner);
    assert(!rwvkWorldPipeline(w, key, 1, VK_NULL_HANDLE));
    assert(rwvkWorldPipeline(w, key, 3, winner) == winner && !retired);
    assert(rwvkWorldPipeline(w, key, 3, loser) == winner && retired == 1);

    RwvkAttribute attrs[4] = {{0, 2, 0, 4, false, vb, 16}, {2, 3, 12, 12, true, vb, 16}};
    VkBuffer buffers[4];
    VkDeviceSize offsets[4];
    uint32_t strides[4];
    VkFormat formats[4];
    const float color[] = {.5f, 0, 0, 1};
    RwvkInput input = {4, 11, 3, attrs, color, constant, buffers, offsets, strides, formats};
    assert(rwvkWorldInput(w, &input) && rwvkWorldInput(w, &input));
    assert(queries == 1 && formats[0] == VK_FORMAT_R32G32_SFLOAT && formats[1] == VK_FORMAT_R8G8B8A8_UNORM);
    assert(strides[0] == 8 && strides[1] == 12 && !buffers[2] && !strides[3]);
    const RwvkStreams streams = {4, buffers, offsets};
    assert(!rwvkWorldDraw(w, cmd, &streams, ib, 1, 0, 4, false));
    assert(!rwvkWorldDraw(w, cmd, &streams, ib, 0, 0, 6, true));
    assert(!rwvkWorldDraw(w, cmd, &streams, VK_NULL_HANDLE, 0, UINT32_MAX, 8, true));
    assert(!binds && !draws && !indexBinds && !indexed);
    assert(rwvkWorldDraw(w, cmd, &streams, VK_NULL_HANDLE, 0, 7, 8, true));
    assert(rwvkWorldDraw(w, cmd, &streams, ib, 16, 5, 6, false));
    assert(rwvkWorldDraw(w, cmd, &streams, ib, 16, 0, 8, true));
    assert(binds == 6 && indexBinds == 2 && draws == 2 && indexed == 3);
    attrs[0].base = UINT64_MAX;
    assert(!rwvkWorldInput(w, &input));

    VkDescriptorBufferInfo uniform = {vb, 64, 32};
    VkDescriptorImageInfo images[3] = {};
    images[0].imageView = handle<VkImageView>(21);
    images[2].imageView = handle<VkImageView>(23);
    assert(!rwvkWorldDescriptors(w, cmd, layout, push, &uniform, images, 8));
    assert(rwvkWorldDescriptors(w, cmd, layout, push, nullptr, nullptr, 0) && !pushes);
    assert(rwvkWorldDescriptors(w, cmd, layout, push, &uniform, images, 5) && pushes == 1);
    assert(!rwvkWorldPipeline(w, key, 0, rejected) && retired == 2);
    RwvkWorldStats stats = {};
    rwvkWorldClose(w, &stats);
    assert(frees == creates && stats.vertexBuffers == 1 && stats.indexBuffers == 1 && stats.staged == 1);
    assert(stats.uploadBytes == 2 * sizeof(payload));
    assert(destroyed == 2 && retired == 3 && stats.modules == 2 && stats.programs == 1);
    assert(stats.pipelines == 1 && stats.duplicates == 1 && stats.hits == 2);
    assert(stats.descriptors == 1 && stats.draws == 5 && stats.indexed == 3 && stats.quads == 4);
}
