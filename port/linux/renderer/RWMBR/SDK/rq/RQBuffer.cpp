#include "RQBuffer.h"
#include "RenderQueue.h"
#ifdef GTASA_WITH_RWVK
#include "stream.h"
#include <stdio.h>
#include <stdlib.h>

// A header alone binds an empty array; it is not an unbind or a no-op.
static void QueueStream(bool index, const RwvkStreamPart *parts, unsigned count)
{
    RwvkStreamRef ref;
    RwvkStreamResult result = rwvkStreamWriteParts(vk::clientStream, index, parts, count, &ref);
    if (result == RWVK_STREAM_FULL)
    {
        renderQueue->Flush();  // SetSafe preserves both bindings before the stream resets.
        result = rwvkStreamWriteParts(vk::clientStream, index, parts, count, &ref);
    }
    if (result != RWVK_STREAM_OK)
    {
        fprintf(stderr, "rwvk: rejected stream snapshot (%u parts)\n", count);
        abort();
    }
    PortRenderQueueWake();
}
#endif

RQVertexBuffer *RQVertexBuffer::curBuffer;
RQVertexState *RQVertexState::curState;
RQIndexBuffer *RQIndexBuffer::curBuffer;
RQVertexBufferDescription cachedDescription;
bool bufferChanged = true;

#ifdef GTASA_WITH_RWVK
bool LibrwQueueImmediate(const RwvkStreamPart *parts, unsigned count)
{
    if (!LibrwThreaded())
        return false;
    // emu_glEndInternal computes offsets from the raw array sizes. Copy
    // exactly those bytes, with no QueueData word padding between arrays.
    RQVertexBuffer::Set(NULL);
    QueueStream(false, count ? parts : nullptr, count);
    bufferChanged = true;
    return true;
}
#endif

// Keep unbind and release as separate ordered operations. A full stream can
// drain between them, but the host never destroys the handle on the producer.
static inline void QueueBuffer(RQCommand cmd, void *handle)
{
#ifdef GTASA_WITH_RWVK
    if (vk::clientStream && renderQueue->multiThread)
    {
        RwvkOp op;
        switch (cmd)
        {
        case rqVertexBufferSelect: op = RWVK_BIND_VERTEX; break;
        case rqIndexBufferSelect: op = RWVK_BIND_INDEX; break;
        case rqVertexBufferDelete: op = RWVK_RELEASE_VERTEX; break;
        case rqIndexBufferDelete: op = RWVK_RELEASE_INDEX; break;
        default: abort();
        }
        LibrwQueueCommand(op, &handle, sizeof(handle));
        return;
    }
#endif
    renderQueue->QueueCommand(cmd);
    renderQueue->QueueData(&handle, sizeof(handle));
    renderQueue->ApplyQueued();
}

#ifdef GTASA_WITH_RWVK
static void QueueUpload(RwvkOp op, void *buffer, const void *data, unsigned int size)
{
    // Creation can bind an empty buffer. Its update has no storage side effects.
    if (size)
    {
        const RwvkUpload upload = {buffer, data, size};
        LibrwQueueCommand(op, &upload, sizeof(upload));
    }
}
#endif

