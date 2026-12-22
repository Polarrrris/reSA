#include "RenderQueue.h"
#include "RQShader.h"
#ifdef GTASA_WITH_RWVK
#include "stream.h"
static_assert(RDM_Tris == 0 && RDM_LineStrip == 5 && RDM_Im2DTriFan == 10, "Unexpected draw mode order");
#endif

void RQDrawIndexed(RQShader *withShader, RQDrawMode mode, unsigned int count, void *indexOffset)
{
    withShader->Select();
#ifdef GTASA_WITH_RWVK
    if (vk::clientStream && renderQueue->multiThread)
    {
        const RwvkDraw draw = {reinterpret_cast<uintptr_t>(indexOffset), count, unsigned(mode)};
        LibrwQueueCommand(RWVK_INDEXED, &draw, sizeof(draw));
        return;
    }
#endif
    renderQueue->QueueCommand(rqDrawIndexed);
    {
        const unsigned int send = mode;
        renderQueue->QueueData(&send, sizeof(send));
    }
    {
        const unsigned int send = count;
        renderQueue->QueueData(&send, sizeof(send));
    }
    {
        const void *send = indexOffset;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->ApplyQueued();
}

void RQDrawNonIndexed(RQShader *withShader, RQDrawMode mode, unsigned int offset, unsigned int count)
{
    withShader->Select();
#ifdef GTASA_WITH_RWVK
    if (vk::clientStream && renderQueue->multiThread)
    {
        const RwvkDraw draw = {offset, count, unsigned(mode)};
        LibrwQueueCommand(RWVK_DRAW, &draw, sizeof(draw));
        return;
    }
#endif
    renderQueue->QueueCommand(rqDrawNonIndexed);
    {
        const unsigned int send = mode;
        renderQueue->QueueData(&send, sizeof(send));
    }
    {
        const unsigned int send = offset;
        renderQueue->QueueData(&send, sizeof(send));
    }
    {
        const unsigned int send = count;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->ApplyQueued();
}
