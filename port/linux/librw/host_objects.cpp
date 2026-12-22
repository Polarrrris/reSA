#include "host_objects.h"
#include "reader.h"
#include <rw.h>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <new>

// Live PC objects cannot be reinterpreted as librw classes. Let the CPU engine
// own the storage and live list while the host consumes its original payload.
struct LibrwObjectStore {
    rw::MemoryFunctions memory;
    rw::LinkList objects;
    std::mutex mutex;
    const char *name;
    unsigned bytes;
    rw::uint32 hint;
    size_t allocated = 0, freed = 0;
    bool closing = false;
};

namespace {
struct alignas(std::max_align_t) Entry {
    rw::LLLink link;
    LibrwObjectStore *owner;
    unsigned bytes;
};
}

// The PC allocator opens before the game's memory callbacks are installed.
// Resolve the isolated reader allocator once, never while visiting live objects.
static rw::MemoryFunctions pageMemory;
extern "C" int LibrwPageStart()
{
    std::lock_guard<std::mutex> lock(cpuReader::mutex);
    if (!cpuReader::ready()) return 0;
    pageMemory = rw::Engine::memfuncs;
    return 1;
}
extern "C" void *LibrwPageAlloc(size_t bytes, uint32_t hint) { return pageMemory.rwmalloc(bytes, hint); }
extern "C" void LibrwPageFree(void *page) { pageMemory.rwfree(page); }

LibrwObjectStore *LibrwObjectsOpen(LibrwObjectKind kind, int bytes)
{
    if (bytes <= 0 || unsigned(kind) >= LIBRW_KIND_COUNT)
        return nullptr;
    std::lock_guard<std::mutex> lock(cpuReader::mutex);
    if (!cpuReader::ready())
        return nullptr;
    auto *store = new (std::nothrow) LibrwObjectStore;
    if (!store)
        return nullptr;
    static const char *const names[] = {"frame", "atomic", "clump", "material", "geometry", "morph",
                                        "raster", "texture", "dictionary", "camera", "light", "world", "image"};
    static const rw::uint32 ids[] = {rw::ID_FRAMELIST, rw::ID_ATOMIC, rw::ID_CLUMP,
                                     rw::ID_MATERIAL, rw::ID_GEOMETRY, rw::ID_GEOMETRY,
                                     rw::ID_RASTERMODULE, rw::ID_TEXTURE, rw::ID_TEXDICTIONARY,
                                     rw::ID_CAMERA, rw::ID_LIGHT, rw::ID_WORLD, rw::ID_IMAGE};
    static_assert(sizeof(names) / sizeof(*names) == LIBRW_KIND_COUNT &&
                  sizeof(ids) / sizeof(*ids) == LIBRW_KIND_COUNT, "Missing live object metadata");
    store->memory = rw::Engine::memfuncs;
    store->objects.init();
    store->name = names[kind];
    store->bytes = unsigned(bytes);
    store->hint = rw::MEMDUR_EVENT | ids[kind];
    return store;
}

void *LibrwObjectNew(LibrwObjectStore *store)
{
    return LibrwObjectResize(store, nullptr, store->bytes);
}

void *LibrwObjectResize(LibrwObjectStore *store, void *previous, unsigned bytes)
{
    std::lock_guard<std::mutex> lock(store->mutex);
    if (store->closing || bytes < store->bytes)
        return nullptr;
    // Direct allocator calls avoid librw's global allocLocation on worker threads.
    void *block = store->memory.rwmalloc(sizeof(Entry) + bytes, store->hint);
    if (!block)
        return nullptr;
    Entry *entry = new (block) Entry;
    entry->owner = store;
    entry->bytes = bytes;
    store->objects.append(&entry->link);
    ++store->allocated;
    void *payload = std::memset(entry + 1, 0, bytes);
    if (previous) {
        auto *old = static_cast<Entry *>(previous) - 1;
        if (old->owner != store) std::abort();
        std::memcpy(payload, previous, old->bytes < bytes ? old->bytes : bytes);
        old->link.remove();
        old->~Entry();
        store->memory.rwfree(old);
        ++store->freed;
    }
    return payload;
}

void LibrwObjectFree(LibrwObjectStore *store, void *object)
{
    std::lock_guard<std::mutex> lock(store->mutex);
    auto *entry = static_cast<Entry *>(object) - 1;
    if (entry->owner != store) {
        std::fprintf(stderr, "librw-objects: incorrect store for %s\n", store->name);
        std::abort();
    }
    entry->link.remove();
    entry->~Entry();
    store->memory.rwfree(entry);
    ++store->freed;
}

void LibrwObjectsClose(LibrwObjectStore *store, LibrwObjectCleanup cleanup)
{
    // Engine shutdown is quiescent. A clump destructor can release other
    // entries, so don't hold a lock or save a next pointer across callbacks.
    store->closing = true;
    const size_t pending = store->allocated - store->freed;
    while (!store->objects.isEmpty()) {
        auto *first = store->objects.link.next;
        Entry *entry = LLLinkGetData(first, Entry, link);
        if (cleanup)
            cleanup(entry + 1, nullptr);
        else
            LibrwObjectFree(store, entry + 1);
        if (store->objects.link.next == first) {
            std::fprintf(stderr, "librw-objects: %s destructor did not release object\n", store->name);
            std::abort();
        }
    }
    if (std::getenv("GTASA_PORT_TRACE"))
        std::fprintf(stderr, "librw-objects: %s allocated=%zu freed=%zu pending=%zu\n",
                     store->name, store->allocated, store->freed, pending);
    delete store;
}
