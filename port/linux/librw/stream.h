#pragma once
#include "vkstream.h"
#include "screen_draw.h"
#include "mesh_draw.h"
#include <stdio.h>
#include <stdlib.h>

// Live from successful Vulkan open until the host joins the render thread.
namespace vk { extern RwvkStream *clientStream; }
inline void LibrwRequireResource(bool valid, const char *operation)
{
    if (!valid) {
        fprintf(stderr, "rwvk: rejected resource operation: %s\n", operation);
        abort();
    }
}
void LibrwBuild(const RwvkBuild *);
void LibrwInitTexture(void *);
void LibrwMip(const RwvkMip *);
void LibrwCopyBack(const RwvkBlitRect *);
void LibrwCreateTarget(void *);
void LibrwSelectTarget(void *);
void LibrwViewport(const RwvkViewport *);
void LibrwClear(const RwvkClear *);
void LibrwStart();
void LibrwPresent();
void LibrwReadback(const RwvkReadback *);
RwvkRenderState *LibrwState(bool dynamic);
void LibrwClientBuffer(const void *data, uint32_t bytes, bool index);
void LibrwBindBuffer(void *handle, bool index);
void LibrwReleaseBuffer(void *handle, bool index);
bool LibrwUploadBuffer(void *handle, const void *data, uint32_t bytes, bool index);
// The fork publishes complete records. Borrowed transfers block until drained.
void LibrwQueueCommand(RwvkOp op, const void *value, uint32_t bytes);
void LibrwApplyLayout(const RwvkLayout *, uint32_t changed);
void LibrwDispatchDraw(const RwvkDraw *, bool indexed);
void LibrwSelectTexture(const RwvkTextureBinding *);
void LibrwSelectShader(void *, RwvkBlock *);
bool LibrwQueueImmediate(const RwvkStreamPart *parts, unsigned count);

bool LibrwThreaded();
bool LibrwWakeWorker();
bool LibrwJoinWorker();
template <class T>
inline bool LibrwSend(RwvkOp op, const T &payload)
{
    if (!LibrwThreaded())
        return false;
    LibrwQueueCommand(op, &payload, sizeof(payload));
    return true;
}
