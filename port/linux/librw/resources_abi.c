#include "resources_abi.h"
#include <limits.h>
#include <stdint.h>

#ifdef GTASA_LIBRW_OBJECT_ABI
RESOURCES_ABI RwModuleInfo resourcesModule;
/* Public lists and payload-byte counters retain the PC ABI. Only open and
 * resize allocate host memory; entries live in one bounded contiguous arena.
 * Like resmem.c, blocks use 32-byte rounding, first-fit, and coalescing. The
 * private header is rounded too: PC's pointer-bearing header is not 32 bytes
 * on LP64, so copying that layout would misalign successive blocks. */
typedef struct ArenaBlock {
    struct ArenaBlock *prev, *next;
    size_t size;
    RwBool used;
} ArenaBlock;
enum { ARENA_ALIGN = 32,
       BLOCK_BYTES = (sizeof(ArenaBlock) + ARENA_ALIGN - 1) & ~(ARENA_ALIGN - 1) };
static ArenaBlock *firstBlock;
static RwBool draining;
typedef struct Destroying {
    RwResEntry *entry;
    struct Destroying *previous;
} Destroying;
static Destroying *destroying;

static RwBool report(RwInt32 code)
{
    RwError error = {rwID_COREPLUGIN, code};
    RwErrorSet(&error);
    return FALSE;
}

/* Reserve PC's two-pointer heap prefix, then align both ends inside the
 * exact requested allocation. No alignment slack is allocated off-budget. */
static RwBool createArena(rwResources *res, RwUInt32 size, RwUInt32 hint)
{
    res->memHeap = NULL;
    res->maxSize = 0;
    firstBlock = NULL;
    if (!size) return TRUE;
    void *memory = RwMalloc(size, rwID_RESOURCESMODULE | hint);
    if (!memory) return report(E_RW_NOMEM);
    uintptr_t base = (uintptr_t)memory;
    size_t prefix = 2 * sizeof(void *);
    size_t lead = prefix + ((ARENA_ALIGN - ((base + prefix) & (ARENA_ALIGN - 1))) &
                            (ARENA_ALIGN - 1));
    size_t tail = (base + size) & (ARENA_ALIGN - 1);
    if (size < lead + tail + BLOCK_BYTES + ARENA_ALIGN) {
        RwFree(memory);
        return report(E_RW_INSUFFICIENTRESOURCES);
    }
    firstBlock = (ArenaBlock *)((unsigned char *)memory + lead);
    *firstBlock = (ArenaBlock){.size = size - lead - tail - BLOCK_BYTES};
    res->memHeap = memory;
    res->maxSize = (RwInt32)size;
    return TRUE;
}

static RwResEntry *allocateBlock(size_t bytes)
{
    if (bytes > SIZE_MAX - (ARENA_ALIGN - 1)) return NULL;
    bytes = (bytes + ARENA_ALIGN - 1) & ~(size_t)(ARENA_ALIGN - 1);
    for (ArenaBlock *b = firstBlock; b; b = b->next) {
        if (b->used || b->size < bytes) continue;
        /* PC splits only when more than 64 bytes remain. */
        if (b->size - bytes > BLOCK_BYTES + ARENA_ALIGN) {
            ArenaBlock *split = (ArenaBlock *)((unsigned char *)b + BLOCK_BYTES + bytes);
            *split = (ArenaBlock){.prev = b, .next = b->next,
                                 .size = b->size - bytes - BLOCK_BYTES};
            if (split->next) split->next->prev = split;
            b->next = split;
            b->size = bytes;
        }
        b->used = TRUE;
        return (RwResEntry *)((unsigned char *)b + BLOCK_BYTES);
    }
    return NULL;
}

static void freeBlock(RwResEntry *entry)
{
    ArenaBlock *b = (ArenaBlock *)((unsigned char *)entry - BLOCK_BYTES);
    b->used = FALSE;
    if (b->prev && !b->prev->used) {
        ArenaBlock *prev = b->prev;
        prev->size += BLOCK_BYTES + b->size;
        prev->next = b->next;
        if (b->next) b->next->prev = prev;
        b = prev;
    }
    if (b->next && !b->next->used) {
        ArenaBlock *next = b->next;
        b->size += BLOCK_BYTES + next->size;
        b->next = next->next;
        if (b->next) b->next->prev = b;
    }
}

