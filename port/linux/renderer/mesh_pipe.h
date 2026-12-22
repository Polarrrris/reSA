// What draws an atomic: librw's pipeline (rw::ObjPipeline) with this renderer's callbacks after it. The skin, the
// material effects and the game's own pipelines each replace some of them.
#pragma once
#include "draw_state.h"
#include <rwcore.h>
#include <rpworld.h>

// One mesh of an instanced atomic. Its indices count from its first vertex.
struct PortMesh {
    RpMaterial *material;
    PortGeometry *geometry;
    RwUInt16 *indexData;
    RwUInt32 primType, minVertexIdx, numVertices, numIndices;
    RwBool vertexAlpha;
};

// All of them, on the geometry or, with morph targets, the atomic.
struct PortMeshes {
    explicit PortMeshes(RwResEntry *entry) : own(reinterpret_cast<Record *>(entry)) {}
    PortMesh *begin() const { return reinterpret_cast<PortMesh *>(own + 1); }
    PortMesh *end() const { return begin() + own->numMeshes; }
    unsigned size() const { return own->numMeshes; }
    struct alignas(PortMesh) Record {
        RwResEntry entry;
        RwUInt16 serialNumber, numMeshes; // The mesh header's they were built from.
    };
private:
    Record *own;
};

struct PortMeshPipe {
    RxPipeline pipe; // First: the game and librw know only this.
    RwBool (*instance)(const RpAtomic *, PortMesh *, RwBool again);
    RwBool (*pose)(const RpAtomic *); // Before every draw, or NULL.
    void (*render)(RwResEntry *, void *atomic, RwUInt8 type, RwUInt32 flags);
};
PortMeshPipe PortMakeMeshPipe(RwUInt32 pluginId, RwUInt32 pluginData);
RxPipeline *PortDefaultPipe();
RxPipeline *PortSkinPipe();
RxPipeline *PortMatFXPipe();

// What texture stage 1 reads as its own coordinates.
enum PortSecondCoordinates { PORT_NO_SECOND, PORT_SECOND_SET, PORT_SECOND_OR_FIRST_SET };
// Builds the mesh's vertices from the geometry if it's new or was locked. Extra bytes per vertex are
// for the caller's fill, which may add their inputs to the layout.
typedef void (*PortFillVertices)(const RpAtomic *, const PortMesh *, unsigned char *first, RwvkMeshLayout &);
RwBool PortInstanceAtomic(const RpAtomic *, PortMesh *, RwBool again, PortSecondCoordinates,
                          unsigned extra = 0, PortFillVertices fill = NULL);
void PortDrawMesh(const PortMesh *);
void PortReleaseMeshes(); // Of what is still alive when the engine stops.

// The default render callback for one mesh, by the rules of D3D9pipe.c (fixed: its default callback)
// or of PC's custom pipelines.
void PortRenderMesh(const PortMesh *, RwUInt32 flags, bool fixed);

// mesh_lights.cpp: the lights for one atomic, and D3D9's material from RenderWare's.
void PortLightAtomic(const RpAtomic *);
void PortSetSurface(const RpMaterial *, RwUInt32 flags);
