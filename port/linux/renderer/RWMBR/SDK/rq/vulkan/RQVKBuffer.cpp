// PC: the Vulkan backend's buffers and draws (#4687), rq/es2/RQES2Buffer.cpp's commands. A buffer is made again (the
// old one freed once the GPU is done with it) when it's updated: device-local, filled by the frame's upload commands
// before the frame's own run (RQVKDevice.cpp's CreateStaticBuffer, #4716), so a draw recorded before the update still
// reads the old one, as GL's would; client-side (CPU) vertices and
// indices, which point into the render queue, are copied into the frame's ring buffer at the draw. Each attribute is
// its own vertex binding, at the buffer and offset GL's glVertexAttribPointer would have; one the shader reads that's
// disabled reads GL's current value (VAT_Color's glVertexAttrib4fv, else 0, 0, 0, 1) through a binding with no stride.
#include <stdlib.h>
#include <string.h>

#include "RQVK.h"
#ifdef GTASA_WITH_RWVK
#include <stdio.h>
#include "borrowed.h"
#include "stream.h"
#endif

float vkConstantColor[4] = {1.0f, 1.0f, 1.0f, 1.0f};

namespace {

class VKVertexBuffer : public RQVertexBuffer
{
public:
    VKBuffer buffer;
    unsigned int size = 0;
    static const void *curCPUBuffer;
    static unsigned int curCPUSize;
    static void *safeCPUBuffer;
    static unsigned int safeCPUSize;
    static unsigned cpuSerial;
    ~VKVertexBuffer() {}
};

const void *VKVertexBuffer::curCPUBuffer;
unsigned int VKVertexBuffer::curCPUSize;
void *VKVertexBuffer::safeCPUBuffer;
unsigned int VKVertexBuffer::safeCPUSize;
unsigned VKVertexBuffer::cpuSerial;

class VKIndexBuffer : public RQIndexBuffer
{
public:
    VKBuffer buffer;
    unsigned int size = 0;
    static const void *curCPUBuffer;
    static unsigned int curCPUSize;
    static void *safeCPUBuffer;
    static unsigned int safeCPUSize;
    VKIndexBuffer(RQIndexBufferFormat f)
        : RQIndexBuffer(f)
    {
    }
    ~VKIndexBuffer() {}
};

const void *VKIndexBuffer::curCPUBuffer;
unsigned int VKIndexBuffer::curCPUSize;
void *VKIndexBuffer::safeCPUBuffer;
unsigned int VKIndexBuffer::safeCPUSize;

class VKVertexState : public RQVertexState
{
public:
    ~VKVertexState() {}
};

VKVertexBuffer *curVertexBuffer;
VKIndexBuffer *curIndexBuffer;
RQVertexBufferDescription activeDesc;
// each attribute's buffer as glVertexAttribPointer took it: a buffer, or NULL for the client-side vertices
VKVertexBuffer *attributeBuffers[VAT_MAX];
// the client-side vertices' copy in this frame's ring
unsigned cpuCopySerial = ~0u, cpuCopyFrame = ~0u;
VKSlice cpuCopy;

// GL's glVertexAttribPointer formats, with those of three 8- or 16-bit components as four where the device doesn't
// read three (the fourth isn't read by the shader's vec3)
VkFormat AttributeFormat(const RQVertexAttributeDescription &attr, unsigned &componentSize)
{
    static const VkFormat floats[4] = {VK_FORMAT_R32_SFLOAT, VK_FORMAT_R32G32_SFLOAT, VK_FORMAT_R32G32B32_SFLOAT,
                                       VK_FORMAT_R32G32B32A32_SFLOAT};
    static const VkFormat bytes[2][4] = {
        {VK_FORMAT_R8_SSCALED, VK_FORMAT_R8G8_SSCALED, VK_FORMAT_R8G8B8_SSCALED, VK_FORMAT_R8G8B8A8_SSCALED},
        {VK_FORMAT_R8_SNORM, VK_FORMAT_R8G8_SNORM, VK_FORMAT_R8G8B8_SNORM, VK_FORMAT_R8G8B8A8_SNORM}};
    static const VkFormat ubytes[2][4] = {
        {VK_FORMAT_R8_USCALED, VK_FORMAT_R8G8_USCALED, VK_FORMAT_R8G8B8_USCALED, VK_FORMAT_R8G8B8A8_USCALED},
        {VK_FORMAT_R8_UNORM, VK_FORMAT_R8G8_UNORM, VK_FORMAT_R8G8B8_UNORM, VK_FORMAT_R8G8B8A8_UNORM}};
    static const VkFormat shorts[2][4] = {
        {VK_FORMAT_R16_SSCALED, VK_FORMAT_R16G16_SSCALED, VK_FORMAT_R16G16B16_SSCALED, VK_FORMAT_R16G16B16A16_SSCALED},
        {VK_FORMAT_R16_SNORM, VK_FORMAT_R16G16_SNORM, VK_FORMAT_R16G16B16_SNORM, VK_FORMAT_R16G16B16A16_SNORM}};
    static const VkFormat ushorts[2][4] = {
        {VK_FORMAT_R16_USCALED, VK_FORMAT_R16G16_USCALED, VK_FORMAT_R16G16B16_USCALED, VK_FORMAT_R16G16B16A16_USCALED},
        {VK_FORMAT_R16_UNORM, VK_FORMAT_R16G16_UNORM, VK_FORMAT_R16G16B16_UNORM, VK_FORMAT_R16G16B16A16_UNORM}};
    unsigned count = attr.count;
    if (count < 1 || count > 4)
        return VK_FORMAT_UNDEFINED;
    int norm = attr.normalized ? 1 : 0;
    VkFormat format;
    switch (attr.format)
    {
    case VAF_Float:
        componentSize = 4;
        return floats[count - 1];
    case VAF_Byte:
        componentSize = 1;
        format = bytes[norm][count - 1];
        break;
    case VAF_UByte:
        componentSize = 1;
        format = ubytes[norm][count - 1];
        break;
    case VAF_Short:
        componentSize = 2;
        format = shorts[norm][count - 1];
        break;
    case VAF_UShort:
        componentSize = 2;
        format = ushorts[norm][count - 1];
        break;
    default:
        return VK_FORMAT_UNDEFINED;
    }
    if (count == 3)
    {
        VkFormatProperties properties;
        vkGetPhysicalDeviceFormatProperties(vk::physicalDevice, format, &properties);
        if (!(properties.bufferFeatures & VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT))
            // the four-component format of the same kind: vulkan_core.h has R8G8B8_* 14 before R8G8B8A8_*, and
            // R16G16B16_* 7 before R16G16B16A16_*
            format = (VkFormat)(format + (componentSize == 1 ? 14 : 7));
    }
    return format;
}

struct DrawStreams
{
    VkBuffer buffers[VAT_MAX];
    VkDeviceSize offsets[VAT_MAX];
};

void CopyClientVertices()
{
    if (cpuCopySerial == VKVertexBuffer::cpuSerial && cpuCopyFrame == vkFrameSerial)
        return;
    cpuCopy = vk::Allocate(VKVertexBuffer::curCPUSize + 16, 16);
    memcpy(cpuCopy.mapped, VKVertexBuffer::curCPUBuffer, VKVertexBuffer::curCPUSize);
    cpuCopySerial = VKVertexBuffer::cpuSerial;
    cpuCopyFrame = vkFrameSerial;
}

#ifdef GTASA_WITH_RWVK
bool WorldConstant(const float *value, VkBuffer *buffer, VkDeviceSize *offset)
{
    VKSlice s = vk::Allocate(16, 16);
    if (!s.buffer || !s.mapped)
        return false;
    memcpy(s.mapped, value, 16);
    *buffer = s.buffer;
    *offset = s.offset;
    return true;
}
#endif

// the draw's vertex bindings and pipeline; false if it can't be drawn
bool BindForDraw(VkPrimitiveTopology topology, DrawStreams &streams)
{
    VKShader *shader = VKShader::activeShader;
    if (!shader)
        return false;
    vk::PrepareTextures(shader);
    vk::BeginRendering();
    uint32_t strides[VAT_MAX];
    VkFormat formats[VAT_MAX];
    VkBuffer *buffers = streams.buffers;
    VkDeviceSize *offsets = streams.offsets;
#ifdef GTASA_WITH_RWVK
    if (LibrwGraphicsRequested())
    {
        static_assert(VAF_Float == 0 && VAF_Byte == 1 && VAF_UByte == 2 && VAF_Short == 3 && VAF_UShort == 4,
                      "Unexpected vertex format order");
        RwvkAttribute attributes[VAT_MAX] = {};
        for (unsigned i = 0; i < VAT_MAX; ++i)
        {
            const RQVertexAttributeDescription &attr = activeDesc.attributes[i];
            if (!(shader->attributeMask & (1u << i)) || !attr.enabled)
                continue;
            auto &a = attributes[i];
            a.type = attr.format;
            a.components = attr.count;
            a.stride = attr.stride;
            a.offset = attr.offset;
            a.normalized = attr.normalized;
            if (attributeBuffers[i])
                a.buffer = attributeBuffers[i]->buffer.buffer;
            else if (VKVertexBuffer::curCPUBuffer)
            {
                CopyClientVertices();
                a.buffer = cpuCopy.buffer;
                a.base = cpuCopy.offset;
            }
        }
        RwvkInput input = {VAT_MAX, shader->attributeMask, VAT_Color, attributes, vkConstantColor, WorldConstant,
                           buffers, offsets, strides, formats};
        if (!rwvkWorldInput(PortLibrwWorld(), &input))
        {
            fprintf(stderr, "rwvk: rejected world input\n");
            return false;
        }
        return vk::PrepareDraw(shader, topology, strides, formats);
    }
#endif
    for (unsigned i = 0; i < VAT_MAX; i++)
    {
        formats[i] = VK_FORMAT_UNDEFINED;
        strides[i] = 0;
        buffers[i] = VK_NULL_HANDLE;
        offsets[i] = 0;
        if (!(shader->attributeMask & (1u << i)))
            continue;
        const RQVertexAttributeDescription &attr = activeDesc.attributes[i];
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceSize base = 0;
        unsigned componentSize = 4;
        VkFormat format = attr.enabled ? AttributeFormat(attr, componentSize) : VK_FORMAT_UNDEFINED;
        if (format != VK_FORMAT_UNDEFINED)
        {
            if (attributeBuffers[i])
            {
                buffer = attributeBuffers[i]->buffer.buffer;
            }
            else if (VKVertexBuffer::curCPUBuffer)
            {
                CopyClientVertices();
                buffer = cpuCopy.buffer;
                base = cpuCopy.offset;
            }
        }
        if (buffer)
        {
            formats[i] = format;
            strides[i] = attr.stride ? attr.stride : attr.count * componentSize;
            buffers[i] = buffer;
            offsets[i] = base + attr.offset;
        }
        else
        {
            // GL's current value of a disabled attribute
            static const float defaults[4] = {0.0f, 0.0f, 0.0f, 1.0f};
            VKSlice slice = vk::Allocate(16, 16);
            memcpy(slice.mapped, i == VAT_Color ? vkConstantColor : defaults, 16);
            formats[i] = VK_FORMAT_R32G32B32A32_SFLOAT;
            strides[i] = 0;
            buffers[i] = slice.buffer;
            offsets[i] = slice.offset;
        }
    }
    return vk::PrepareDraw(shader, topology, strides, formats);
}

// Leave descriptors, pipeline selection, barriers and frame ownership with
// RWMBR. The borrowed path records the streams and draw in that same scope.
void RecordDraw(const DrawStreams &streams, RQDrawMode mode, unsigned first, unsigned count,
                VkBuffer indices = VK_NULL_HANDLE, VkDeviceSize offset = 0)
{
    VkCommandBuffer cmd = vk::Cmd();
    offset &= ~(VkDeviceSize)1;
#ifdef GTASA_WITH_RWVK
    if (LibrwVulkanRequested() && (mode != RDM_Quads || LibrwGraphicsRequested()))
    {
        RwvkStreams bindings = {VAT_MAX, streams.buffers, streams.offsets};
        if (LibrwGraphicsRequested())
        {
            if (!rwvkWorldDraw(PortLibrwWorld(), cmd, &bindings, indices, offset, first, count, mode == RDM_Quads))
                fprintf(stderr, "rwvk: rejected world draw\n");
        }
        else
            rwvkRecordDraw(cmd, &bindings, indices, offset, first, count, indices != VK_NULL_HANDLE);
        static bool traced[3];
        const unsigned kind = !indices ? 0 : VKIndexBuffer::curCPUBuffer ? 1 : 2;
        if (!traced[kind] && getenv("GTASA_PORT_TRACE"))
        {
            const char *label[] = {"non-indexed", "transient indices", "resident indices"};
            fprintf(stderr, "rwvk: borrowed Vulkan draw (%s), count %u\n", label[kind], count);
            traced[kind] = true;
        }
        return;
    }
#endif
    for (unsigned i = 0; i < VAT_MAX; i++)
    {
        if (streams.buffers[i])
            vkCmdBindVertexBuffers(cmd, i, 1, &streams.buffers[i], &streams.offsets[i]);
    }
    if (indices)
        vkCmdBindIndexBuffer(cmd, indices, offset, VK_INDEX_TYPE_UINT16);
    if (mode == RDM_Quads)
    {
        // Preserve the original repeated index range for indexed quads.
        for (unsigned i = 0; i < count; i += 4)
        {
            if (indices)
                vkCmdDrawIndexed(cmd, 4, 1, 0, 0, 0);
            else
                vkCmdDraw(cmd, 4, 1, first + i, 0);
        }
    }
    else if (indices)
        vkCmdDrawIndexed(cmd, count, 1, first, 0, 0);
    else
        vkCmdDraw(cmd, count, 1, first, 0);
}

}  // namespace

