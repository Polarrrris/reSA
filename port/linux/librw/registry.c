#include "registry.h"
#include <rpworld.h>
#include <limits.h>
#include <stdint.h>
#include <string.h>

/* Stable addresses are needed by the PC geometry pipeline, which walks
 * firstRegEntry directly. Pages never move and there is no per-entry free. */
typedef struct Page {
    struct Page *next;
    RwInt32 used;
    RwPluginRegEntry entries[];
} Page;
static struct {
    Page *first, *current;
    RwInt32 capacity;
    void *(*allocate)(size_t);
    void (*release)(void *);
    RwUInt32 (*instances)(void);
    void (*error)(void);
} table;

void LibrwRegistryBindEngine(RwUInt32 (*instances)(void), void (*error)(void))
{
    table.instances = instances;
    table.error = error;
}

static Page *newPage(void)
{
    Page *p = table.allocate(sizeof(Page) + (size_t)table.capacity * sizeof(RwPluginRegEntry));
    if (p) {
        p->next = NULL;
        p->used = 0;
    }
    return p;
}

RwBool LibrwRegistryOpen(RwInt32 capacity, RwInt32 preallocate, void *(*allocate)(size_t), void (*release)(void *))
{
    if (table.allocate || !allocate || !release || capacity <= 0 || preallocate < 0 ||
        (size_t)capacity > (SIZE_MAX - sizeof(Page)) / sizeof(RwPluginRegEntry)) return FALSE;
    table.capacity = capacity;
    table.allocate = allocate;
    table.release = release;
    while (preallocate--) {
        Page *p = newPage();
        if (!p) {
            LibrwRegistryClose();
            return FALSE;
        }
        p->next = table.first;
        table.first = p;
    }
    table.current = table.first;
    return TRUE;
}

void LibrwRegistryClose(void)
{
    while (table.first) {
        Page *p = table.first;
        table.first = p->next;
        for (RwInt32 i = 0; i < p->used; ++i) {
            RwPluginRegistry *reg = p->entries[i].parentRegistry;
            reg->firstRegEntry = reg->lastRegEntry = NULL;
            reg->sizeOfStruct = reg->origSizeOfStruct;
        }
        table.release(p);
    }
    memset(&table, 0, sizeof(table));
}

RwPluginRegEntry *LibrwRegistryFind(const RwPluginRegistry *reg, RwUInt32 id)
{
    for (RwPluginRegEntry *e = reg->firstRegEntry; e; e = e->nextRegEntry)
        if (e->pluginID == id) return e;
    return NULL;
}

RwInt32 LibrwRegistryAdd(RwPluginRegistry *reg, RwInt32 bytes, RwUInt32 id, RwPluginObjectConstructor ctor,
                         RwPluginObjectDestructor dtor, RwPluginObjectCopy copy)
{
    if (!table.allocate || bytes < 0 || reg->sizeOfStruct < 0) return -1;
    const int64_t mask = sizeof(void *) - 1;
    const int64_t end = reg->sizeOfStruct + (((int64_t)bytes + mask) & ~mask);
    if (end > INT_MAX || (reg->maxSizeOfStruct && end > reg->maxSizeOfStruct)) return -1;
    if (!table.current || table.current->used == table.capacity) {
        Page **next = table.current ? &table.current->next : &table.first;
        if (!*next) *next = newPage();
        if (!*next) return -1;
        table.current = *next;
    }
    RwPluginRegEntry *e = &table.current->entries[table.current->used++];
    memset(e, 0, sizeof(*e));
    e->parentRegistry = reg;
    e->pluginID = id;
    e->offset = reg->sizeOfStruct;
    e->size = bytes;
    e->constructCB = ctor;
    e->destructCB = dtor;
    e->copyCB = copy;
    e->prevRegEntry = reg->lastRegEntry;
    if (reg->lastRegEntry) reg->lastRegEntry->nextRegEntry = e;
    else reg->firstRegEntry = e;
    reg->lastRegEntry = e;
    reg->sizeOfStruct = (RwInt32)end;
    return e->offset;
}

static void unwind(RwPluginRegEntry *e, void *object)
{
    for (; e; e = e->prevRegEntry)
        if (e->destructCB) e->destructCB(object, e->offset, e->size);
}

RwBool LibrwRegistryInit(const RwPluginRegistry *reg, void *object)
{
    for (RwPluginRegEntry *e = reg->firstRegEntry; e; e = e->nextRegEntry) {
        if (e->constructCB && !e->constructCB(object, e->offset, e->size)) {
            unwind(e->prevRegEntry, object);
            return FALSE;
        }
    }
    return TRUE;
}

