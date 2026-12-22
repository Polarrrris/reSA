#include "sector_abi.h"

#ifdef GTASA_LIBRW_OBJECT_ABI
/* Sector API semantics follow RenderWare/world/basector.c. Registry storage
 * lives in this DSO; the shared reader registry owns its plugin entries. */
static RwModuleInfo sectorModule;

/* Keep the PC payload size and the SDK registry identity, not an rw:: sector. */
LIBRW_SECTOR_ABI RwPluginRegistry sectorTKList = {sizeof(RpWorldSector), sizeof(RpWorldSector), 0, 0, NULL, NULL};

LIBRW_SECTOR_ABI void *_rpSectorOpen(void *instance, RwInt32 offset __RWUNUSED__, RwInt32 size __RWUNUSED__)
{
    (void)offset;
    (void)size;
    sectorModule.numInstances++;

    return instance;
}

LIBRW_SECTOR_ABI void *_rpSectorClose(void *instance, RwInt32 offset __RWUNUSED__, RwInt32 size __RWUNUSED__)
{
    (void)offset;
    (void)size;
    sectorModule.numInstances--;

    return instance;
}

LIBRW_SECTOR_ABI RpWorldSector *RpWorldSectorRender(RpWorldSector *worldSector)
{
    return ((RpWorld *)RWSRCGLOBAL(curWorld))->renderCallBack(worldSector);
}

LIBRW_SECTOR_ABI RpMeshHeader *_rpMeshHeaderForAllMeshes(RpMeshHeader *meshHeader, RpMeshCallBack fpCallBack, void *pData)
{
    RwInt32 numMeshes;
    RpMesh *mesh;

    numMeshes = meshHeader->numMeshes;
    mesh = (RpMesh *)((RwUInt8 *)(meshHeader + 1) + meshHeader->firstMeshOffset);
    while (numMeshes--)
    {
        if (!fpCallBack(mesh, meshHeader, pData))
            break;
        mesh++;
    }

    return meshHeader;
}

LIBRW_SECTOR_ABI const RpWorldSector *RpWorldSectorForAllMeshes(const RpWorldSector *sector, RpMeshCallBack fpCallBack, void *pData)
{
    if (sector->mesh)
    {
        if (_rpMeshHeaderForAllMeshes(sector->mesh, fpCallBack, pData))
        {
            return sector;
        }
    }

    return NULL;
}

LIBRW_SECTOR_ABI RwInt32 RpWorldSectorRegisterPlugin(RwInt32 size, RwUInt32 pluginID, RwPluginObjectConstructor constructCB,
                                    RwPluginObjectDestructor destructCB, RwPluginObjectCopy copyCB)
{
    return _rwPluginRegistryAddPlugin(&sectorTKList, size, pluginID, constructCB, destructCB, copyCB);
}

LIBRW_SECTOR_ABI RwInt32 RpWorldSectorRegisterPluginStream(RwUInt32 pluginID, RwPluginDataChunkReadCallBack readCB,
                                          RwPluginDataChunkWriteCallBack writeCB, RwPluginDataChunkGetSizeCallBack getSizeCB)
{
    return _rwPluginRegistryAddPluginStream(&sectorTKList, pluginID, readCB, writeCB, getSizeCB);
}

LIBRW_SECTOR_ABI RwInt32 RpWorldSectorSetStreamAlwaysCallBack(RwUInt32 pluginID, RwPluginDataChunkAlwaysCallBack alwaysCB)
{
    return _rwPluginRegistryAddPlgnStrmlwysCB(&sectorTKList, pluginID, alwaysCB);
}

LIBRW_SECTOR_ABI RwInt32 RpWorldSectorSetStreamRightsCallBack(RwUInt32 pluginID, RwPluginDataChunkRightsCallBack rightsCB)
{
    return _rwPluginRegistryAddPlgnStrmRightsCB(&sectorTKList, pluginID, rightsCB);
}

LIBRW_SECTOR_ABI RwInt32 RpWorldSectorGetPluginOffset(RwUInt32 pluginID)
{
    return _rwPluginRegistryGetPluginOffset(&sectorTKList, pluginID);
}

LIBRW_SECTOR_ABI RwBool RpWorldSectorValidatePlugins(const RpWorldSector *sector __RWUNUSED__)
{
    (void)sector;
    return TRUE;
}

LIBRW_SECTOR_ABI RwPluginRegistry *LibrwSectorRegistry(void)
{
    return &sectorTKList;
}
#endif
