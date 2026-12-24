// The game's own pipelines (custompipes.h): the mesh pipeline with their render callback, D3D9's
// texture stage 1 and the car's specular light.
#include "glue/custompipes.h"
#include "mesh_pipe.h"
#include "render_state.h"
#include "raster_state.h"

static RwBool InstanceSecond(const RpAtomic *atomic, PortMesh *mesh, RwBool again)
{
    return PortInstanceAtomic(atomic, mesh, again, PORT_SECOND_SET);
}

RxPipeline *PortPipeCreateAtomicPipe(RwUInt32 pluginId, PortPipeRenderCallBack render, RwBool texCoords1)
{
    PortMeshPipe *made = static_cast<PortMeshPipe *>(RwMalloc(sizeof(PortMeshPipe), rwMEMHINTDUR_GLOBAL));
    if (!made) return NULL;
    *made = PortMakeMeshPipe(pluginId, pluginId);
    if (texCoords1) made->instance = InstanceSecond;
    made->render = render;
    return &made->pipe;
}
extern "C" void _rxPipelineDestroy(RxPipeline *pipe) { RwFree(pipe); }

static PortMesh &Mesh(RwResEntry *entry, RwInt32 mesh) { return PortMeshes(entry).begin()[mesh]; }
RwInt32 PortPipeGetNumMeshes(RwResEntry *entry) { return PortMeshes(entry).size(); }
RpMaterial *PortPipeGetMeshMaterial(RwResEntry *entry, RwInt32 mesh) { return Mesh(entry, mesh).material; }
RwBool PortPipeGetMeshVertexAlpha(RwResEntry *entry, RwInt32 mesh) { return Mesh(entry, mesh).vertexAlpha; }
RwBool PortPipeLightingEnabled() { return portDraw.lighting; }
void PortPipeDrawMesh(RwResEntry *entry, RwInt32 mesh, RwUInt32 flags) { PortRenderMesh(&Mesh(entry, mesh), flags, false); }

void PortPipeSetEnvMap(RwTexture *texture, RwBool fromTexCoords1, const RwReal *u, const RwReal *v, const RwReal *w,
                       RwReal coefficient, RwReal diffuseWeight, RwReal blend)
{
    RwRaster *raster = texture ? RwTextureGetRaster(texture) : NULL;
    RwvkTexture *map = raster ? LibrwRasterData(raster)->tex : NULL;
    if (!map) return PortResetStage();
    PortSetStage(map, fromTexCoords1 ? RWVK_MESH_ENV_TEXCOORD : RWVK_MESH_ENV_NORMAL, u, v, w, RWVK_STAGE_ENV,
                 coefficient, diffuseWeight, blend);
}
void PortPipeResetEnvMap() { PortResetStage(); }

void PortPipeSetSpecular(const RwV3d *direction, const RwRGBAReal *color, RwReal material, RwReal power, RwReal ambient,
                         RwReal diffuse)
{
    RwvkMeshBlock &b = portDraw.block;
    b.specularDirection[0] = -direction->x;
    b.specularDirection[1] = -direction->y;
    b.specularDirection[2] = -direction->z;
    b.specularAmbient = ambient;
    b.specularColor[0] = color->red * material;
    b.specularColor[1] = color->green * material;
    b.specularColor[2] = color->blue * material;
    b.specularDiffuse = diffuse;
    b.specularPower = power;
    portDraw.specular = true;
}
void PortPipeResetSpecular() { portDraw.specular = false; }