void LibrwRegistryDestroy(const RwPluginRegistry *reg, void *object)
{
    unwind(reg->lastRegEntry, object);
}

void LibrwRegistryCopy(const RwPluginRegistry *reg, void *dst, const void *src)
{
    for (RwPluginRegEntry *e = reg->firstRegEntry; e; e = e->nextRegEntry)
        if (e->copyCB) e->copyCB(dst, src, e->offset, e->size);
}

__attribute__((visibility("default")))
RwInt32 _rwPluginRegistryAddPlugin(RwPluginRegistry *reg, RwInt32 bytes, RwUInt32 id,
                                  RwPluginObjectConstructor ctor, RwPluginObjectDestructor dtor,
                                  RwPluginObjectCopy copy)
{
    if (table.instances && table.instances()) {
        if (table.error) table.error();
        return -1;
    }
    RwPluginRegEntry *existing = LibrwRegistryFind(reg, id);
    if (existing) {
        if (table.error) table.error();
        return existing->offset;
    }
    return LibrwRegistryAdd(reg, bytes, id, ctor, dtor, copy);
}

__attribute__((visibility("default")))
RwInt32 _rwPluginRegistryAddPluginStream(RwPluginRegistry *reg, RwUInt32 id, RwPluginDataChunkReadCallBack read,
                                         RwPluginDataChunkWriteCallBack write, RwPluginDataChunkGetSizeCallBack size)
{
    RwPluginRegEntry *e = LibrwRegistryFind(reg, id);
    if (!e) return -1;
    e->readCB = read;
    e->writeCB = write;
    e->getSizeCB = size;
    return e->offset;
}

RwPluginRegistry *LibrwRwFrameRegistry(void)
{
    static RwPluginRegistry registry = {sizeof(RwFrame), sizeof(RwFrame)};
    return &registry;
}

__attribute__((visibility("default")))
RwInt32 RwFrameRegisterPlugin(RwInt32 size, RwUInt32 pluginID, RwPluginObjectConstructor constructCB,
                              RwPluginObjectDestructor destructCB, RwPluginObjectCopy copyCB)
{
    return _rwPluginRegistryAddPlugin(LibrwRwFrameRegistry(), size, pluginID, constructCB, destructCB, copyCB);
}

__attribute__((visibility("default")))
RwInt32 RwFrameRegisterPluginStream(RwUInt32 id, RwPluginDataChunkReadCallBack read,
    RwPluginDataChunkWriteCallBack write, RwPluginDataChunkGetSizeCallBack size)
{
    return _rwPluginRegistryAddPluginStream(LibrwRwFrameRegistry(), id, read, write, size);
}

RwPluginRegistry *LibrwRwTextureRegistry(void)
{
    static RwPluginRegistry registry = {sizeof(RwTexture), sizeof(RwTexture)};
    return &registry;
}

__attribute__((visibility("default")))
RwInt32 RwTextureRegisterPlugin(RwInt32 size, RwUInt32 pluginID, RwPluginObjectConstructor constructCB,
                                RwPluginObjectDestructor destructCB, RwPluginObjectCopy copyCB)
{
    return _rwPluginRegistryAddPlugin(LibrwRwTextureRegistry(), size, pluginID, constructCB, destructCB, copyCB);
}

__attribute__((visibility("default")))
RwInt32 RwTextureRegisterPluginStream(RwUInt32 pluginID, RwPluginDataChunkReadCallBack readCB,
                                      RwPluginDataChunkWriteCallBack writeCB,
                                      RwPluginDataChunkGetSizeCallBack getSizeCB)
{
    RwInt32 plug;

    plug = _rwPluginRegistryAddPluginStream(LibrwRwTextureRegistry(), pluginID, readCB, writeCB, getSizeCB);

    return plug;
}

RwPluginRegistry *LibrwRwTexDictionaryRegistry(void)
{
    static RwPluginRegistry registry = {sizeof(RwTexDictionary), sizeof(RwTexDictionary)};
    return &registry;
}

__attribute__((visibility("default")))
RwInt32 RwTexDictionaryRegisterPlugin(RwInt32 size, RwUInt32 pluginID, RwPluginObjectConstructor constructCB,
                                      RwPluginObjectDestructor destructCB, RwPluginObjectCopy copyCB)
{
    return _rwPluginRegistryAddPlugin(LibrwRwTexDictionaryRegistry(), size, pluginID, constructCB, destructCB, copyCB);
}

