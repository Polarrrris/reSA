#include "host_objects.h"
#include "reader.h"
#include <rw.h>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <thread>

namespace {
rw::MemoryFunctions allocator;
unsigned calls, releases;
void *failSecond(size_t n, rw::uint32 hint)
{
    if (++calls == 2) return nullptr;
    return allocator.rwmalloc(n, hint);
}
void countFree(void *p)
{
    ++releases;
    allocator.rwfree(p);
}
LibrwObjectStore *clumps, *atomics;
void *sibling;
unsigned cleaned;
void cleanup(void *p, void *)
{
    assert(!LibrwObjectNew(clumps));
    auto *child = *static_cast<void **>(p);
    if (child) LibrwObjectFree(atomics, child);
    if (sibling) {
        LibrwObjectFree(clumps, sibling);
        sibling = nullptr;
    }
    LibrwObjectFree(clumps, p);
    ++cleaned;
}
void exercise(LibrwObjectStore *store)
{
    for (unsigned i = 0; i < 1000; ++i) {
        void *p = LibrwObjectNew(store);
        assert(p && uintptr_t(p) % alignof(std::max_align_t) == 0);
        std::memset(p, 0xa5, 271);
        LibrwObjectFree(store, p);
    }
}
}

int main()
{
    assert(!LibrwObjectsOpen(LIBRW_FRAME, -1) && !LibrwObjectsOpen(LIBRW_FRAME, 0));
    assert(cpuReader::ready());
    assert(!LibrwObjectsOpen(LIBRW_KIND_COUNT, 128));
    for (int i = LIBRW_RASTER; i < LIBRW_KIND_COUNT; ++i) {
        auto *store = LibrwObjectsOpen(static_cast<LibrwObjectKind>(i), 137);
        assert(store);
        auto *object = static_cast<unsigned char *>(LibrwObjectNew(store));
        assert(object && !object[136]);
        object[136] = 42;
        LibrwObjectFree(store, object);
        LibrwObjectsClose(store, nullptr);
    }
    allocator = rw::Engine::memfuncs;
    rw::Engine::memfuncs.rwmalloc = failSecond;
    rw::Engine::memfuncs.rwfree = countFree;
    auto *frames = LibrwObjectsOpen(LIBRW_FRAME, 64);
    rw::Engine::memfuncs = allocator;
    assert(frames);
    auto *first = static_cast<unsigned char *>(LibrwObjectNew(frames));
    assert(first);
    first[63] = 0xab;
    assert(!LibrwObjectResize(frames, first, 63));
    assert(!LibrwObjectResize(frames, first, 512) && first[63] == 0xab);
    auto *grown = static_cast<unsigned char *>(LibrwObjectResize(frames, first, 512));
    assert(grown && grown[63] == 0xab && grown[511] == 0);
    auto *shrunk = static_cast<unsigned char *>(LibrwObjectResize(frames, grown, 64));
    assert(shrunk && shrunk[63] == 0xab);
    LibrwObjectFree(frames, shrunk);
    assert(LibrwObjectNew(frames));
    LibrwObjectsClose(frames, nullptr);
    assert(calls == 5 && releases == 4);

    for (int i = 0; i < 8; ++i) {
        atomics = LibrwObjectsOpen(LIBRW_ATOMIC, 271);
        clumps = LibrwObjectsOpen(LIBRW_CLUMP, int(sizeof(void *)));
        assert(atomics && clumps);
        std::thread worker(exercise, atomics);
        exercise(atomics);
        worker.join();
        auto **owner = static_cast<void **>(LibrwObjectNew(clumps));
        assert(owner && !*owner);
        *owner = LibrwObjectNew(atomics);
        sibling = LibrwObjectNew(clumps);
        assert(*owner && sibling && LibrwObjectNew(clumps));
        cleaned = 0;
        LibrwObjectsClose(clumps, cleanup);
        assert(cleaned == 2 && !sibling);
        LibrwObjectsClose(atomics, nullptr);
    }
    std::puts("Aligned storage, failure recovery, threaded release, nested cleanup and reopen passed");
}
