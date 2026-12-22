#pragma once
#ifndef GTASA_LIBRW_MESH_ENTRY
#error "Reader mesh entries require the aligned resource header"
#endif
#include "../renderer/mesh_layout.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The renderer supplies the primitive table and a destruction trampoline.
 * Only the trampoline knows how to delete a stored GPU array. */
__attribute__((visibility("default")))
RwResEntry *LibrwMeshAtomic(RpAtomic *, const _rxOpenGLAllInOnePrivateData *, const RwUInt32 *, RwResEntryDestroyNotify);
__attribute__((visibility("default")))
RwResEntry *LibrwMeshSector(RpWorldSector *, const _rxOpenGLAllInOnePrivateData *, const RwUInt32 *, RwResEntryDestroyNotify);
__attribute__((visibility("default")))
RwBool LibrwMeshReinstance(void *, RwResEntry *, const RpMeshHeader *, RwBool, RxOpenGLAllInOneInstanceCallBack);
__attribute__((visibility("default")))
void LibrwMeshDestroy(RwResEntry *, void (*deleteArray)(u_native));

#ifdef __cplusplus
}
#endif