RQVertexBuffer *RQVertexBuffer::RQ_BACKEND_MEMBER(Create)(const void *data, unsigned int size)
{
    VKVertexBuffer *ret = new VKVertexBuffer();
    curBuffer = ret;
#ifdef GTASA_WITH_RWVK
    // The Vulkan create command only consumes a pointer. Update owns the upload.
    if (!vk::clientStream || !renderQueue->multiThread)
#endif
    {
        renderQueue->QueueCommand(rqVertexBufferCreate);
        {
            const VKVertexBuffer *send = ret;
            renderQueue->QueueData(&send, sizeof(send));
        }
        renderQueue->ApplyQueued();
    }
    ret->Update(data, size);
    return ret;
}

// RQES2Buffer.cpp's: the client-side vertices, which point into the render queue, copied to storage of their own
void RQVertexBuffer::RQ_BACKEND_MEMBER(SetSafe)()
{
    if (VKVertexBuffer::curCPUBuffer == NULL)
        return;
#ifdef GTASA_WITH_RWVK
    // An empty stream view uses a stable marker, never storage in the queue.
    if (vk::clientStream && (!VKVertexBuffer::curCPUSize || VKVertexBuffer::curCPUBuffer == VKVertexBuffer::safeCPUBuffer))
        return;
#endif
    if (VKVertexBuffer::safeCPUSize < VKVertexBuffer::curCPUSize)
    {
        if (VKVertexBuffer::safeCPUBuffer)
            free(VKVertexBuffer::safeCPUBuffer);
        VKVertexBuffer::safeCPUSize = VKVertexBuffer::curCPUSize * 4 / 3;
        VKVertexBuffer::safeCPUBuffer = malloc(VKVertexBuffer::safeCPUSize);
    }
    memcpy(VKVertexBuffer::safeCPUBuffer, VKVertexBuffer::curCPUBuffer, VKVertexBuffer::curCPUSize);
    VKVertexBuffer::curCPUBuffer = VKVertexBuffer::safeCPUBuffer;
}

