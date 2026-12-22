// RenderWare's all-in-one nodes for atomics and world sectors, and the parts skin, matfx and the
// game's own pipelines replace. The node private data is mesh_layout.h's, shared with the reader.
#pragma once
#include "draw_state.h"
#include "mesh_layout.h"
#include <rwcore.h>
#include <rpworld.h>

typedef RxOpenGLMeshInstanceData PortMesh;
typedef _rxOpenGLAllInOnePrivateData PortMeshNode;

RxNodeDefinition *PortAtomicNode();
RxNodeDefinition *PortSectorNode();
inline PortMeshNode *PortNodeData(RxPipelineNode *node) { return static_cast<PortMeshNode *>(node->privateData); }

// The meshes of an instanced atomic or sector.
struct PortMeshes {
    explicit PortMeshes(RwResEntry *entry)
        : header(reinterpret_cast<RxOpenGLResEntryHeader *>(entry + 1)), first(reinterpret_cast<PortMesh *>(header + 1)) {}
    PortMesh *begin() const { return first; }
    PortMesh *end() const { return first + header->numMeshes; }
    unsigned size() const { return header->numMeshes; }
private:
    RxOpenGLResEntryHeader *header;
    PortMesh *first;
};

// What texture stage 1 reads as its own coordinates.
enum PortSecondCoordinates { PORT_NO_SECOND, PORT_SECOND_SET, PORT_SECOND_OR_FIRST_SET };
// Builds the mesh's vertices from the geometry if it's new or was locked. Extra bytes per vertex are
// for the caller's fill, which may add their inputs to the layout.
typedef void (*PortFillVertices)(const RpAtomic *, const PortMesh *, unsigned char *first, RwvkMeshLayout &);
RwBool PortInstanceAtomic(const RpAtomic *, PortMesh *, RwBool again, PortSecondCoordinates,
                          unsigned extra = 0, PortFillVertices fill = NULL);
void PortDrawMesh(const PortMesh *);

// The default render callback for one mesh, by the rules of D3D9pipe.c (fixed: its default callback)
// or of PC's custom pipelines.
void PortRenderMesh(const PortMesh *, RwUInt32 flags, bool fixed);

// mesh_lights.cpp: the lights for one object, and D3D9's material from RenderWare's.
void PortLightAtomic(void *atomic);
void PortLightSector(void *sector);
void PortSetSurface(const RpMaterial *, RwUInt32 flags);
