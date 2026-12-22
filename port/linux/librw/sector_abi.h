#pragma once
#include <rwcore.h>
#include <rpworld.h>

#define LIBRW_SECTOR_ABI __attribute__((visibility("default")))
#ifdef __cplusplus
extern "C" {
#endif

/* One reader-owned table, also exported under the SDK name for PC callers.
 * Stream registration and object allocation must address this same table. */
LIBRW_SECTOR_ABI extern RwPluginRegistry sectorTKList;
LIBRW_SECTOR_ABI RwPluginRegistry *LibrwSectorRegistry(void);
LIBRW_SECTOR_ABI void *_rpSectorOpen(void *instance, RwInt32 offset, RwInt32 size);
LIBRW_SECTOR_ABI void *_rpSectorClose(void *instance, RwInt32 offset, RwInt32 size);

#ifdef __cplusplus
}
#endif
