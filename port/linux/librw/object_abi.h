#pragma once
#include "host_objects.h"
#include <rwcore.h>
#include <rpworld.h>

/* Plugin offsets are relative to the payload, never to storage metadata. */
typedef struct LibrwPayloadPool {
    LibrwObjectStore *store;
    RwFreeList *pool;
    RwLinkList live;
    RwBool closing;
} LibrwPayloadPool;

void *LibrwPayloadOpen(LibrwPayloadPool *pool, void *instance, RwInt32 offset, RwInt32 size,
                       LibrwObjectKind kind, RwInt32 bytes, RwInt32 block, RwInt32 prealloc, RwUInt32 id);
void *LibrwPayloadNew(LibrwPayloadPool *pool, RwUInt32 id);
void LibrwPayloadFree(LibrwPayloadPool *pool, void *object);
void *LibrwPayloadClose(LibrwPayloadPool *pool, void *instance, RwInt32 offset, LibrwObjectCleanup cleanup);
