#pragma once
#include "host_objects.h"
#include <rwcore.h>
#include <rpworld.h>

/* Each module binds its services after successful open and clears them after
 * its last destructor. No engine global or native rw:: pointer crosses here. */
#define GRAPH_ABI __attribute__((visibility("default")))
typedef struct LibrwFrameHost {
    const RwPluginRegistry *plugins;
    LibrwObjectStore *store;
    RwFrame *(*allocate)(void);
    void (*release)(RwFrame *);
    RwLinkList *dirty;
} LibrwFrameHost;

typedef struct LibrwGraphHost {
    const RwPluginRegistry *atomics, *clumps;
    LibrwObjectStore *atomicStore, *clumpStore;
    void *(*allocate)(LibrwObjectKind);
    void (*release)(LibrwObjectKind, void *);
    RpAtomicCallBackRender render;
    RpClumpCallBack clumpCallback;
    RpWorld *(*world)(const RpAtomic *);
    void (*destroyAttachments)(RpClump *);
    void (*missingFrame)(void);
    RwInt32 lightExtOffset;
} LibrwGraphHost;

typedef struct LibrwGeometryHost {
    const RwPluginRegistry *plugins;
    LibrwObjectStore *geometryStore, *morphStore;
    void *(*allocate)(RwUInt32);
    void (*release)(void *);
    RwBool (*destroyMesh)(RpMeshHeader *);
    void (*tooManyVertices)(void);
    void (*outOfMemory)(RwUInt32);
    RpBuildMesh *(*createBuildMesh)(RwUInt32);
    RpBuildMesh *(*addTriangle)(RpBuildMesh *, RpMaterial *, RwInt32, RwInt32, RwInt32,
                                RwUInt16, RwUInt16, RwUInt16, RwUInt16);
    RwBool (*destroyBuildMesh)(RpBuildMesh *);
    /* Success consumes the build mesh; failure leaves it owned by the caller. */
    RpMeshHeader *(*optimiseMesh)(RpBuildMesh *, RwUInt32);
    int (*importGeometry)(RwStream *, RpGeometry *);
} LibrwGeometryHost;

GRAPH_ABI void LibrwBindFrames(const LibrwFrameHost *host);
GRAPH_ABI void LibrwBindGraph(const LibrwGraphHost *host);
GRAPH_ABI void LibrwObserveGeometry(int (*callback)(RwStream *, RpGeometry *));
GRAPH_ABI void LibrwBindGeometry(const LibrwGeometryHost *host);
