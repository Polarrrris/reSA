// The producer's end of the render thread's stream (vkstream.h).
#pragma once
#include "vkstream.h"

// Starts the render thread, unless $GTASA_LIBRW_WORKER is 0. Without one every command runs before
// its call returns, on the caller.
bool PortQueueOpen();
// Ends the thread, for good: whatever closes after it runs on the caller.
void PortQueueClose();
bool PortQueueIsOpen();
bool PortQueueThreaded();

// Until the render thread has run everything sent. Flush also empties the stream.
void PortFinish();
void PortFlush();

// The record is copied, with the arrays it names. A full stream is flushed first.
RwvkStreamResult PortTrySend(RwvkOp, const void *record, uint32_t bytes);
void PortSend(RwvkOp, const void *record, uint32_t bytes); // Aborts if the record is invalid.
template <class T> inline void PortSend(RwvkOp op, const T &record) { PortSend(op, &record, sizeof(record)); }
inline void PortState(RwvkStateKey key, uint32_t a, uint32_t b = 0, uint32_t c = 0)
{
    PortSend(RWVK_STATE, RwvkStateChange{key, a, b, c});
}
