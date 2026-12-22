// The material effects by D3D9's rules (effectPipesD3D9.c): environment map, bump map, dual pass and UV animation.
// A map goes into texture stage 1 of the mesh's own draw where D3D9's stages could, else in a blended draw after it.
#include "mesh_pipe.h"
#include "matfx_backend.h"
#include "render_state.h"
#include "RWMBR/SDK/driver/mbr/baintogl.h"
#include "RWMBR/SDK/rq/RQTexture.h"
extern "C" {
#include "RenderWare/plugin/matfx/effectPipes.h"
}
#include <math.h>
#include <vector>

namespace {
const float NO_DIVISOR[4] = {0, 0, 0, 1};

struct Pass {
    const PortMesh *mesh;
    void *object;
    bool atomic; // World sectors have neither second coordinates nor a geometry to perturb.
    RwUInt32 flags;
    bool Textured() const { return (flags & (rpGEOMETRYTEXTURED | rpGEOMETRYTEXTURED2)) != 0; }
};

const rpMatFXMaterialData *Effects(const RpMaterial *material) { return *MATFXMATERIALGETDATA(material); }
bool HasRaster(const RwTexture *texture) { return texture && RwTextureGetRaster(texture); }
RwUInt32 Shininess(const MatFXEnvMapData &env) { return RwUInt8(RwFastRealToUInt32(env.coef * 255.0f)); }
const RwMatrix *Moving(const RwMatrix *m) { return m && !rwMatrixTestFlags(m, rwMATRIXINTERNALIDENTITY) ? m : NULL; }

RQTexture *DeviceTexture(const RwTexture *texture)
{
    RwRaster *raster = texture ? RwTextureGetRaster(texture) : NULL;
    return raster ? RASTEREXTFROMRASTER(raster)->tex : NULL;
}

void DrawPlain(const Pass &pass, RwTexture *texture)
{
    PortBindTexture(pass.Textured() ? texture : NULL);
    PortDrawMesh(pass.mesh);
}

// A second pass over the mesh. Puts back what it changes.
class Overlay {
    RwBool vertexAlpha, depthWrite, fog;
    RwBlendFunction source, destination;
    RwUInt32 fogColor;
public:
    Overlay(RwBlendFunction src, RwBlendFunction dst, const RwUInt32 *overlayFog)
    {
        PortGetRenderState(rwRENDERSTATEVERTEXALPHAENABLE, &vertexAlpha);
        PortGetRenderState(rwRENDERSTATESRCBLEND, &source);
        PortGetRenderState(rwRENDERSTATEDESTBLEND, &destination);
        PortGetRenderState(rwRENDERSTATEZWRITEENABLE, &depthWrite);
        PortGetRenderState(rwRENDERSTATEFOGENABLE, &fog);
        PortGetRenderState(rwRENDERSTATEFOGCOLOR, &fogColor);
        PortSetState(rwRENDERSTATEVERTEXALPHAENABLE, TRUE);
        PortSetState(rwRENDERSTATESRCBLEND, src);
        PortSetState(rwRENDERSTATEDESTBLEND, dst);
        PortSetState(rwRENDERSTATEZWRITEENABLE, FALSE);
        if (fog && overlayFog) PortSetState(rwRENDERSTATEFOGCOLOR, *overlayFog);
    }
    ~Overlay()
    {
        PortSetState(rwRENDERSTATEFOGCOLOR, fogColor);
        PortSetState(rwRENDERSTATEZWRITEENABLE, depthWrite);
        PortSetState(rwRENDERSTATEVERTEXALPHAENABLE, vertexAlpha);
        PortSetState(rwRENDERSTATESRCBLEND, source);
        PortSetState(rwRENDERSTATEDESTBLEND, destination);
    }
    Overlay(const Overlay &) = delete;
    Overlay &operator=(const Overlay &) = delete;
};

// ApplyEnvMapTextureMatrix: the map at the camera-space normal, through the inverse of its frame's LTM times the
// camera's with `right` negated, then halved and offset into the texture.
bool SetEnvironment(const MatFXEnvMapData &env, RwvkMeshStage op, float weight)
{
    static const RwMatrix half = {{0.5f, 0, 0}, 0, {0, -0.5f, 0}, 0, {0, 0, 1}, 0, {0.5f, 0.5f, 0}, 0};
    RQTexture *texture = DeviceTexture(env.texture);
    if (!texture) return false;
    RwMatrix placed;
    const RwMatrix *m = &half;
    if (env.frame) {
        RwMatrix inverse, turned;
        RwMatrixInvert(&inverse, RwFrameGetLTM(env.frame));
        RwMatrixMultiply(&turned, &inverse, RwFrameGetLTM(RwCameraGetFrame(RwCameraGetCurrentCamera())));
        RwV3dNegate(&turned.right, &turned.right);
        turned.flags = 0;
        turned.pos.x = turned.pos.y = turned.pos.z = 0;
        RwMatrixMultiply(&placed, &turned, &half);
        m = &placed;
    }
    const float u[4] = {m->right.x, m->up.x, m->at.x, m->pos.x}, v[4] = {m->right.y, m->up.y, m->at.y, m->pos.y};
    PortSetStage(texture, RWVK_MESH_ENV_NORMAL, u, v, NO_DIVISOR, op, weight, 0, 0);
    return true;
}

// A texture at the second coordinates, through a UV animation's matrix.
bool SetSecond(const RwTexture *texture, const RwMatrix *m, RwvkMeshStage op, float diffuseWeight)
{
    RQTexture *second = DeviceTexture(texture);
    if (!second) return false;
    m = Moving(m);
    const float u[4] = {m ? m->right.x : 1, m ? m->up.x : 0, m ? m->pos.x : 0, 0};
    const float v[4] = {m ? m->right.y : 0, m ? m->up.y : 1, m ? m->pos.y : 0, 0};
    PortSetStage(second, RWVK_MESH_ENV_TEXCOORD, u, v, NO_DIVISOR, op, 0, diffuseWeight, 0);
    return true;
}

// The map times the shininess over what's drawn, by its own alpha: unlit, without a base texture or depth writes.
void DrawEnvironmentOver(const Pass &pass, const MatFXEnvMapData &env, RwUInt32 shininess)
{
    if (!SetEnvironment(env, RWVK_STAGE_ENV_PASS, shininess / 255.0f)) return;
    const RwUInt32 black = 0;
    {
        Overlay overlay(rwBLENDSRCALPHA, rwBLENDONE, &black);
        PortBindTexture(NULL);
        PortDrawMesh(pass.mesh);
    }
    PortResetStage();
}

void DrawEnvironment(const Pass &pass, RwTexture *base, const MatFXEnvMapData &env)
{
    const RwUInt32 shininess = Shininess(env);
    if (!HasRaster(env.texture) || !shininess) return DrawPlain(pass, base);
    // One pass if the frame buffer's alpha is to be used or the mesh is opaque. A map with alpha is weighted by it.
    const bool opaque = !pass.mesh->vertexAlpha && RpMaterialGetColor(pass.mesh->material)->alpha == 255 &&
                        !(pass.Textured() && PortTextureHasAlpha(base));
    if (env.useFrameBufferAlpha || opaque) {
        const bool alpha = PortTextureHasAlpha(env.texture);
        if (SetEnvironment(env, alpha ? RWVK_STAGE_ENV_ALPHA : RWVK_STAGE_ENV, alpha ? env.coef : shininess / 255.0f)) {
            DrawPlain(pass, base);
            return PortResetStage();
        }
    }
    DrawPlain(pass, base);
    DrawEnvironmentOver(pass, env, shininess);
}

// CalculatePerturbedUVs' light in object space: the direction of the first light on the bump map's frame (the camera's
// without one) if it's directional or a spot, else the frame's position. The original takes both as points.
RwV3d BumpLight(const MatFXBumpMapData &bump, const RwMatrix *world)
{
    RwFrame *frame = bump.frame ? bump.frame : RwCameraGetFrame(RwCameraGetCurrentCamera());
    RwMatrix toObject;
    RwMatrixInvert(&toObject, world);
    const RpLight *light = NULL;
    const RwLLLink *end = rwLinkListGetTerminator(&frame->objectList);
    for (const RwLLLink *at = rwLinkListGetFirstLLLink(&frame->objectList); at != end && !light; at = rwLLLinkGetNext(at)) {
        const RwObject *object = reinterpret_cast<const RwObject *>(rwLLLinkGetData(at, RwObjectHasFrame, lFrame));
        if (RwObjectGetType(object) == rpLIGHT) light = reinterpret_cast<const RpLight *>(object);
    }
    RwV3d out;
    if (light && (RpLightGetType(light) == rpLIGHTDIRECTIONAL || RpLightGetType(light) == rpLIGHTSPOT ||
                  RpLightGetType(light) == rpLIGHTSPOTSOFT)) {
        RwV3d direction;
        RwV3dNegate(&direction, RwMatrixGetAt(RwFrameGetLTM(frame)));
        RwV3dTransformVector(&out, &direction, &toObject);
    } else
        RwV3dTransformPoint(&out, RwMatrixGetPos(RwFrameGetLTM(frame)), &toObject);
    return out;
}

struct BumpVertex {
    RwV3d position, normal;
    RwRGBA color;
    RwTexCoords first, second;
};

void Normalize(RwV3d &v)
{
    const RwReal square = RwV3dDotProduct(&v, &v);
    if (square > 0) RwV3dScale(&v, &v, 1.0f / sqrtf(square));
}

// The other two corners of the triangle at index i, in the winding of its first corner.
bool Corners(const PortMesh &mesh, RwUInt32 i, RwUInt32 &a, RwUInt32 &b)
{
    RwUInt32 first, second;
    if (mesh.primType == rwPRIMTYPETRISTRIP) {
        const bool odd = i % 2;
        first = i < 2 ? (odd ? i + 2 : i + 1) : (odd ? i - 1 : i - 2);
        second = i < 2 ? (odd ? i + 1 : i + 2) : (odd ? i - 2 : i - 1);
    } else {
        const RwUInt32 base = i / 3 * 3;
        first = base + (i + 1) % 3;
        second = base + (i + 2) % 3;
        if (base + 2 >= mesh.numIndices) return false;
    }
    if (first >= mesh.numIndices || second >= mesh.numIndices) return false;
    a = mesh.indexData[first];
    b = mesh.indexData[second];
    return a < mesh.numVertices && b < mesh.numVertices;
}

// Each vertex's second coordinates move towards the light along the tangent and binormal of its first triangle.
bool Perturb(const Pass &pass, const MatFXBumpMapData &bump, std::vector<BumpVertex> &out)
{
    const RpAtomic *atomic = static_cast<const RpAtomic *>(pass.object);
    const RpGeometry *geometry = RpAtomicGetGeometry(atomic);
    const PortMesh &mesh = *pass.mesh;
    const RwUInt32 first = mesh.minVertexIdx, count = mesh.numVertices;
    const RpMorphTarget &shape = geometry->morphTarget[0];
    if (!shape.verts || !geometry->texCoords[0] || !mesh.indexData || !count) return false;
    const RwReal factor = bump.coef * bump.invBumpWidth;
    const RwV3d light = BumpLight(bump, RwFrameGetLTM(RpAtomicGetFrame(atomic)));
    out.resize(count);
    for (RwUInt32 i = 0; i < count; ++i) {
        static const RwRGBA white = {255, 255, 255, 255};
        static const RwV3d none = {0, 0, 0};
        const RwTexCoords at = geometry->texCoords[0][first + i];
        out[i] = {shape.verts[first + i], shape.normals ? shape.normals[first + i] : none,
                  geometry->preLitLum ? geometry->preLitLum[first + i] : white, at, at};
    }
    std::vector<bool> done(count);
    for (RwUInt32 i = 0; i < mesh.numIndices; ++i) {
        const RwUInt32 own = mesh.indexData[i];
        RwUInt32 a, b;
        if (own >= count || done[own] || !Corners(mesh, i, a, b)) continue;
        BumpVertex &vertex = out[own];
        RwV3d toLight, one, two, tangent, binormal;
        RwV3dSub(&toLight, &light, &vertex.position);
        Normalize(toLight);
        RwV3dSub(&one, &out[a].position, &vertex.position);
        RwV3dSub(&two, &out[b].position, &vertex.position);
        RwV3dScale(&one, &one, out[b].first.v - vertex.first.v);
        RwV3dScale(&two, &two, out[a].first.v - vertex.first.v);
        RwV3dSub(&tangent, &one, &two);
        Normalize(tangent);
        RwV3dCrossProduct(&binormal, &tangent, &vertex.normal);
        vertex.second.u = vertex.first.u - RwV3dDotProduct(&tangent, &toLight) * factor;
        vertex.second.v = vertex.first.v - RwV3dDotProduct(&binormal, &toLight) * factor;
        done[own] = true;
    }
    return true;
}

// dwBumpMapPixelShader: the bump texture at both coordinates, (t0 * (1 - t0.a) + t1 * t1.a) * v0, without blending or
// alpha test. An environment map, a third stage of D3D9's, is drawn over it.
void DrawBump(const Pass &pass, RwTexture *base, const MatFXBumpMapData &bump, const MatFXEnvMapData *env)
{
    static std::vector<BumpVertex> vertices;
    // Without a bump texture, a base texture with alpha is the bump map.
    RwTexture *texture = bump.texture ? bump.texture : PortTextureHasAlpha(base) ? base : NULL;
    if (!HasRaster(texture) || !pass.atomic || !Perturb(pass, bump, vertices) ||
        !SetSecond(texture, NULL, RWVK_STAGE_BUMP, 0))
        return DrawPlain(pass, base);

    const RwUInt32 geometry = RpGeometryGetFlags(RpAtomicGetGeometry(static_cast<const RpAtomic *>(pass.object)));
    RwvkMeshLayout layout = {};
    layout.stride = sizeof(BumpVertex);
    PortSetInput(layout, RWVK_IN_POSITION, VK_FORMAT_R32G32B32_SFLOAT, 0);
    if (geometry & rpGEOMETRYNORMALS)
        PortSetInput(layout, RWVK_IN_NORMAL, VK_FORMAT_R32G32B32_SFLOAT, offsetof(BumpVertex, normal));
    if (geometry & rpGEOMETRYPRELIT)
        PortSetInput(layout, RWVK_IN_COLOR, VK_FORMAT_R8G8B8A8_UNORM, offsetof(BumpVertex, color));
    PortSetInput(layout, RWVK_IN_TEXCOORD0, VK_FORMAT_R32G32_SFLOAT, offsetof(BumpVertex, first));
    PortSetInput(layout, RWVK_IN_TEXCOORD1, VK_FORMAT_R32G32_SFLOAT, offsetof(BumpVertex, second));

    RwBool vertexAlpha;
    PortBindTexture(texture);
    PortGetRenderState(rwRENDERSTATEVERTEXALPHAENABLE, &vertexAlpha);
    PortSetState(rwRENDERSTATEVERTEXALPHAENABLE, FALSE);
    const bool blend = PortSetBlending(false), alphaTest = portDraw.alphaTest;
    portDraw.alphaTest = false;
    PortDrawVertices(pass.mesh->primType, vertices.data(), pass.mesh->numVertices, pass.mesh->indexData,
                     pass.mesh->numIndices, layout);
    portDraw.alphaTest = alphaTest;
    PortSetBlending(blend);
    PortSetState(rwRENDERSTATEVERTEXALPHAENABLE, vertexAlpha);
    PortResetStage();
    if (env && HasRaster(env->texture) && Shininess(*env)) DrawEnvironmentOver(pass, *env, Shininess(*env));
}

void DrawDual(const Pass &pass, RwTexture *base, const MatFXDualData &dual, const RwMatrix *transform)
{
    const RwBlendFunction src = dual.srcBlendMode, dst = dual.dstBlendMode;
    const bool modulate = (src == rwBLENDDESTCOLOR && dst == rwBLENDZERO) || (src == rwBLENDZERO && dst == rwBLENDSRCCOLOR);
    const bool modulate2x = src == rwBLENDDESTCOLOR && dst == rwBLENDSRCCOLOR;
    if (!HasRaster(dual.texture)) return DrawPlain(pass, base);

    // One pass where a stage gives the same result as the blend.
    if (base && pass.atomic) {
        int op = -1;
        if (modulate) op = RWVK_STAGE_MODULATE;
        else if (src == rwBLENDSRCALPHA && dst == rwBLENDINVSRCALPHA) op = RWVK_STAGE_BLEND_ALPHA;
        else if (modulate2x) op = RWVK_STAGE_MODULATE2X;
        else if (src == rwBLENDONE && dst == rwBLENDONE) op = RWVK_STAGE_ENV; // Plus the texture times the diffuse.
        else if (src == rwBLENDZERO && dst == rwBLENDSRCALPHA) op = RWVK_STAGE_MODULATE_ALPHA;
        if (op >= 0 && SetSecond(dual.texture, transform, RwvkMeshStage(op), op == RWVK_STAGE_ENV ? 1.0f : 0.0f)) {
            DrawPlain(pass, base);
            return PortResetStage();
        }
    }
    // Without a base texture a modulating blend is the second texture alone.
    if (!base && modulate) return DrawPlain(pass, dual.texture);

    // Else blend the second texture over the first, in black fog where it adds and white where it multiplies.
    DrawPlain(pass, base);
    const RwUInt32 black = 0, white = 0xffffffff;
    const RwUInt32 *fog = dst == rwBLENDONE ? &black : src == rwBLENDDESTCOLOR || dst == rwBLENDSRCCOLOR ? &white : NULL;
    Overlay overlay(src, dst, fog);
    if (pass.atomic && pass.Textured() && SetSecond(dual.texture, transform, RWVK_STAGE_MODULATE_PASS, 0)) {
        PortSetTextureMatrix(NULL);
        PortBindTexture(NULL);
    } else
        PortBindTexture(pass.Textured() ? dual.texture : NULL);
    const bool alphaTest = portDraw.alphaTest;
    if (modulate || modulate2x) portDraw.alphaTest = false;
    PortDrawMesh(pass.mesh);
    portDraw.alphaTest = alphaTest;
    PortResetStage();
}

void DrawEffect(const Pass &pass)
{
    RwTexture *base = pass.mesh->material->texture;
    const rpMatFXMaterialData *fx = Effects(pass.mesh->material);
    switch (fx ? fx->flags : rpMATFXEFFECTNULL) {
    case rpMATFXEFFECTBUMPMAP: return DrawBump(pass, base, fx->data[rpSECONDPASS].data.bumpMap, NULL);
    case rpMATFXEFFECTENVMAP: return DrawEnvironment(pass, base, fx->data[rpSECONDPASS].data.envMap);
    case rpMATFXEFFECTBUMPENVMAP:
        return DrawBump(pass, base, fx->data[rpSECONDPASS].data.bumpMap, &fx->data[rpTHIRDPASS].data.envMap);
    case rpMATFXEFFECTDUAL: return DrawDual(pass, base, fx->data[rpSECONDPASS].data.dual, NULL);
    case rpMATFXEFFECTDUALUVTRANSFORM: {
        const MatFXUVAnimData &animation = fx->data[rpSECONDPASS].data.uvAnim;
        PortSetTextureMatrix(Moving(animation.baseTransform));
        DrawDual(pass, base, fx->data[rpTHIRDPASS].data.dual, animation.dualTransform);
        return PortSetTextureMatrix(NULL);
    }
    case rpMATFXEFFECTUVTRANSFORM:
        PortSetTextureMatrix(Moving(fx->data[rpSECONDPASS].data.uvAnim.baseTransform));
        DrawPlain(pass, base);
        return PortSetTextureMatrix(NULL);
    default: return DrawPlain(pass, base);
    }
}

// _rwD3D9AtomicMatFXRenderCallback: unlit and not prelit, a mesh is black, without texture or effect. An unlit mesh
// takes no material colour.
void Render(RwResEntry *entry, void *object, const RwUInt8 type, const RwUInt32 flags)
{
    const bool black = !portDraw.lighting && !(flags & rxGEOMETRY_PRELIT);
    for (const PortMesh &mesh : PortMeshes(entry)) {
        const Pass pass = {&mesh, object, type == rpATOMIC, flags};
        PortSetState(rwRENDERSTATEVERTEXALPHAENABLE,
                     mesh.vertexAlpha || RpMaterialGetColor(mesh.material)->alpha != 255);
        if (portDraw.lighting) PortSetSurface(mesh.material, flags);
        if (black) {
            PortBindTexture(NULL);
            PortDrawMesh(&mesh);
        } else
            DrawEffect(pass);
    }
}

// Stage 1 reads the second coordinates, or the first where a geometry has one set.
RwBool Instance(void *object, PortMesh *mesh, const RwBool, const RwBool again)
{
    return PortInstanceAtomic(static_cast<const RpAtomic *>(object), mesh, again, PORT_SECOND_OR_FIRST_SET);
}
} // namespace

extern "C" RwBool LibrwMatFXConfigureNode(RxPipelineNode *node, RwBool atomic)
{
    if (!node) return FALSE;
    PortMeshNode *data = PortNodeData(node);
    data->renderCB = Render;
    if (atomic) data->instanceCB = Instance;
    return TRUE;
}
