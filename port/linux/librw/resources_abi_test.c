#include "resources_abi.h"
#include <assert.h>
#include <limits.h>
#include <stdint.h>

static struct TestEngine {
    RwGlobals globals;
    rwResourcesGlobals resources;
} engine;
static union { long double alignment; unsigned char bytes[8256]; } backing;
static int allocations, releases, live, reject, notices;
static size_t reserved;
static RwError error;
static RwResEntry *other, *moved;

static void *allocate(size_t size, RwUInt32 hint)
{
    (void)hint;
    ++allocations;
    if (reject) return NULL;
    assert(!live && size <= 8192);
    live = 1;
    reserved = size;
    /* Deliberately unaligned to check all alignment slack is in-budget. */
    return backing.bytes + 1;
}

static void release(void *p)
{
    assert(live && p == backing.bytes + 1);
    ++releases;
    live = 0;
}

static void checkEntry(RwResEntry *entry, int size)
{
    assert(entry && entry->size == size && !((uintptr_t)entry & 31));
    assert((unsigned char *)entry >= backing.bytes + 1);
    assert((unsigned char *)(entry + 1) + size <= backing.bytes + 1 + reserved);
}

static void reenter(RwResEntry *entry)
{
    ++notices;
    assert(entry->ownerRef && *entry->ownerRef == entry && entry->link.next);
    assert(!RwResourcesFreeResEntry(entry));
    if (other) {
        RwResEntry *victim = other;
        other = NULL;
        assert(RwResourcesFreeResEntry(victim));
    }
    RwResEntry *ref = entry;
    assert(!RwResourcesAllocateResEntry(NULL, &ref, 1, NULL) && !ref);
    assert(!RwResourcesSetArenaSize(4096));
    assert(!RwResourcesEmptyArena());
    assert(!_rwResourcesClose(&engine, offsetof(struct TestEngine, resources), sizeof(engine.resources)));
    _rwResourcesPurge();
    if (moved) (void)RwResourcesUseResEntry(moved);
}

void resourcesTest(void)
{
    void *saved = RwEngineInstance;
    RwEngineInstance = &engine;
    RwErrorGet(&error);
    const RwInt32 offset = offsetof(struct TestEngine, resources);
    engine.globals.memoryFuncs.rwmalloc = allocate;
    engine.globals.memoryFuncs.rwfree = release;
    assert(RwResourcesSetArenaSize(4096));
    reject = 1;
    assert(!_rwResourcesOpen(&engine, offset, sizeof(engine.resources)));
    assert(!live && RwErrorGet(&error)->errorCode == E_RW_NOMEM);
    reject = 0;
    assert(_rwResourcesOpen(&engine, offset, sizeof(engine.resources)) == &engine);
    assert(live && RwResourcesGetArenaSize() == 4096);
    int count = allocations;
    RwResEntry *a = NULL, *b = NULL, *c = NULL;
    assert(RwResourcesAllocateResEntry(NULL, &a, 128, NULL));
    assert(RwResourcesAllocateResEntry(NULL, &b, 129, NULL));
    assert(RwResourcesAllocateResEntry(NULL, &c, 130, NULL));
    checkEntry(a, 128); checkEntry(b, 129); checkEntry(c, 130);
    assert(allocations == count && RwResourcesGetArenaUsage() == 387);
    assert(RwResourcesFreeResEntry(b) && !b);
    assert(RwResourcesFreeResEntry(a) && !a);
    assert(RwResourcesFreeResEntry(c) && !c);
    /* Coalescing must recover a block nearly as large as the whole arena. */
    assert(RwResourcesAllocateResEntry(NULL, &a, 3800, NULL));
    checkEntry(a, 3800);
    _rwResourcesPurge();
    assert(RwResourcesGetArenaUsage() == 0);
    (void)RwResourcesUseResEntry(a);
    assert(RwResourcesGetArenaUsage() == 3800);
    /* PC exhausts both lists even when the request cannot fit. */
    assert(!RwResourcesAllocateResEntry(NULL, &b, 4096, NULL));
    assert(!a && !b && RwErrorGet(&error)->errorCode == E_RW_INSUFFICIENTRESOURCES);
    assert(allocations == count);
    /* Drain must revisit A after a B callback moves an older entry to A. */
    if (engine.resources.res.usedEntries != &engine.resources.res.entriesB)
        _rwResourcesPurge();
    assert(RwResourcesAllocateResEntry(NULL, &a, 32, reenter));
    assert(RwResourcesAllocateResEntry(NULL, &moved, 32, NULL));
    assert(RwResourcesAllocateResEntry(NULL, &other, 32, NULL));
    _rwResourcesPurge();
    assert(RwResourcesEmptyArena());
    assert(!a && !moved && !other && notices == 1);
    assert(RwResourcesGetArenaUsage() == 0);
    assert(rwLinkListEmpty(&engine.resources.res.entriesA));
    assert(rwLinkListEmpty(&engine.resources.res.entriesB));
    assert(RwResourcesAllocateResEntry(NULL, &a, 128, NULL));
    RwErrorGet(&error);
    reject = 1;
    assert(!RwResourcesSetArenaSize(8192));
    assert(!a && !live && !engine.resources.res.memHeap);
    assert(RwResourcesGetArenaSize() == 0 && RwErrorGet(&error)->errorCode == E_RW_NOMEM);
    reject = 0;
    assert(!RwResourcesSetArenaSize(1));
    assert(!live && RwErrorGet(&error)->errorCode == E_RW_INSUFFICIENTRESOURCES);
    assert(RwResourcesSetArenaSize(0) && !live);
    assert(!RwResourcesAllocateResEntry(NULL, &a, 0, NULL) && !a);
    assert(RwResourcesSetArenaSize(4096));
    count = allocations;
    assert(!RwResourcesSetArenaSize(UINT_MAX));
    assert(allocations == count && RwResourcesGetArenaSize() == 4096);
    assert(_rwResourcesClose(&engine, offset, sizeof(engine.resources)) == &engine);
    assert(!live && releases > 0);
    assert(!_rwResourcesClose(&engine, offset, sizeof(engine.resources)));
    assert(_rwResourcesOpen(&engine, offset, sizeof(engine.resources)) == &engine);
    assert(_rwResourcesClose(&engine, offset, sizeof(engine.resources)) == &engine);
    RwErrorGet(&error);
    RwEngineInstance = saved;
}
