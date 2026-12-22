#pragma once
#include <rpworld.h>
#include "OSWrapper/arch64define.h"

/* Shared in-memory mesh records and pipeline callbacks, not stream layouts. */
typedef struct RxOpenGLResEntryHeader RxOpenGLResEntryHeader;

struct RxOpenGLResEntryHeader
{
    RwUInt16 serialNumber;
    RwUInt16 numMeshes;
#ifdef GTASA_LIBRW_MESH_ENTRY
    // The two 16-bit fields alone leave the following mesh pointers misaligned on LP64.
} __attribute__((aligned(__alignof__(RwResEntry))));
#else
};
#endif

typedef struct RxOpenGLMeshInstanceData RxOpenGLMeshInstanceData;

struct RxOpenGLMeshInstanceData
{
    RwUInt32 primType;
    RwUInt32 vertexDesc;
    RwUInt32 vertexStride;
    RwUInt32 numVertices;
    RwUInt32 vertexDataSize;
    u_native emuArrayRef;
    RwUInt32 minVertexIdx;
    u_native vertexBufferRef;
    u_native indexBufferRef;
    RwUInt32 indexOffset;
    RwUInt32 numIndices;
    RwUInt16 *indexData;
    RpMaterial *material;
    RwBool vertexAlpha;
#ifdef __cplusplus
    void DrawStored();
#endif
};

#ifdef GTASA_LIBRW_MESH_ENTRY
#ifdef __cplusplus
static_assert((sizeof(RwResEntry) + sizeof(RxOpenGLResEntryHeader)) % __alignof__(RxOpenGLMeshInstanceData) == 0,
              "Mesh array must be aligned after the in-memory resource header");
#else
_Static_assert((sizeof(RwResEntry) + sizeof(RxOpenGLResEntryHeader)) % __alignof__(RxOpenGLMeshInstanceData) == 0,
              "Mesh array must be aligned after the in-memory resource header");
#endif
#endif

typedef RwBool (*RxOpenGLAllInOneInstanceCallBack)(void *, RxOpenGLMeshInstanceData *, const RwBool, const RwBool);

typedef RwBool (*RxOpenGLAllInOneReinstanceCallBack)(void *, RwResEntry *, const RpMeshHeader *, const RwBool,
                                                     RxOpenGLAllInOneInstanceCallBack);

typedef void (*RxOpenGLAllInOneLightingCallBack)(void *);

typedef void (*RxOpenGLAllInOneRenderCallBack)(RwResEntry *, void *, const RwUInt8, const RwUInt32);

typedef struct _rxOpenGLAllInOnePrivateData _rxOpenGLAllInOnePrivateData;

struct _rxOpenGLAllInOnePrivateData
{
    RwBool instanceDLandVA;
    RxOpenGLAllInOneInstanceCallBack instanceCB;
    RxOpenGLAllInOneReinstanceCallBack reinstanceCB;
    RxOpenGLAllInOneLightingCallBack lightingCB;
    RxOpenGLAllInOneRenderCallBack renderCB;
};
