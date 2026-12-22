#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// The host supplies its final plugin-expanded size, not a librw class size.
typedef struct LibrwObjectStore LibrwObjectStore;
typedef enum LibrwObjectKind {
    LIBRW_FRAME, LIBRW_ATOMIC, LIBRW_CLUMP, LIBRW_MATERIAL, LIBRW_GEOMETRY, LIBRW_MORPH,
    LIBRW_RASTER, LIBRW_TEXTURE, LIBRW_TEXDICTIONARY, LIBRW_CAMERA, LIBRW_LIGHT, LIBRW_WORLD,
    LIBRW_IMAGE, LIBRW_KIND_COUNT
} LibrwObjectKind;
typedef void (*LibrwObjectCleanup)(void *, void *);
int PortLibrwObjectsEnabled(void);

#define LIBRW_OBJECT_API __attribute__((visibility("default")))
LIBRW_OBJECT_API LibrwObjectStore *LibrwObjectsOpen(LibrwObjectKind kind, int bytes);
LIBRW_OBJECT_API void *LibrwObjectNew(LibrwObjectStore *store);
// Variable-length geometry and morph arrays. Failure leaves the previous object live.
LIBRW_OBJECT_API void *LibrwObjectResize(LibrwObjectStore *store, void *previous, unsigned int bytes);
LIBRW_OBJECT_API void LibrwObjectFree(LibrwObjectStore *store, void *object);
// Only after all users have stopped. A cleanup callback must release its object.
LIBRW_OBJECT_API void LibrwObjectsClose(LibrwObjectStore *store, LibrwObjectCleanup cleanup);
#undef LIBRW_OBJECT_API

#ifdef __cplusplus
}
#endif