static RwBool busy(RwResEntry *entry)
{
    for (Destroying *p = destroying; p; p = p->previous)
        if (p->entry == entry) return TRUE;
    return FALSE;
}

static RwResEntry *oldest(RwLinkList *list)
{
    RwLLLink *end = rwLinkListGetTerminator(list);
    for (RwLLLink *p = rwLinkListGetLastLLLink(list); p != end; p = p->prev) {
        RwResEntry *entry = rwLLLinkGetData(p, RwResEntry, link);
        if (!busy(entry)) return entry;
    }
    return NULL;
}

RESOURCES_ABI void *_rwResourcesOpen(void *instance, RwInt32 offset, RwInt32 size)
{
    if (!instance || instance != RwEngineInstance || resourcesModule.numInstances ||
        draining || destroying ||
        offset < 0 || size < (RwInt32)sizeof(rwResourcesGlobals) ||
        RWSRCGLOBAL(resArenaInitSize) > INT_MAX) {
        report(E_RW_BADENGINESTATE);
        return NULL;
    }
    RwInt32 oldOffset = resourcesModule.globalsOffset;
    resourcesModule.globalsOffset = offset;
    rwResources *res = &RWRESOURCESGLOBAL(res);
    *res = (rwResources){0};
    rwLinkListInitialize(&res->entriesA);
    rwLinkListInitialize(&res->entriesB);
    res->usedEntries = &res->entriesA;
    res->freeEntries = &res->entriesB;
    draining = TRUE;
    RwBool ok = createArena(res, RWSRCGLOBAL(resArenaInitSize), rwMEMHINTDUR_GLOBAL);
    draining = FALSE;
    if (!ok) {
        resourcesModule.globalsOffset = oldOffset;
        return NULL;
    }
    resourcesModule.numInstances = 1;
    return instance;
}

RESOURCES_ABI RwBool RwResourcesFreeResEntry(RwResEntry *entry)
{
    if (!entry || busy(entry)) return FALSE;
    Destroying frame = {entry, destroying};
    destroying = &frame;
    /* Notify while ownerRef and list membership still describe the entry.
     * Nested eviction skips this entry; a recursive free cannot notify twice. */
    if (entry->destroyNotify) entry->destroyNotify(entry);
    if (entry->ownerRef) *entry->ownerRef = NULL;
    if (entry->link.next) {
        rwLinkListRemoveLLLink(&entry->link);
        RWRESOURCESGLOBAL(res.currentSize) -= entry->size;
        freeBlock(entry);
    } else {
        /* PC also accepts unlinked entries allocated outside the arena. */
        RwFree(entry);
    }
    destroying = frame.previous;
    return TRUE;
}

RESOURCES_ABI RwResEntry *RwResourcesAllocateResEntry(void *owner, RwResEntry **ownerRef,
                            RwInt32 size, RwResEntryDestroyNotify notify)
{
    /* Do not let destruction callbacks refill the arena during eviction.
     * This also bounds OOM recovery when a callback attempts to allocate. */
    if (!resourcesModule.numInstances || draining || destroying || size < 0 ||
        (size_t)size > SIZE_MAX - sizeof(RwResEntry)) goto fail;
    rwResources *res = &RWRESOURCESGLOBAL(res);
    size_t bytes = sizeof(RwResEntry) + (size_t)size;
    for (;;) {
        RwResEntry *entry = allocateBlock(bytes);
        if (entry) {
            *entry = (RwResEntry){.size = size, .owner = owner,
                                 .ownerRef = ownerRef, .destroyNotify = notify};
            rwLinkListAddLLLink(res->usedEntries, &entry->link);
            res->currentSize += size;
            if (ownerRef) *ownerRef = entry;
            return entry;
        }
        /* Retry after each eviction, including fragmentation and oversize
         * failures, as PC does. Old-frame entries precede current entries. */
        RwResEntry *victim = oldest(res->freeEntries);
        if (!victim) {
            victim = oldest(res->usedEntries);
            if (victim) {
                if (res->reusageSize > INT_MAX - victim->size) res->reusageSize = INT_MAX;
                else res->reusageSize += victim->size;
            }
        }
        if (!victim) break;
        RwResourcesFreeResEntry(victim);
    }
fail:
    if (ownerRef) *ownerRef = NULL;
    report(E_RW_INSUFFICIENTRESOURCES);
    return NULL;
}