void RQVertexBuffer::Update(const void *data, unsigned int size)
{
    Set(this);
#ifdef GTASA_WITH_RWVK
    if (vk::clientStream && renderQueue->multiThread)
        return QueueUpload(RWVK_UPLOAD_VERTEX, this, data, size);
#endif
    renderQueue->PrepareFor(size + 64);
    renderQueue->QueueCommand(rqVertexBufferUpdate);
    {
        const RQVertexBuffer *send = this;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->QueueData(&size, sizeof(size));
    if (size)
        renderQueue->QueueDataAligned(data, size);
    renderQueue->ApplyQueued();
}

void RQVertexBuffer::Set(RQVertexBuffer *buffer)
{
    if (RQVertexState::curState)
        RQVertexState::Apply(NULL);
    if (curBuffer != buffer)
    {
        bufferChanged = true;
        curBuffer = buffer;
        QueueBuffer(rqVertexBufferSelect, buffer);
    }
}

void RQVertexBuffer::Set(const void *data, unsigned int size, void (*QueueCPUData)())
{
    if (RQVertexState::curState)
        RQVertexState::Apply(NULL);
    if (curBuffer)
    {
        curBuffer = NULL;
        QueueBuffer(rqVertexBufferSelect, NULL);
    }
#ifdef GTASA_WITH_RWVK
    if (LibrwThreaded())
    {
        // The sole callback producer takes LibrwQueueImmediate above.
        if (QueueCPUData) {
            fprintf(stderr, "rwvk: rejected host vertex callback on typed stream\n");
            abort();
        }
        const RwvkStreamPart vertex = {data, size};
        QueueStream(false, size ? &vertex : nullptr, size ? 1 : 0);
        bufferChanged = true;
        return;
    }
#endif
    renderQueue->PrepareFor(size + 24);
    renderQueue->QueueCommand(rqVertexBufferCPU);
    renderQueue->QueueData(&size, sizeof(size));
    if (QueueCPUData)
        QueueCPUData();
    else
        renderQueue->QueueDataAligned(data, size);
    renderQueue->ApplyQueued();
    bufferChanged = true;
}

void RQVertexBuffer::Delete(RQVertexBuffer *toDelete)
{
    if (curBuffer == toDelete)
    {
        curBuffer = NULL;
        QueueBuffer(rqVertexBufferSelect, NULL);
    }
    QueueBuffer(rqVertexBufferDelete, toDelete);
}

void RQIndexBuffer::Update(const void *data, unsigned int size)
{
#ifdef GTASA_WITH_RWVK
    if (vk::clientStream && renderQueue->multiThread)
    {
        Set(this);
        return QueueUpload(RWVK_UPLOAD_INDEX, this, data, size);
    }
#endif
    // the rounding comes first: line 109 against Set's 111 (armv7 schedules it after the call)
    if (size & 3)
        size = (size + 3) & ~3;
    Set(this);
    renderQueue->PrepareFor(size + 64);
    renderQueue->QueueCommand(rqIndexBufferUpdate);
    {
        const RQIndexBuffer *send = this;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->QueueData(&size, sizeof(size));
    if (size)
        renderQueue->QueueDataAligned(data, size);
    renderQueue->ApplyQueued();
}

void RQIndexBuffer::Set(RQIndexBuffer *buffer)
{
    if (RQVertexState::curState)
        RQVertexState::Apply(NULL);
    if (curBuffer != buffer)
    {
        curBuffer = buffer;
        QueueBuffer(rqIndexBufferSelect, buffer);
    }
}

void RQIndexBuffer::Set(const void *data, unsigned int size)
{
    int newSize = size;
    if (size & 3)
        newSize = (size + 3) & ~3;
    if (RQVertexState::curState)
        RQVertexState::Apply(NULL);
    if (curBuffer)
    {
        curBuffer = NULL;
        QueueBuffer(rqIndexBufferSelect, NULL);
    }
#ifdef GTASA_WITH_RWVK
    if (LibrwThreaded())
    {
        const RwvkStreamPart indices = {data, size};
        QueueStream(true, size ? &indices : nullptr, size ? 1 : 0);
        return;
    }
#endif
    renderQueue->PrepareFor(newSize + 12);
    renderQueue->QueueCommand(rqIndexBufferCPU);
    renderQueue->QueueData(&newSize, sizeof(newSize));
    renderQueue->QueueDataAligned(data, size);
    renderQueue->ApplyQueued();
}

void RQIndexBuffer::Delete(RQIndexBuffer *toDelete)
{
    if (curBuffer == toDelete)
    {
        curBuffer = NULL;
        QueueBuffer(rqIndexBufferSelect, NULL);
    }
    QueueBuffer(rqIndexBufferDelete, toDelete);
}

void RQSetDescription(const RQVertexBufferDescription &desc)
{
    if (RQVertexState::curState)
        RQVertexState::Apply(NULL);
    if (desc != cachedDescription || bufferChanged)
    {
        cachedDescription = desc;
#ifdef GTASA_WITH_RWVK
        if (vk::clientStream && renderQueue->multiThread)
        {
            static_assert(VAT_MAX == 8, "Unexpected attribute count");
            RwvkLayout layout = {};
            layout.force = bufferChanged;
            for (unsigned i = 0; i < VAT_MAX; ++i)
            {
                const auto &a = desc.attributes[i];
                if (!a.enabled)
                    continue;
                layout.enabled |= 1u << i;
                layout.attributes[i] = {unsigned(a.format), a.count, a.stride, a.offset, unsigned(a.normalized)};
            }
            LibrwQueueCommand(RWVK_LAYOUT, &layout, sizeof(layout));
            bufferChanged = false;
            return;
        }
#endif
        renderQueue->QueueCommand(rqSetVertexDescription);
        {
            const unsigned int send = bufferChanged;
            renderQueue->QueueData(&send, sizeof(send));
        }
        renderQueue->QueueData(&desc, sizeof(desc));
        renderQueue->ApplyQueued();
        bufferChanged = false;
    }
}

void RQVertexState::Delete(RQVertexState *state)
{
    if (curState == state)
        Apply(NULL);
#ifdef GTASA_WITH_RWVK
    // Vulkan vertex states own no GPU resources and never enter the stream.
    if (LibrwThreaded()) {
        delete state;
        return;
    }
#endif
    renderQueue->QueueCommand(rqVertexStateDelete);
    {
        const RQVertexState *send = state;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->ApplyQueued();
}

void RQVertexState::Apply(RQVertexState *state)
{
    if (curState != state)
    {
#ifdef GTASA_WITH_RWVK
        if (!LibrwThreaded())
#endif
        {
            renderQueue->QueueCommand(rqVertexStateApply);
            const RQVertexState *send = state;
            renderQueue->QueueData(&send, sizeof(send));
            renderQueue->ApplyQueued();
        }
        curState = state;
        // a vertex state sets its own buffers and attributes: forget the cached ones, so the next Set and
        // RQSetDescription queue theirs again (no description or buffer matches these)
        if (state)
        {
            cachedDescription.attributes[VAT_Position].count = 0xffff;
            RQVertexBuffer::curBuffer = (RQVertexBuffer *)0xFFFFFFFF;  // 32 bits wide: arm64 stores 0x00000000ffffffff
            RQIndexBuffer::curBuffer = (RQIndexBuffer *)0xFFFFFFFF;
        }
    }
}
