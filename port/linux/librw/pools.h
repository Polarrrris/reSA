#pragma once
#include <rwcore.h>

/* The game owns the ABI descriptor and its module link. The reader owns the
   pages, occupied entries and traversal. Never mix page formats in a pool. */
#define LIBRW_POOL_API __attribute__((visibility("default")))
LIBRW_POOL_API RwBool LibrwPoolsStart(void);
LIBRW_POOL_API void LibrwPoolsStop(void);
LIBRW_POOL_API RwBool LibrwPoolInit(RwFreeList *, RwUInt32, RwUInt32, RwUInt32, RwUInt32, RwUInt32);
LIBRW_POOL_API void LibrwPoolDispose(RwFreeList *);
LIBRW_POOL_API void *LibrwPoolAlloc(RwFreeList *, RwUInt32);
LIBRW_POOL_API RwFreeList *LibrwPoolRelease(RwFreeList *, void *);
LIBRW_POOL_API RwInt32 LibrwPoolPurge(RwFreeList *);
LIBRW_POOL_API RwFreeList *LibrwPoolVisit(RwFreeList *, RwFreeListCallBack, void *);
#undef LIBRW_POOL_API