__attribute__((visibility("default")))
RwInt32 RwTexDictionaryRegisterPluginStream(RwUInt32 pluginID, RwPluginDataChunkReadCallBack readCB,
                                            RwPluginDataChunkWriteCallBack writeCB,
                                            RwPluginDataChunkGetSizeCallBack getSizeCB)
{
    RwInt32 plug;

    plug = _rwPluginRegistryAddPluginStream(LibrwRwTexDictionaryRegistry(), pluginID, readCB, writeCB, getSizeCB);

    return plug;
}

RwPluginRegistry *LibrwRpGeometryRegistry(void)
{
    static RwPluginRegistry registry = {sizeof(RpGeometry), sizeof(RpGeometry)};
    return &registry;
}

__attribute__((visibility("default")))
RwInt32 RpGeometryRegisterPlugin(RwInt32 size, RwUInt32 pluginID, RwPluginObjectConstructor constructCB,
                                 RwPluginObjectDestructor destructCB, RwPluginObjectCopy copyCB)
{
    return _rwPluginRegistryAddPlugin(LibrwRpGeometryRegistry(), size, pluginID, constructCB, destructCB, copyCB);
}

__attribute__((visibility("default")))
RwInt32 RpGeometryRegisterPluginStream(RwUInt32 pluginID, RwPluginDataChunkReadCallBack readCB,
                                       RwPluginDataChunkWriteCallBack writeCB, RwPluginDataChunkGetSizeCallBack getSizeCB)
{
    return _rwPluginRegistryAddPluginStream(LibrwRpGeometryRegistry(), pluginID, readCB, writeCB, getSizeCB);
}

RwPluginRegistry *LibrwRpAtomicRegistry(void)
{
    static RwPluginRegistry registry = {sizeof(RpAtomic), sizeof(RpAtomic)};
    return &registry;
}

__attribute__((visibility("default")))
RwInt32 RpAtomicRegisterPlugin(RwInt32 size, RwUInt32 pluginID, RwPluginObjectConstructor constructCB,
                               RwPluginObjectDestructor destructCB, RwPluginObjectCopy copyCB)
{
    return _rwPluginRegistryAddPlugin(LibrwRpAtomicRegistry(), size, pluginID, constructCB, destructCB, copyCB);
}

__attribute__((visibility("default")))
RwInt32 RpAtomicRegisterPluginStream(RwUInt32 pluginID, RwPluginDataChunkReadCallBack readCB,
                                     RwPluginDataChunkWriteCallBack writeCB, RwPluginDataChunkGetSizeCallBack getSizeCB)
{
    return _rwPluginRegistryAddPluginStream(LibrwRpAtomicRegistry(), pluginID, readCB, writeCB, getSizeCB);
}

RwPluginRegistry *LibrwRpClumpRegistry(void)
{
    static RwPluginRegistry registry = {sizeof(RpClump), sizeof(RpClump)};
    return &registry;
}

__attribute__((visibility("default")))
RwInt32 RpClumpRegisterPlugin(RwInt32 size, RwUInt32 pluginID, RwPluginObjectConstructor constructCB,
                              RwPluginObjectDestructor destructCB, RwPluginObjectCopy copyCB)
{
    return _rwPluginRegistryAddPlugin(LibrwRpClumpRegistry(), size, pluginID, constructCB, destructCB, copyCB);
}

__attribute__((visibility("default")))
RwInt32 RpClumpRegisterPluginStream(RwUInt32 pluginID, RwPluginDataChunkReadCallBack readCB,
                                    RwPluginDataChunkWriteCallBack writeCB, RwPluginDataChunkGetSizeCallBack getSizeCB)
{
    return _rwPluginRegistryAddPluginStream(LibrwRpClumpRegistry(), pluginID, readCB, writeCB, getSizeCB);
}

RwPluginRegistry *LibrwMaterialRegistry(void)
{
    static RwPluginRegistry registry = {sizeof(RpMaterial), sizeof(RpMaterial)};
    return &registry;
}

__attribute__((visibility("default")))
RwInt32 RpMaterialRegisterPlugin(RwInt32 size, RwUInt32 pluginID, RwPluginObjectConstructor constructCB,
                                 RwPluginObjectDestructor destructCB, RwPluginObjectCopy copyCB)
{
    return _rwPluginRegistryAddPlugin(LibrwMaterialRegistry(), size, pluginID, constructCB, destructCB, copyCB);
}

__attribute__((visibility("default")))
RwInt32 RpMaterialRegisterPluginStream(RwUInt32 pluginID, RwPluginDataChunkReadCallBack readCB,
                                       RwPluginDataChunkWriteCallBack writeCB,
                                       RwPluginDataChunkGetSizeCallBack getSizeCB)
{
    return _rwPluginRegistryAddPluginStream(LibrwMaterialRegistry(), pluginID, readCB, writeCB, getSizeCB);
}

