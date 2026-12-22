#include "pools.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

struct Visit { RwFreeList *pool; void *earlier, *later; int count, nested; };
static void count(void *object, void *context)
{
    struct Visit *v = context;
    assert(object != v->earlier);
    ++v->nested;
}
static void visit(void *object, void *context)
{
    struct Visit *v = context;
    assert(object != v->earlier && object != v->later);
    if (!v->count++) {
        assert(LibrwPoolRelease(v->pool, v->earlier));
        v->later = LibrwPoolAlloc(v->pool, 0);
        assert(v->later && v->later != v->earlier);
        assert(LibrwPoolVisit(v->pool, count, v));
    }
    assert(LibrwPoolRelease(v->pool, object));
}
int main(void)
{
    for (int run = 0; run < 8; ++run) {
        assert(LibrwPoolsStart());
        RwFreeList pool = {0};
        assert(!LibrwPoolInit(&pool, 0, 1, 4, 0, 0));
        assert(!LibrwPoolInit(&pool, 4, 1, 3, 0, 0));
        assert(!LibrwPoolInit(&pool, UINT32_MAX, 1, 8, 0, 0));
        assert(LibrwPoolInit(&pool, 83, 9, 64, 2, 0));
        assert(pool.entrySize == 128 && LibrwPoolPurge(&pool) == 256);
        pool.flags = rwFREELISTFLAG_FREEBLOCKS;
        struct Visit v = {&pool, NULL, NULL, 0, 0};
        for (int i = 0; i < 23; ++i) {
            void *p = LibrwPoolAlloc(&pool, 0);
            assert(p && !((uintptr_t)p & 63));
            assert(!LibrwPoolRelease(&pool, (char *)p + 1));
            if (!i) v.earlier = p;
        }
        assert(LibrwPoolVisit(&pool, visit, &v));
        assert(v.count == 22 && v.nested == 23);
        assert(LibrwPoolRelease(&pool, v.later));
        assert(!LibrwPoolRelease(&pool, v.later));
        assert(!LibrwPoolPurge(&pool));
        LibrwPoolDispose(&pool);
        LibrwPoolsStop();
    }
    puts("Reader pools: aligned growth, nested traversal, release, purge and reopen passed");
}
