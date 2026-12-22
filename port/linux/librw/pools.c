#include "pools.h"
#include "services_abi.h"
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Private functions of the CPU reader. No PC object type crosses into rw.h. */
extern int LibrwPageStart(void);
extern void *LibrwPageAlloc(size_t, uint32_t);
extern void LibrwPageFree(void *);

typedef struct Page {
    RwLLLink link;
    unsigned char *data;
    uint32_t used, pins, hint;
    /* One byte per slot: pinned pages cannot reuse released slots. */
    unsigned char slots[];
} Page;

/* The game serializes each individual pool, not necessarily different pools. */
static size_t pages, released, allocations, frees, outstanding;
#define COUNT(counter, n) __atomic_fetch_add(&(counter), (n), __ATOMIC_RELAXED)

/* Select one allocator for the whole epoch. This also supports the host
 * freelist mode without booting the isolated engine or mixing page owners. */
static RwMemoryFunctions pageMemory;
RwBool LibrwPoolsStart(void) { return LibrwPoolsStartWithMemory(NULL); }
RwBool LibrwPoolsStartWithMemory(const RwMemoryFunctions *mem)
{
    if (pages != released || (!mem && !LibrwPageStart())) return FALSE;
    pageMemory = mem ? *mem : (RwMemoryFunctions){.rwmalloc = LibrwPageAlloc, .rwfree = LibrwPageFree};
    pages = released = allocations = frees = outstanding = 0;
    return TRUE;
}

void LibrwPoolsStop(void)
{
    if (getenv("GTASA_PORT_TRACE"))
        fprintf(stderr, "librw-pools: pages=%zu released=%zu allocated=%zu freed=%zu discarded=%zu\n",
                pages, released, allocations, frees, outstanding);
}

static Page *addPage(RwFreeList *pool, RwUInt32 hint)
{
    const size_t count = pool->entriesPerBlock, align = pool->alignment;
    const size_t prefix = sizeof(Page) + count + align - 1;
    if (count > (SIZE_MAX - prefix) / pool->entrySize) return NULL;
    Page *p = pageMemory.rwmalloc(prefix + count * pool->entrySize, hint);
    if (!p) return NULL;
    p->data = (unsigned char *)(((uintptr_t)(p->slots + count) + align - 1) & ~(uintptr_t)(align - 1));
    p->used = p->pins = 0;
    p->hint = hint;
    memset(p->slots, 0, count);
    rwLinkListAddLLLink(&pool->blockList, &p->link);
    COUNT(pages, 1);
    return p;
}

static void dropPage(Page *page)
{
    rwLinkListRemoveLLLink(&page->link);
    COUNT(outstanding, page->used);
    COUNT(released, 1);
    pageMemory.rwfree(page);
}

void LibrwPoolDispose(RwFreeList *pool)
{
    while (rwLinkListGetFirstLLLink(&pool->blockList) != rwLinkListGetTerminator(&pool->blockList)) {
        Page *page = (Page *)rwLinkListGetFirstLLLink(&pool->blockList);
        if (page->pins) abort(); /* Destroying the pool itself inside a visit is invalid. */
        if (page->used && getenv("GTASA_PORT_TRACE"))
            fprintf(stderr, "librw-pool-end: hint=0x%x stride=%u live=%u\n",
                    RwMemoryHintGetChunkID(page->hint), pool->entrySize, page->used);
        dropPage(page);
    }
}

RwBool LibrwPoolInit(RwFreeList *pool, RwUInt32 bytes, RwUInt32 count, RwUInt32 align, RwUInt32 blocks, RwUInt32 hint)
{
    if (!pool || !bytes || bytes > INT_MAX || !count || count > INT_MAX || blocks > INT_MAX ||
        !align || align > INT_MAX || (align & (align - 1))) return FALSE;
    const uint64_t stride = ((uint64_t)bytes + align - 1) & ~((uint64_t)align - 1);
    if (stride > INT_MAX || stride * count > UINT32_MAX) return FALSE;
    pool->alignment = align;
    pool->entriesPerBlock = count;
    pool->entrySize = (RwUInt32)stride;
    pool->heapSize = (count + 7) >> 3;
    rwLinkListInitialize(&pool->blockList);
    while (blocks--) {
        if (!addPage(pool, hint)) {
            LibrwPoolDispose(pool);
            return FALSE;
        }
    }
    return TRUE;
}

