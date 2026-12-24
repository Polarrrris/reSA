// Producer side of the 3D draws. One plain record holds what a draw takes besides its vertices;
// each draw sends a snapshot, so nothing here has to be flushed, marked or restored in order.
#pragma once
#include "vkmesh.h"
#include <rwcore.h>
#include <stddef.h>
#include <stdint.h>

struct RwvkTexture;

struct PortLight {
    bool on;
    float direction[3], color[3]; // Towards the light, in world space.
};
enum { PORT_LIGHTS = 8 }; // D3D9's device lights. A mesh takes the first seven that are on.

struct PortDrawState {
    RwvkMeshBlock block;
    PortLight lights[PORT_LIGHTS];
    bool textured, alphaTest, fog, lighting;
    bool materialColor, textureMatrix, specular;
    uint32_t vertexColor; // What the vertices' colour stands for when lit: RWVK_MESH_COLOR_* or 0.
    uint32_t stage;       // Texture stage 1: RWVK_MESH_ENV_* or 0.
};
extern PortDrawState portDraw;

// Vertices and 16-bit indices of one mesh. The stored form lives on the GPU; the dynamic one stays here
// and is copied into every draw, for meshes that keep changing.
struct PortGeometry {
    void *gpu;
    void *vertices;          // Owned, from malloc. NULL once stored.
    const uint16_t *indices; // Borrowed from the mesh, which outlives this.
    uint32_t vertexCount, indexCount;
    RwvkMeshLayout layout;
};
PortGeometry *PortCreateGeometry(void *vertices, uint32_t vertexCount, const uint16_t *indices, uint32_t indexCount,
                                 const RwvkMeshLayout &layout, bool dynamic);
void PortDeleteGeometry(PortGeometry *);
void PortDrawGeometry(const PortGeometry *, uint32_t primitive);
void PortDrawVertices(uint32_t primitive, const void *vertices, uint32_t vertexCount, const uint16_t *indices,
                      uint32_t indexCount, const RwvkMeshLayout &layout);
void PortSetInput(RwvkMeshLayout &, RwvkMeshInput, VkFormat, size_t offset);

// Three rows of a 3x4 matrix per bone.
void PortSetBones(const float (*rows)[4], uint32_t bones);
// The variant a draw of these vertices would use now.
uint32_t PortMeshFlags(const RwvkMeshLayout &);
extern bool portConsoleLight; // The PlayStation 2's light on prelit meshes.
extern bool portConsoleColors; // Material colours are the GS's, 128 the whole one, and nothing lights them.
// Builds the usual variants before the first scene.
void PortPrepareMeshes();

void PortSetView(const float projection[16], const float view[16]);
// The 3x4 part of an RwMatrix (its flags and pads are ignored). NULL: the world's own space.
void PortSetWorld(const RwMatrix *);

// Texture stage 1: coordinates from the rows u, v and w (the divisor), joined as RwvkMeshStage says.
void PortSetStage(RwvkTexture *, uint32_t source, const float u[4], const float v[4], const float w[4], RwvkMeshStage op,
                  float weight, float diffuseWeight, float blend);
inline void PortResetStage() { portDraw.stage = 0; }
// D3D9's TFACTOR times an unlit mesh. NULL: none.
void PortSetMaterialColor(const RwRGBA *);
// The affine part of a texture transform. NULL: none.
void PortSetTextureMatrix(const RwMatrix *);
