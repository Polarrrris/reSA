/* Page allocation and write adapters share the reader registry epoch. */
#include "engine_abi.h"
#include "registry.h"
#include "RenderWare/src/plcore/batkreg.h"
#include "RenderWare/src/plcore/babinary.h"
#include "RenderWare/src/plcore/badevice.h"
#include "RenderWare/src/plcore/baerr.h"
#include <limits.h>

static RwInt32 capacity = 64, preallocate = 1;
static void *allocatePage(size_t bytes) { return RwMalloc(bytes, rwMEMHINTDUR_GLOBAL); }
static void releasePage(void *page) { RwFree(page); }

ENGINE_ABI void RwPluginRegistrySetFreeListCreateParams(RwInt32 count, RwInt32 blocks)
{
    capacity = count;
    preallocate = blocks;
}

static void registrationError(void) { RWERRORCORE((E_RW_PLUGININIT)); }

RwBool _rwPluginRegistryOpen(void)
{
    if (!LibrwRegistryOpen(capacity, preallocate, allocatePage, releasePage)) return FALSE;
    LibrwRegistryBindEngine(_rwGetNumEngineInstances, registrationError);
    return TRUE;
}

RwBool _rwPluginRegistryClose(void)
{
    LibrwRegistryClose();
    return TRUE;
}

ENGINE_ABI RwInt32 _rwPluginRegistryGetSize(const RwPluginRegistry *reg, const void *object)
{
    RwInt32 total = 0;
    for (const RwPluginRegEntry *e = reg->firstRegEntry; e; e = e->nextRegEntry) {
        if (!e->getSizeCB) continue;
        RwInt32 bytes = e->getSizeCB(object, e->offset, e->size);
        if (bytes <= 0) continue;
        if (bytes > INT_MAX - (RwInt32)rwCHUNKHEADERSIZE - total) return -1;
        total += rwCHUNKHEADERSIZE + bytes;
    }
    return total;
}

ENGINE_ABI const RwPluginRegistry *_rwPluginRegistryWriteDataChunks(const RwPluginRegistry *reg, RwStream *stream,
                                                         const void *object)
{
    RwInt32 remaining = _rwPluginRegistryGetSize(reg, object);
    if (remaining < 0 || !RwStreamWriteChunkHeader(stream, rwID_EXTENSION, remaining)) return NULL;
    for (const RwPluginRegEntry *e = reg->firstRegEntry; e; e = e->nextRegEntry) {
        if (!e->getSizeCB) continue;
        RwInt32 bytes = e->getSizeCB(object, e->offset, e->size);
        if (bytes <= 0) continue;
        if (!e->writeCB || bytes > remaining - (RwInt32)rwCHUNKHEADERSIZE ||
            !RwStreamWriteChunkHeader(stream, e->pluginID, bytes) ||
            !e->writeCB(stream, bytes, object, e->offset, e->size)) return NULL;
        remaining -= rwCHUNKHEADERSIZE + bytes;
    }
    return remaining ? NULL : reg;
}
