#pragma once
#include <rwcore.h>
#ifdef __cplusplus
extern "C" {
#endif

/* This table describes PC payloads only. Its offsets must never address an
 * upstream rw:: object. The CPU reader owns the pages until engine term. */
#define LIBRW_TABLE __attribute__((visibility("default")))
LIBRW_TABLE RwBool LibrwRegistryOpen(RwInt32 capacity, RwInt32 preallocate,
                                     void *(*allocate)(size_t), void (*release)(void *));
LIBRW_TABLE void LibrwRegistryClose(void);
LIBRW_TABLE RwPluginRegEntry *LibrwRegistryFind(const RwPluginRegistry *reg, RwUInt32 id);
LIBRW_TABLE RwInt32 LibrwRegistryAdd(RwPluginRegistry *reg, RwInt32 bytes, RwUInt32 id,
                                    RwPluginObjectConstructor ctor, RwPluginObjectDestructor dtor,
                                    RwPluginObjectCopy copy);
LIBRW_TABLE RwBool LibrwRegistryInit(const RwPluginRegistry *reg, void *object);
LIBRW_TABLE void LibrwRegistryDestroy(const RwPluginRegistry *reg, void *object);
LIBRW_TABLE void LibrwRegistryCopy(const RwPluginRegistry *reg, void *dst, const void *src);
LIBRW_TABLE RwBool LibrwRegistryReadMemory(const RwPluginRegistry *, RwStream *, RwUInt32, void *);
LIBRW_TABLE RwBool LibrwRegistrySkipMemory(RwStream *, RwUInt32);
/* The reader owns these registries even before the object modules open. */
LIBRW_TABLE void LibrwRegistryBindEngine(RwUInt32 (*instances)(void), void (*error)(void));
LIBRW_TABLE RwPluginRegistry *LibrwRwFrameRegistry(void);
LIBRW_TABLE RwPluginRegistry *LibrwRwTextureRegistry(void);
LIBRW_TABLE RwPluginRegistry *LibrwRwTexDictionaryRegistry(void);
LIBRW_TABLE RwPluginRegistry *LibrwRpGeometryRegistry(void);
LIBRW_TABLE RwPluginRegistry *LibrwRpAtomicRegistry(void);
LIBRW_TABLE RwPluginRegistry *LibrwRpClumpRegistry(void);
LIBRW_TABLE RwPluginRegistry *LibrwMaterialRegistry(void);
LIBRW_TABLE RwPluginRegistry *LibrwRwRasterRegistry(void);
LIBRW_TABLE RwPluginRegistry *LibrwLightRegistry(void);
LIBRW_TABLE RwPluginRegistry *LibrwCameraRegistry(void);
LIBRW_TABLE RwPluginRegEntry *LibrwFirstEntry(const RwPluginRegistry *reg);
LIBRW_TABLE RwPluginRegEntry *LibrwNextEntry(const RwPluginRegEntry *entry);
#ifdef __cplusplus
}
#endif
#undef LIBRW_TABLE