void *LibrwPoolAlloc(RwFreeList *pool, RwUInt32 hint)
{
    RwLLLink *it = rwLinkListGetFirstLLLink(&pool->blockList);
    const RwLLLink *end = rwLinkListGetTerminator(&pool->blockList);
    while (it != end) {
        Page *candidate = (Page *)it;
        if (!candidate->pins && candidate->used < pool->entriesPerBlock) break;
        it = rwLLLinkGetNext(it);
    }
    Page *p = it == end ? addPage(pool, hint) : (Page *)it;
    if (!p) return NULL;
    unsigned char *slot = memchr(p->slots, 0, pool->entriesPerBlock);
    if (!slot) return NULL;
    *slot = 1;
    if (!p->used) p->hint = hint;
    ++p->used;
    COUNT(allocations, 1);
    return p->data + (size_t)(slot - p->slots) * pool->entrySize;
}

RwFreeList *LibrwPoolRelease(RwFreeList *pool, void *entry)
{
    RwLLLink *it = rwLinkListGetFirstLLLink(&pool->blockList);
    const RwLLLink *end = rwLinkListGetTerminator(&pool->blockList);
    for (; it != end; it = rwLLLinkGetNext(it)) {
        Page *p = (Page *)it;
        uintptr_t delta = (uintptr_t)entry - (uintptr_t)p->data;
        if (delta >= (size_t)pool->entriesPerBlock * pool->entrySize) continue;
        if (delta % pool->entrySize) return NULL;
        size_t index = delta / pool->entrySize;
        if (p->slots[index] != 1) return NULL;
        p->slots[index] = 0;
        --p->used;
        COUNT(frees, 1);
        if (!p->used && !p->pins && (pool->flags & rwFREELISTFLAG_FREEBLOCKS)) dropPage(p);
        return pool;
    }
    return NULL;
}

RwInt32 LibrwPoolPurge(RwFreeList *pool)
{
    RwLLLink *it = rwLinkListGetFirstLLLink(&pool->blockList);
    const RwLLLink *end = rwLinkListGetTerminator(&pool->blockList);
    uint64_t bytes = 0;
    while (it != end) {
        Page *p = (Page *)it;
        it = rwLLLinkGetNext(it);
        if (!p->used && !p->pins) {
            dropPage(p);
            bytes += pool->entrySize; /* PC reports one entry size per purged block. */
        }
    }
    return bytes > INT_MAX ? INT_MAX : (RwInt32)bytes;
}

RwFreeList *LibrwPoolVisit(RwFreeList *pool, RwFreeListCallBack callback, void *context)
{
    if (!callback) return NULL;
    RwLLLink *first = rwLinkListGetFirstLLLink(&pool->blockList);
    const RwLLLink *end = rwLinkListGetTerminator(&pool->blockList);
    /* Freeze the original page chain. Callbacks can release neighbours,
       recurse or allocate new pages at the head, but never reuse a pinned slot. */
    for (RwLLLink *it = first; it != end; it = rwLLLinkGetNext(it)) ++((Page *)it)->pins;
    for (RwLLLink *it = first; it != end;) {
        Page *p = (Page *)it;
        for (uint32_t k = 0; k < pool->entriesPerBlock; ++k)
            if (p->slots[k] == 1) callback(p->data + (size_t)k * pool->entrySize, context);
        it = rwLLLinkGetNext(it);
        if (!--p->pins && !p->used && (pool->flags & rwFREELISTFLAG_FREEBLOCKS)) dropPage(p);
    }
    return pool;
}
