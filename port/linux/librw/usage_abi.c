#include "usage_abi.h"
#include "registry.h"
#include "sector_abi.h"

#ifdef GTASA_LIBRW_OBJECT_ABI
/* Runtime metadata only: there is no corresponding stream chunk. */
static void *clearFlags(void *object, RwInt32 offset, RwInt32 size)
{
    (void)size;
    *RWPLUGINOFFSET(RwUInt32, object, offset) = 0;
    return object;
}

static void *copyFlags(void *dst, const void *src, RwInt32 offset, RwInt32 size)
{
    (void)size;
    *RWPLUGINOFFSET(RwUInt32, dst, offset) = *RWPLUGINOFFSET(const RwUInt32, src, offset);
    return dst;
}

RwBool LibrwUsageAttach(void)
{
    const RwUInt32 id = rwID_RXWORLDDEVICEMODULE;
    /* The registry returns an existing offset even for an incompatible ID.
     * Reject collisions before installing any part of this triplet. */
    if (RwEngineGetPluginOffset(id) >= 0 || LibrwRegistryFind(LibrwRpGeometryRegistry(), id) ||
        LibrwRegistryFind(LibrwSectorRegistry(), id)) return FALSE;
    return RwEngineRegisterPlugin(0, id, NULL, NULL) >= 0 &&
           RpGeometryRegisterPlugin(sizeof(RwUInt32), id, clearFlags, clearFlags, copyFlags) >= 0 &&
           RpWorldSectorRegisterPlugin(sizeof(RwUInt32), id, clearFlags, clearFlags, copyFlags) >= 0;
}

static RwUInt32 *flagsAt(const RwPluginRegistry *registry, const void *object)
{
    const RwPluginRegEntry *e = LibrwRegistryFind(registry, rwID_RXWORLDDEVICEMODULE);
    return object && e && e->constructCB == clearFlags ? RWPLUGINOFFSET(RwUInt32, object, e->offset) : NULL;
}

LIBRW_USAGE_ABI void RpD3D9GeometrySetUsageFlags(RpGeometry *geometry, RpD3D9GeometryUsageFlag flags)
{
    RwUInt32 *slot = flagsAt(LibrwRpGeometryRegistry(), geometry);
    if (slot) *slot = flags;
}

LIBRW_USAGE_ABI RpD3D9GeometryUsageFlag RpD3D9GeometryGetUsageFlags(const RpGeometry *geometry)
{
    const RwUInt32 *slot = flagsAt(LibrwRpGeometryRegistry(), geometry);
    return (RpD3D9GeometryUsageFlag)(slot ? *slot : 0);
}

LIBRW_USAGE_ABI void RpD3D9WorldSectorSetUsageFlags(RpWorldSector *sector, RpD3D9WorldSectorUsageFlag flags)
{
    RwUInt32 *slot = flagsAt(LibrwSectorRegistry(), sector);
    if (slot) *slot = flags;
}

LIBRW_USAGE_ABI RpD3D9WorldSectorUsageFlag RpD3D9WorldSectorGetUsageFlags(const RpWorldSector *sector)
{
    const RwUInt32 *slot = flagsAt(LibrwSectorRegistry(), sector);
    return (RpD3D9WorldSectorUsageFlag)(slot ? *slot : 0);
}
#endif