RESOURCES_ABI void _rwResourcesPurge(void)
{
    if (!resourcesModule.numInstances || draining || destroying) return;
    rwResources *res = &RWRESOURCESGLOBAL(res);
    RwLinkList *used = res->usedEntries, *freeList = res->freeEntries;
    /* Preserve order: current entries first, older entries at the tail. */
    if (!rwLinkListEmpty(freeList)) {
        RwLLLink *first = freeList->link.next, *last = freeList->link.prev;
        used->link.prev->next = first;
        first->prev = used->link.prev;
        last->next = &used->link;
        used->link.prev = last;
        rwLinkListInitialize(freeList);
    }
    res->usedEntries = freeList;
    res->freeEntries = used;
    res->reusageSize = 0;
}

static void empty(void)
{
    rwResources *res = &RWRESOURCESGLOBAL(res);
    RwResEntry *entry;
    /* Restart each search: a notification may also free another entry. */
    /* A callback can use the public macro to move an entry between lists. */
    while ((entry = oldest(&res->entriesA)) != NULL ||
           (entry = oldest(&res->entriesB)) != NULL)
        RwResourcesFreeResEntry(entry);
    res->reusageSize = 0;
}

RESOURCES_ABI RwBool RwResourcesEmptyArena(void)
{
    if (!resourcesModule.numInstances || draining || destroying) return FALSE;
    draining = TRUE;
    empty();
    draining = FALSE;
    return TRUE;
}

RESOURCES_ABI RwBool RwResourcesSetArenaSize(RwUInt32 size)
{
    if (size > INT_MAX || draining || destroying) return report(E_RW_BADPARAM);
    if (!resourcesModule.numInstances) {
        if (!RwEngineInstance) return FALSE;
        RWSRCGLOBAL(resArenaInitSize) = size;
        return TRUE;
    }
    draining = TRUE;
    empty();
    rwResources *res = &RWRESOURCESGLOBAL(res);
    void *memory = res->memHeap;
    res->memHeap = NULL;
    res->maxSize = 0;
    firstBlock = NULL;
    if (memory) RwFree(memory);
    /* PC resize is destructive, not transactional. Failure leaves an empty,
     * disabled arena rather than a dangling heap. Zero explicitly disables. */
    RwBool ok = createArena(res, size, rwMEMHINTDUR_EVENT);
    draining = FALSE;
    return ok;
}

RESOURCES_ABI RwInt32 RwResourcesGetArenaSize(void)
{
    if (!RwEngineInstance) return 0;
    return resourcesModule.numInstances ? RWRESOURCESGLOBAL(res.maxSize) :
                                         (RwInt32)RWSRCGLOBAL(resArenaInitSize);
}

RESOURCES_ABI RwInt32 RwResourcesGetArenaUsage(void)
{
    if (!resourcesModule.numInstances) return 0;
    rwResources *res = &RWRESOURCESGLOBAL(res);
    RwInt32 usage = res->reusageSize;
    RwLLLink *end = rwLinkListGetTerminator(res->usedEntries);
    for (RwLLLink *p = rwLinkListGetFirstLLLink(res->usedEntries); p != end; p = p->next) {
        RwResEntry *entry = rwLLLinkGetData(p, RwResEntry, link);
        if (usage > INT_MAX - entry->size) return INT_MAX;
        usage += entry->size;
    }
    return usage;
}

RESOURCES_ABI void *_rwResourcesClose(void *instance, RwInt32 offset, RwInt32 size)
{
    (void)size;
    if (!resourcesModule.numInstances || instance != RwEngineInstance ||
        offset != resourcesModule.globalsOffset || draining || destroying) return NULL;
    draining = TRUE;
    empty();
    void *memory = RWRESOURCESGLOBAL(res.memHeap);
    RWRESOURCESGLOBAL(res.memHeap) = NULL;
    RWRESOURCESGLOBAL(res.maxSize) = 0;
    firstBlock = NULL;
    if (memory) RwFree(memory);
    resourcesModule.numInstances = 0;
    draining = FALSE;
    return instance;
}
#endif
