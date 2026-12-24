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

void PortPipeDrawConsolePass(RwResEntry *entry, RwInt32 index, RwTexture *texture, RwInt32 grey, const RwReal *u,
                             const RwReal *v, RwReal scaleU, RwReal scaleV, const RwV3d *light)
{
    RwRaster *raster = texture ? RwTextureGetRaster(texture) : NULL;
    RwvkTexture *map = raster ? LibrwRasterData(raster)->tex : NULL;
    if (!map || grey <= 0) return;
    static const RwRenderState states[] = {rwRENDERSTATEVERTEXALPHAENABLE, rwRENDERSTATESRCBLEND, rwRENDERSTATEDESTBLEND,
                                           rwRENDERSTATEZWRITEENABLE, rwRENDERSTATEALPHATESTFUNCTION};
    static const RwUInt32 values[] = {TRUE, rwBLENDONE, rwBLENDONE, FALSE, rwALPHATESTFUNCTIONALWAYS};
    enum { COUNT = sizeof(states) / sizeof(*states) };
    void *before[COUNT];
    for (int i = 0; i < COUNT; ++i) {
        PortGetRenderState(states[i], &before[i]);
        PortSetState(states[i], values[i]);
    }
    const PortDrawState was = portDraw;
    PortBindTexture(NULL);
    const RwReal w[4] = {scaleU, scaleV, 0, 0};
    PortSetStage(map, RWVK_MESH_ENV, u, v, w, RWVK_STAGE_CONSOLE_PASS, grey / 128.0f, light ? 1.0f : 0.0f, 0);
    if (light) {
        portDraw.block.specularDirection[0] = light->x;
        portDraw.block.specularDirection[1] = light->y;
        portDraw.block.specularDirection[2] = light->z;
    }
    portDraw.lighting = portDraw.specular = portDraw.textureMatrix = portDraw.materialColor = false;
    PortDrawMesh(&Mesh(entry, index));
    portDraw = was;
    portDraw.textured = false; // Still none bound.
    for (int i = 0; i < COUNT; ++i) PortSetRenderState(states[i], before[i]);
}