void RQ_Command_rqVertexBufferCreate(char *&qData)
{
    RQ_PopFromQueue<VKVertexBuffer *>(qData);
}

static inline void SelectVertexBuffer(VKVertexBuffer *buff)
{
    curVertexBuffer = buff;
    if (buff)
        VKVertexBuffer::curCPUBuffer = NULL;
}

void RQ_Command_rqVertexBufferSelect(char *&qData)
{
    SelectVertexBuffer(RQ_PopFromQueue<VKVertexBuffer *>(qData));
}

void RQ_Command_rqVertexBufferUpdate(char *&qData)
{
    VKVertexBuffer *buff = RQ_PopFromQueue<VKVertexBuffer *>(qData);
    unsigned int size = RQ_PopFromQueue<unsigned int>(qData);
    if (size)
    {
        const void *dataPtr = RQ_GetDataQueue(qData, size);
        vk::DestroyBuffer(buff->buffer);
        vk::CreateStaticBuffer(buff->buffer, dataPtr, size, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        buff->size = size;
    }
}

static inline void CPUVertexBuffer(const void *dataPtr, unsigned int size)
{
    VKVertexBuffer::curCPUBuffer = dataPtr;
    VKVertexBuffer::curCPUSize = size;
    VKVertexBuffer::cpuSerial++;
}

void RQ_Command_rqVertexBufferCPU(char *&qData)
{
    unsigned int size = RQ_PopFromQueue<unsigned int>(qData);
    CPUVertexBuffer(RQ_GetDataQueue(qData, size), size);
}

static inline void DeleteVertexBuffer(VKVertexBuffer *buff)
{
    vk::DestroyBuffer(buff->buffer);
    for (unsigned i = 0; i < VAT_MAX; i++)
    {
        if (attributeBuffers[i] == buff)
            attributeBuffers[i] = NULL;
    }
    if (curVertexBuffer == buff)
        curVertexBuffer = NULL;
    delete buff;
}

void RQ_Command_rqVertexBufferDelete(char *&qData)
{
    DeleteVertexBuffer(RQ_PopFromQueue<VKVertexBuffer *>(qData));
}

RQIndexBuffer *RQIndexBuffer::RQ_BACKEND_MEMBER(Create)(RQIndexBufferFormat format, const void *data, unsigned int size)
{
    VKIndexBuffer *ret = new VKIndexBuffer(format);
    curBuffer = ret;
#ifdef GTASA_WITH_RWVK
    // The Vulkan create command only consumes a pointer. Update owns the upload.
    if (!vk::clientStream || !renderQueue->multiThread)
#endif
    {
        renderQueue->QueueCommand(rqIndexBufferCreate);
        {
            const VKIndexBuffer *send = ret;
            renderQueue->QueueData(&send, sizeof(send));
        }
        renderQueue->ApplyQueued();
    }
    ret->Update(data, size);
    return ret;
}

void RQIndexBuffer::RQ_BACKEND_MEMBER(SetSafe)()
{
    if (VKIndexBuffer::curCPUBuffer == NULL)
        return;
#ifdef GTASA_WITH_RWVK
    if (vk::clientStream && (!VKIndexBuffer::curCPUSize || VKIndexBuffer::curCPUBuffer == VKIndexBuffer::safeCPUBuffer))
        return;
#endif
    if (VKIndexBuffer::safeCPUSize < VKIndexBuffer::curCPUSize)
    {
        if (VKIndexBuffer::safeCPUBuffer)
            free(VKIndexBuffer::safeCPUBuffer);
        VKIndexBuffer::safeCPUSize = VKIndexBuffer::curCPUSize * 4 / 3;
        VKIndexBuffer::safeCPUBuffer = malloc(VKIndexBuffer::safeCPUSize);
    }
    memcpy(VKIndexBuffer::safeCPUBuffer, VKIndexBuffer::curCPUBuffer, VKIndexBuffer::curCPUSize);
    VKIndexBuffer::curCPUBuffer = VKIndexBuffer::safeCPUBuffer;
}

void RQ_Command_rqIndexBufferCreate(char *&qData)
{
    RQ_PopFromQueue<VKIndexBuffer *>(qData);
}

static inline void SelectIndexBuffer(VKIndexBuffer *buff)
{
    curIndexBuffer = buff;
    VKIndexBuffer::curCPUBuffer = NULL;
}

void RQ_Command_rqIndexBufferSelect(char *&qData)
{
    SelectIndexBuffer(RQ_PopFromQueue<VKIndexBuffer *>(qData));
}

void RQ_Command_rqIndexBufferUpdate(char *&qData)
{
    VKIndexBuffer *buff = RQ_PopFromQueue<VKIndexBuffer *>(qData);
    unsigned int size = RQ_PopFromQueue<unsigned int>(qData);
    if (size)
    {
        const void *dataPtr = RQ_GetDataQueue(qData, size);
        vk::DestroyBuffer(buff->buffer);
        vk::CreateStaticBuffer(buff->buffer, dataPtr, size, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
        buff->size = size;
    }
}

static inline void CPUIndexBuffer(const void *dataPtr, unsigned int size)
{
    VKIndexBuffer::curCPUBuffer = dataPtr;
    VKIndexBuffer::curCPUSize = size;
}

void RQ_Command_rqIndexBufferCPU(char *&qData)
{
    unsigned int size = RQ_PopFromQueue<unsigned int>(qData);
    CPUIndexBuffer(RQ_GetDataQueue(qData, size), size);
}

static inline void DeleteIndexBuffer(VKIndexBuffer *buff)
{
    vk::DestroyBuffer(buff->buffer);
    if (curIndexBuffer == buff)
        curIndexBuffer = NULL;
    delete buff;
}

void RQ_Command_rqIndexBufferDelete(char *&qData)
{
    DeleteIndexBuffer(RQ_PopFromQueue<VKIndexBuffer *>(qData));
}

#ifdef GTASA_WITH_RWVK
void LibrwClientBuffer(const void *data, uint32_t bytes, bool index)
{
    if (index)
        CPUIndexBuffer(data, (bytes + 3u) & ~3u);
    else
        CPUVertexBuffer(data, bytes);
}

void LibrwBindBuffer(void *handle, bool index)
{
    if (index)
        SelectIndexBuffer(static_cast<VKIndexBuffer *>(static_cast<RQIndexBuffer *>(handle)));
    else
        SelectVertexBuffer(static_cast<VKVertexBuffer *>(static_cast<RQVertexBuffer *>(handle)));
}

// Keep the old allocation live for earlier draws until the replacement has
// succeeded. DestroyBuffer retires it through the frame's completion fence.
template <class Buffer>
static bool ReplaceStaticBuffer(Buffer *buffer, const void *data, uint32_t bytes, VkBufferUsageFlags usage)
{
    VKBuffer replacement = {};
    if (!vk::CreateStaticBuffer(replacement, data, bytes, usage))
        return false;
    vk::DestroyBuffer(buffer->buffer);
    buffer->buffer = replacement;
    buffer->size = bytes;
    return true;
}

bool LibrwUploadBuffer(void *handle, const void *data, uint32_t bytes, bool index)
{
    if (index)
        return ReplaceStaticBuffer(static_cast<VKIndexBuffer *>(static_cast<RQIndexBuffer *>(handle)), data, bytes,
                                   VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    return ReplaceStaticBuffer(static_cast<VKVertexBuffer *>(static_cast<RQVertexBuffer *>(handle)), data, bytes,
                               VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
}

void LibrwReleaseBuffer(void *handle, bool index)
{
    if (index)
        DeleteIndexBuffer(static_cast<VKIndexBuffer *>(static_cast<RQIndexBuffer *>(handle)));
    else
        DeleteVertexBuffer(static_cast<VKVertexBuffer *>(static_cast<RQVertexBuffer *>(handle)));
}
#endif

RQVertexState *RQVertexState::RQ_BACKEND_MEMBER(Create)(RQVertexBuffer *vBuffer, RQIndexBuffer *iBuffer,
                                     RQVertexBufferDescription *usingDesc)
{
    VKVertexState *newState = new VKVertexState();
#ifdef GTASA_WITH_RWVK
    // The Vulkan create and apply handlers only discard their arguments.
    if (LibrwThreaded())
        return newState;
#endif
    renderQueue->QueueCommand(rqVertexStateCreate);
    renderQueue->QueueData(&newState, sizeof(newState));
    renderQueue->QueueData(&vBuffer, sizeof(vBuffer));
    renderQueue->QueueData(&iBuffer, sizeof(iBuffer));
    renderQueue->QueueData(usingDesc, sizeof(RQVertexBufferDescription));
    renderQueue->ApplyQueued();
    return newState;
}

// vertex states aren't used (RQC_VertexState is off), as on ES2: the commands only read their arguments
void RQ_Command_rqVertexStateCreate(char *&qData)
{
    RQ_PopFromQueue<VKVertexState *>(qData);
    RQ_PopFromQueue<VKVertexBuffer *>(qData);
    RQ_PopFromQueue<VKIndexBuffer *>(qData);
    RQ_GetFromQueue<RQVertexBufferDescription>(qData);
}

void RQ_Command_rqVertexStateApply(char *&qData)
{
    RQ_PopFromQueue<VKVertexState *>(qData);
}

void RQ_Command_rqVertexStateDelete(char *&qData)
{
    VKVertexState *state = RQ_PopFromQueue<VKVertexState *>(qData);
    delete state;
}

#ifdef GTASA_WITH_RWVK
void LibrwApplyLayout(const RwvkLayout *layout, uint32_t changed)
{
    for (unsigned i = 0; i < VAT_MAX; ++i)
    {
        auto &dst = activeDesc.attributes[i];
        dst.enabled = (layout->enabled & (1u << i)) != 0;
        if (!dst.enabled)
            continue;
        const auto &a = layout->attributes[i];
        dst.format = RQVertexAttributeFormat(a.type);
        dst.count = a.components;
        dst.stride = a.stride;
        dst.offset = a.offset;
        dst.normalized = a.normalized != 0;
        // Client-side arrays follow the current snapshot even for an identical layout.
        if (VKVertexBuffer::curCPUBuffer || (changed & (1u << i)))
            attributeBuffers[i] = VKVertexBuffer::curCPUBuffer ? NULL : curVertexBuffer;
    }
}
#endif

// RQES2Buffer.cpp's: an attribute takes the buffer selected now when it's (re)specified: when it changes, when the
// buffer has (force), or always for client-side vertices
void RQ_Command_rqSetVertexDescription(char *&qData)
{
    unsigned int force = RQ_PopFromQueue<unsigned int>(qData);
    const RQVertexBufferDescription &desc = *RQ_GetFromQueue<RQVertexBufferDescription>(qData);
    for (unsigned int i = 0; i < VAT_MAX; i++)
    {
        const RQVertexAttributeDescription &curAttr = desc.attributes[i];
        if (curAttr.enabled &&
            (activeDesc.attributes[i] != curAttr || force || VKVertexBuffer::curCPUBuffer || !activeDesc.attributes[i].enabled))
            attributeBuffers[i] = VKVertexBuffer::curCPUBuffer ? NULL : curVertexBuffer;
    }
    activeDesc = desc;
}

namespace {

#ifdef GTASA_WITH_RWVK
// Invoked synchronously by librw on this render thread. Keep the host's
// projection, render target, texture transitions and dynamic depth/blend state.
VkCommandBuffer PrepareIm2D(VkPrimitiveTopology topology, const RwvkIm2DLayout *layout)
{
    static_assert(VAT_Position == 0 && VAT_TexCoord == 1 && VAT_Color == 3, "Im2D input locations");
    VKShader *shader = VKShader::activeShader;
    if (!shader)
        return VK_NULL_HANDLE;
    vk::PrepareTextures(shader);
    vk::BeginRendering();
    uint32_t strides[VAT_MAX] = {};
    VkFormat formats[VAT_MAX] = {};
    unsigned constants = 0;
    for (unsigned i = 0; i < VAT_MAX; ++i)
    {
        if (!(shader->attributeMask & (1u << i)))
            continue;
        if (i == VAT_Position || i == VAT_TexCoord || i == VAT_Color)
        {
            strides[i] = layout->stride;
            formats[i] = i == VAT_Color ? VK_FORMAT_R8G8B8A8_UNORM :
                         i == VAT_TexCoord ? VK_FORMAT_R32G32_SFLOAT : VK_FORMAT_R32G32B32_SFLOAT;
        }
        else
        {
            formats[i] = VK_FORMAT_R32G32B32A32_SFLOAT;
            constants |= 1u << i;
        }
    }
    if (!vk::PrepareDraw(shader, topology, strides, formats))
        return VK_NULL_HANDLE;
    VkCommandBuffer cmd = vk::Cmd();
    if (constants)
    {
        static const float defaults[] = {0, 0, 0, 1};
        VKSlice constant = vk::Allocate(sizeof(defaults), 16);
        memcpy(constant.mapped, defaults, sizeof(defaults));
        for (unsigned i = 0; i < VAT_MAX; ++i)
            if (constants & (1u << i))
                vkCmdBindVertexBuffers(cmd, i, 1, &constant.buffer, &constant.offset);
    }
    return cmd;
}

bool SubmitIm2D(RQDrawMode mode, unsigned count, bool indexed)
{
    if (mode < RDM_Im2DLines || mode > RDM_Im2DTriFan)
        return false;
    const unsigned bytes = VKVertexBuffer::curCPUSize;
    if (!count || !VKVertexBuffer::curCPUBuffer || !bytes ||
        (indexed ? !VKIndexBuffer::curCPUBuffer || count > VKIndexBuffer::curCPUSize / 2 : count != bytes / 28))
    {
        fprintf(stderr, "rwvk: invalid Im2D snapshot\n");
        return true;
    }
    const VkDeviceSize size = bytes + (indexed ? VkDeviceSize(count) * 2 : 0);
    const VKSlice slice = vk::Allocate(size, 16);
    const RwvkIm2DBatch batch = {
        unsigned(mode - RDM_Im2DLines + 1), VKVertexBuffer::curCPUBuffer, bytes,
        indexed ? VKIndexBuffer::curCPUBuffer : NULL, indexed ? count : 0,
        indexed ? VKIndexBuffer::curCPUSize : 0, slice.buffer, slice.offset, size, slice.mapped, PrepareIm2D};
    if (!rwvkSubmitIm2D(&batch))
    {
        fprintf(stderr, "rwvk: rejected Im2D batch (mode %u, count %u)\n", unsigned(mode), count);
        return true;
    }
    static bool traced[2];
    if (!traced[indexed] && getenv("GTASA_PORT_TRACE"))
    {
        fprintf(stderr, "rwvk: librw Im2D draw (%s), %u vertices, %u indices\n",
                indexed ? "indexed" : "non-indexed", bytes / 28, batch.indexCount);
        traced[indexed] = true;
    }
    return true;
}
#endif

VkPrimitiveTopology TopologyFromRQ(RQDrawMode mode)
{
    switch (mode)
    {
    case RDM_Tris:
        return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    case RDM_TriStrip:
        return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    case RDM_TriFan:
    case RDM_Quads:
        return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN;
    case RDM_Lines:
        return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
    case RDM_LineStrip:
        return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
    }
    return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
}

}  // namespace

#ifdef GTASA_WITH_RWVK
static void DrawIndexed(RQDrawMode mode, unsigned count, u_native off);
static void DrawNonIndexed(RQDrawMode mode, unsigned first, unsigned count);

void LibrwDispatchDraw(const RwvkDraw *draw, bool indexed)
{
    if (indexed)
        DrawIndexed(RQDrawMode(draw->mode), draw->count, u_native(draw->offset));
    else
        DrawNonIndexed(RQDrawMode(draw->mode), unsigned(draw->offset), draw->count);
}
#endif

void RQ_Command_rqDrawIndexed(char *&qData)
{
    RQDrawMode mode = (RQDrawMode)RQ_PopFromQueue<unsigned int>(qData);
    unsigned int count = RQ_PopFromQueue<unsigned int>(qData);
    u_native off = (u_native)RQ_PopFromQueue<char *>(qData);
#ifdef GTASA_WITH_RWVK
    DrawIndexed(mode, count, off);
}

static void DrawIndexed(RQDrawMode mode, unsigned count, u_native off)
{
    if (SubmitIm2D(mode, count, true))
        return;
#endif
    if (!count)
        return;
    // RQES2Buffer.cpp's quads: every quad from the same place, count bytes past the offset (Android's bug, kept)
    unsigned int first = mode == RDM_Quads ? 4 : count;
    VkBuffer indexBuffer;
    VkDeviceSize indexOffset;
    if (curIndexBuffer && !VKIndexBuffer::curCPUBuffer)
    {
        if (!curIndexBuffer->buffer.buffer)
            return;
        indexBuffer = curIndexBuffer->buffer.buffer;
        indexOffset = off + (mode == RDM_Quads ? count : 0);
    }
    else if (VKIndexBuffer::curCPUBuffer)
    {
        VKSlice slice = vk::Allocate(first * 2 + 4, 4);
        memcpy(slice.mapped, (const char *)VKIndexBuffer::curCPUBuffer + off + (mode == RDM_Quads ? count : 0),
               first * 2);
        indexBuffer = slice.buffer;
        indexOffset = slice.offset;
    }
    else
        return;
    DrawStreams streams;
    if (BindForDraw(TopologyFromRQ(mode), streams))
        RecordDraw(streams, mode, 0, count, indexBuffer, indexOffset);
}

void RQ_Command_rqDrawNonIndexed(char *&qData)
{
    RQDrawMode mode = (RQDrawMode)RQ_PopFromQueue<unsigned int>(qData);
    unsigned int first = RQ_PopFromQueue<unsigned int>(qData);
    unsigned int count = RQ_PopFromQueue<unsigned int>(qData);
#ifdef GTASA_WITH_RWVK
    DrawNonIndexed(mode, first, count);
}

static void DrawNonIndexed(RQDrawMode mode, unsigned first, unsigned count)
{
    if (SubmitIm2D(mode, count, false))
        return;
#endif
    DrawStreams streams;
    if (count && BindForDraw(TopologyFromRQ(mode), streams))
        RecordDraw(streams, mode, first, count);
}