__attribute__((visibility("default"))) RwBool _rwPluginRegistrySetStaticPluginsSize(RwPluginRegistry *reg, RwInt32 bytes)
{
    if (reg->sizeOfStruct != reg->origSizeOfStruct || bytes < 0 || bytes > INT_MAX - reg->sizeOfStruct)
        return FALSE;
    if (reg->maxSizeOfStruct <= 0 || bytes < reg->maxSizeOfStruct)
        reg->maxSizeOfStruct = reg->sizeOfStruct + bytes;
    reg->staticAlloc = TRUE;
    return TRUE;
}

__attribute__((visibility("default"))) RwInt32 _rwPluginRegistryGetPluginOffset(const RwPluginRegistry *reg, RwUInt32 id)
{
    const RwPluginRegEntry *e = LibrwRegistryFind(reg, id);
    return e ? e->offset : -1;
}

__attribute__((visibility("default"))) const RwPluginRegistry *_rwPluginRegistryInitObject(const RwPluginRegistry *reg, void *object)
{
    return LibrwRegistryInit(reg, object) ? reg : NULL;
}

__attribute__((visibility("default"))) const RwPluginRegistry *_rwPluginRegistryDeInitObject(const RwPluginRegistry *reg, void *object)
{
    LibrwRegistryDestroy(reg, object);
    return reg;
}

__attribute__((visibility("default"))) const RwPluginRegistry *_rwPluginRegistryCopyObject(const RwPluginRegistry *reg, void *dst, const void *src)
{
    LibrwRegistryCopy(reg, dst, src);
    return reg;
}

__attribute__((visibility("default"))) RwInt32 _rwPluginRegistryAddPlgnStrmlwysCB(RwPluginRegistry *reg, RwUInt32 id, RwPluginDataChunkAlwaysCallBack cb)
{
    RwPluginRegEntry *e = LibrwRegistryFind(reg, id);
    if (!e) return -1;
    e->alwaysCB = cb;
    return e->offset;
}

__attribute__((visibility("default"))) RwInt32 _rwPluginRegistryAddPlgnStrmRightsCB(RwPluginRegistry *reg, RwUInt32 id, RwPluginDataChunkRightsCallBack cb)
{
    RwPluginRegEntry *e = LibrwRegistryFind(reg, id);
    if (!e) return -1;
    e->rightsCB = cb;
    return e->offset;
}

__attribute__((visibility("default"))) const RwPluginRegistry *_rwPluginRegistryInvokeRights(const RwPluginRegistry *reg, RwUInt32 id,
                                                      void *object, RwUInt32 extra)
{
    const RwPluginRegEntry *e = LibrwRegistryFind(reg, id);
    return e && e->rightsCB && e->rightsCB(object, e->offset, e->size, extra) ? reg : NULL;
}

RwPluginRegistry *LibrwRwRasterRegistry(void)
{
    static RwPluginRegistry registry = {sizeof(RwRaster), sizeof(RwRaster)};
    return &registry;
}

__attribute__((visibility("default")))
RwInt32 RwRasterRegisterPlugin(RwInt32 size, RwUInt32 pluginID, RwPluginObjectConstructor constructCB,
                               RwPluginObjectDestructor destructCB, RwPluginObjectCopy copyCB)
{
    return _rwPluginRegistryAddPlugin(LibrwRwRasterRegistry(), size, pluginID, constructCB, destructCB, copyCB);
}

__attribute__((visibility("default")))
RwInt32 RpClumpGetPluginOffset(RwUInt32 pluginID)
{
    RwPluginRegEntry *entry = LibrwRegistryFind(LibrwRpClumpRegistry(), pluginID);
    return entry ? entry->offset : -1;
}

__attribute__((visibility("default")))
RwInt32 RpGeometryGetPluginOffset(RwUInt32 pluginID)
{
    RwPluginRegEntry *entry = LibrwRegistryFind(LibrwRpGeometryRegistry(), pluginID);
    return entry ? entry->offset : -1;
}

__attribute__((visibility("default")))
RwInt32 RwTexDictionaryGetPluginOffset(RwUInt32 pluginID)
{
    RwPluginRegEntry *entry = LibrwRegistryFind(LibrwRwTexDictionaryRegistry(), pluginID);
    return entry ? entry->offset : -1;
}

__attribute__((visibility("default")))
RwPluginRegEntry *_rpGeometryGetTKListFirstRegEntry(void)
{
    return LibrwRpGeometryRegistry()->firstRegEntry;
}
