// The 3D producer against a recording stream: vertices, lights, materials, states and effects.
#include "mesh_pipe.h"
#include "render_state.h"
#include "device_abi.h"
#include "skin_pose.h"
#include "glue/custompipes.h"
#include "raster_state.h"
#include "vulkan/queue.h"
#include "vulkan/texture.h"
#include <rphanim.h>
#include <rpskin.h>
extern "C" {
#include "RenderWare/plugin/matfx/effectPipes.h"
}
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

// ---- the stream: what the render thread would get
struct Draw { RwvkMesh mesh; RwvkMeshBlock block; std::vector<unsigned char> vertices; PortTexture *textures[2]; bool blend; };
static std::vector<Draw> draws;
static std::string states;
static bool blending, full;
static PortTexture *bound[2];
struct Stored { std::vector<unsigned char> vertices; };
static int stored;
void *vk::NewGeometry() { return new Stored(); }
void vk::ReleaseGeometry(void *h) { delete static_cast<Stored *>(h); }
RwvkStreamResult PortTrySend(RwvkOp op, const void *record, uint32_t)
{
    switch (op) {
    case RWVK_MESH: {
        const RwvkMesh &m = *static_cast<const RwvkMesh *>(record);
        assert(rwvkMeshFlagsValid(m.flags));
        Draw d = {m, *m.block, {}, {bound[0], bound[1]}, blending};
        const auto *data = m.geometry ? static_cast<Stored *>(m.geometry)->vertices.data()
                                      : static_cast<const unsigned char *>(m.vertices);
        d.vertices.assign(data, data + m.vertexCount * m.layout.stride);
        draws.push_back(d);
        break;
    }
    case RWVK_GEOMETRY: {
        if (full) return RWVK_STREAM_INVALID;
        const RwvkGeometry &g = *static_cast<const RwvkGeometry *>(record);
        const auto *b = static_cast<const unsigned char *>(g.vertices);
        static_cast<Stored *>(g.handle)->vertices.assign(b, b + g.vertexBytes);
        ++stored;
        break;
    }
    case RWVK_RELEASE_GEOMETRY:
        --stored;
        vk::ReleaseGeometry(*static_cast<void *const *>(record));
        break;
    case RWVK_STATE: {
        const RwvkStateChange &c = *static_cast<const RwvkStateChange *>(record);
        char text[32];
        if (c.key == RWVK_BLEND) blending = c.a;
        snprintf(text, sizeof(text), "%u:%u,%u ", unsigned(c.key), c.a, c.b);
        states += text;
        break;
    }
    default: abort();
    }
    return RWVK_STREAM_OK;
}
void PortSend(RwvkOp op, const void *record, uint32_t bytes) { assert(PortTrySend(op, record, bytes) == RWVK_STREAM_OK); }

// ---- textures: the raster's fake address is its record's
void PortSelectTexture(PortTexture *t, uint32_t slot) { bound[slot] = t; }
void PortSetWrap(PortTexture *t, bool u, bool v) { t->repeatU = u; t->repeatV = v; }
void PortSetFilter(PortTexture *t, PortFilter filter) { t->filter = filter; }
struct Map { RwRaster raster; LibrwRasterState state; RwTexture texture; PortTexture device; };
extern "C" LibrwRasterState *LibrwRasterData(const RwRaster *r) { return &reinterpret_cast<Map *>(const_cast<RwRaster *>(r))->state; }
static void open(Map &m, bool alpha)
{
    m.raster.cFormat = rwRASTERFORMATMIPMAP;
    m.device.mips = true;
    m.state.tex = &m.device;
    m.state.alpha = alpha;
    m.texture.raster = &m.raster;
    m.texture.filterAddressing = rwFILTERLINEAR;
}
static Map base, second, alphaMap;

// ---- the reader
static RwGlobals engine;
static RwFrame cameraFrame;
bool AllowDistanceFog() { return true; }
extern "C" {
RwInt32 LibrwDeviceLightGetIndex(const RpLight *light) { return RwInt32(light->object.object.privateFlags); }
static RwMatrix bones[4];
static struct { const RwMatrixWeights *weights; const RwUInt32 *indices; RwUInt32 count; } skin;
static bool skinned;
static RpHAnimHierarchy hierarchy;
RpSkin *RpSkinGeometryGetSkin(RpGeometry *) { return skinned ? reinterpret_cast<RpSkin *>(&skin) : NULL; }
RpHAnimHierarchy *RpSkinAtomicGetHAnimHierarchy(const RpAtomic *) { return &hierarchy; }
const RwMatrixWeights *RpSkinGetVertexBoneWeights(RpSkin *) { return skin.weights; }
const RwUInt32 *RpSkinGetVertexBoneIndices(RpSkin *) { return skin.indices; }
RwUInt32 LibrwSkinWeightCount(const RpSkin *) { return skin.count; }
const RwMatrix *LibrwSkinPose(const RpAtomic *, const RpSkin *, const RpHAnimHierarchy *) { return bones; }
RwMatrix *RwFrameGetLTM(RwFrame *frame) { return &frame->ltm; }
}

static void identity(RwMatrix &m)
{
    memset(&m, 0, sizeof(m));
    m.right.x = m.up.y = m.at.z = 1;
    rwMatrixSetFlags(&m, rwMATRIXTYPEORTHONORMAL | rwMATRIXINTERNALIDENTITY);
}

// ---- one triangle strip of four vertices
struct Model {
    RwV3d positions[2][4], normals[2][4];
    RwRGBA colors[4];
    RwTexCoords coordinates[2][4];
    RwMatrixWeights weights[4];
    RwUInt32 indices[4];
    RpMorphTarget morphs[2];
    RpGeometry geometry;
    RpAtomic atomic;
    RpMaterial *material;
    RwFrame frame;
    RwUInt16 order[4];
    PortMesh mesh;

    explicit Model(RwUInt32 flags, int sets)
    {
        memset(static_cast<void *>(this), 0, sizeof(*this));
        for (int i = 0; i < 4; ++i) {
            for (int m = 0; m < 2; ++m) {
                positions[m][i] = {float(i + m * 8), float(i * 2), float(i == 3)};
                normals[m][i] = {0, float(m), 1};
                coordinates[m][i] = {i * .25f, m + i * .5f};
            }
            colors[i] = {RwUInt8(i), RwUInt8(i * 2), 3, 255};
            order[i] = RwUInt16(i);
        }
        for (int m = 0; m < 2; ++m) { morphs[m].verts = positions[m]; morphs[m].normals = normals[m]; }
        geometry.flags = flags | (sets << 16);
        geometry.numTexCoordSets = sets;
        geometry.numVertices = 4;
        geometry.morphTarget = morphs;
        geometry.preLitLum = colors;
        for (int s = 0; s < sets; ++s) geometry.texCoords[s] = coordinates[s];
        identity(frame.ltm);
        atomic.geometry = &geometry;
        atomic.object.object.parent = &frame;
        rwLinkListInitialize(&atomic.llWorldSectorsInAtomic);
        // The effects' plugin data follows the material.
        material = static_cast<RpMaterial *>(calloc(1, sizeof(RpMaterial) + sizeof(void *)));
        material->color = {255, 255, 255, 255};
        material->surfaceProps = {1, 1, 1};
        material->texture = &base.texture;
        mesh.material = material;
        mesh.primType = rwPRIMTYPETRISTRIP;
        mesh.numVertices = mesh.numIndices = 4;
        mesh.indexData = order;
    }
    ~Model()
    {
        PortDeleteGeometry(mesh.geometry);
        free(material);
    }
    const PortGeometry &array() const { return *mesh.geometry; }
    std::vector<unsigned char> bytes() const
    {
        const PortGeometry &g = array();
        if (g.gpu) return static_cast<Stored *>(g.gpu)->vertices;
        const auto *v = static_cast<unsigned char *>(g.vertices);
        return {v, v + g.vertexCount * g.layout.stride};
    }
};
template <class T> static T at(const std::vector<unsigned char> &v, size_t offset)
{
    T out;
    assert(offset + sizeof(T) <= v.size());
    memcpy(&out, &v[offset], sizeof(T));
    return out;
}
static bool near(float a, float b) { return fabsf(a - b) < 1e-5f; }
enum { FULL = rpGEOMETRYPOSITIONS | rpGEOMETRYNORMALS | rpGEOMETRYPRELIT | rpGEOMETRYTEXTURED2 };

static void vertices()
{
    Model m(FULL, 2);
    assert(PortInstanceAtomic(&m.atomic, &m.mesh, FALSE, PORT_NO_SECOND));
    assert(stored == 1 && m.array().gpu && m.array().layout.stride == 44 && m.array().layout.mask == 0xf && !m.mesh.vertexAlpha);
    const auto first = m.bytes();
    for (int i = 0; i < 4; ++i) {
        assert(at<RwV3d>(first, i * 44).x == i && at<RwV3d>(first, i * 44 + 12).z == 1);
        assert(at<RwRGBA>(first, i * 44 + 24).green == i * 2 && at<RwTexCoords>(first, i * 44 + 28).v == i * .5f);
        assert(at<RwTexCoords>(first, i * 44 + 36).v == 1 + i * .5f);
    }
    // Unlocked: the array stays. A locked part gives a new and complete one.
    const void *kept = &m.array();
    assert(PortInstanceAtomic(&m.atomic, &m.mesh, TRUE, PORT_NO_SECOND) && kept == &m.array());
    m.geometry.lockedSinceLastInst = rpGEOMETRYLOCKPRELIGHT;
    m.colors[2].alpha = 10;
    assert(PortInstanceAtomic(&m.atomic, &m.mesh, TRUE, PORT_SECOND_SET) && !stored && m.array().vertices && m.mesh.vertexAlpha);
    auto again = m.bytes();
    assert(again[2 * 44 + 27] == 10 && m.array().layout.mask == 0x8f && m.array().layout.inputs[RWVK_IN_TEXCOORD1].offset == 36);
    again[2 * 44 + 27] = 255;
    assert(again == first);
    // One set: stage 1 reads the first only where the effects ask for it.
    for (int other = 0; other < 2; ++other) {
        Model one(rpGEOMETRYPOSITIONS | rpGEOMETRYTEXTURED, 1);
        assert(PortInstanceAtomic(&one.atomic, &one.mesh, FALSE, other ? PORT_SECOND_OR_FIRST_SET : PORT_SECOND_SET));
        assert(one.array().layout.mask == (other ? 0x83u : 3u) && one.array().layout.stride == 20);
        assert(!other || one.array().layout.inputs[RWVK_IN_TEXCOORD1].offset == 12);
    }
    Model morph(FULL, 1);
    morph.atomic.interpolator.endMorphTarget = 1;
    morph.atomic.interpolator.recipTime = .5f;
    morph.atomic.interpolator.position = .5f;
    morph.mesh.minVertexIdx = 1;
    morph.mesh.numVertices = 3;
    full = true; // A stream that can't take it: the array is drawn from this side.
    assert(PortInstanceAtomic(&morph.atomic, &morph.mesh, FALSE, PORT_NO_SECOND) && morph.array().vertices);
    full = false;
    assert(near(at<RwV3d>(morph.bytes(), 0).x, 3) && near(at<RwV3d>(morph.bytes(), 12).y, .25f));
    PortDrawMesh(&morph.mesh);
    assert(draws.back().mesh.vertexCount == 3 && draws.back().vertices == morph.bytes() && draws.back().mesh.indexCount == 4);
}

static void skins()
{
    const PortMeshPipe &pipe = *reinterpret_cast<PortMeshPipe *>(PortSkinPipe());
    static const RwMatrixWeights four[4] = {{.4f, .3f, .2f, .1f}, {.25f, .25f, .25f, .25f}, {1, 0, 0, 0}, {.6f, .2f, .12f, .08f}};
    static const RwMatrixWeights three[4] = {{.5f, .3f, .2f, 0}, {.25f, .25f, .45f, .05f}, {1, 0, 0, 0}, {.6f, .2f, .2f, 0}};
    skinned = true;
    hierarchy.numNodes = 4;
    for (int b = 0; b < 4; ++b) { identity(bones[b]); bones[b].pos.x = float(b); }
    for (int large = 0; large < 2; ++large) {
        Model m(rpGEOMETRYPOSITIONS | rpGEOMETRYTEXTURED, 1);
        for (int i = 0; i < 4; ++i) { m.weights[i] = (large ? four : three)[i]; m.indices[i] = 0x03020100u ^ i; }
        skin.count = 4;
        skin.weights = m.weights;
        skin.indices = m.indices;
        assert(pipe.instance(&m.atomic, &m.mesh, FALSE) && pipe.pose(&m.atomic));
        const auto &layout = m.array().layout;
        assert(layout.stride == (large ? 32u : 28u) && layout.mask == 0x33);
        assert(layout.inputs[RWVK_IN_BONES].format == VK_FORMAT_R8G8B8A8_UINT);
        const auto v = m.bytes();
        if (large) assert(at<RwUInt16>(v, 20) == RwUInt16(.4f * 65535) && at<RwUInt16>(v, 26) == RwUInt16(.1f * 65535));
        else {
            assert(v[20] == 127 && v[21] == 76 && v[22] == 51 && !v[23]);
            assert(v[28 + 20] == RwUInt8(.25f * (255 / .95f)) && !v[28 + 23]); // The small fourth weight is shared out.
        }
        for (int i = 0; i < 4; ++i) assert(at<RwUInt32>(v, (i + 1) * layout.stride - 4) == m.indices[i]);
        // Locked and instanced again: the same bytes, and stored again.
        m.geometry.lockedSinceLastInst = rpGEOMETRYLOCKVERTICES;
        assert(pipe.instance(&m.atomic, &m.mesh, TRUE));
        assert(m.bytes() == v && m.array().gpu && stored == 1);
        PortDrawMesh(&m.mesh);
        const RwvkMesh &d = draws.back().mesh;
        assert((d.flags & RWVK_MESH_SKIN) == (large ? RWVK_MESH_SKIN4 : RWVK_MESH_SKIN3) && d.boneRows == 12);
        assert(d.bones[4 * 3 + 3] == 1 && d.bones[4 * 9 + 3] == 3 && d.bones[0] == 1 && !d.bones[4 * 4 + 3] && d.paletteSerial);
    }
    skinned = false;
}

static void lights()
{
    static RpWorld world;
    static RwFrame frames[3];
    static RpLight list[4];
    memset(list, 0, sizeof(list));
    Model m(FULL | rpGEOMETRYLIGHT, 1);
    assert(PortInstanceAtomic(&m.atomic, &m.mesh, FALSE, PORT_NO_SECOND));
    RWSRCGLOBAL(curWorld) = &world;
    rwLinkListInitialize(&world.directionalLightList);
    PortLightAtomic(&m.atomic);
    assert(!portDraw.lighting);
    const RpLightType types[] = {rpLIGHTDIRECTIONAL, rpLIGHTAMBIENT, rpLIGHTDIRECTIONAL, rpLIGHTPOINT};
    for (int i = 0; i < 4; ++i) {
        RpLight &l = list[i];
        rwObjectInitialize(&l, rpLIGHT, types[i]);
        rwObjectSetFlags(&l, rpLIGHTLIGHTATOMICS);
        l.color = {.1f * (i + 1), .2f, .3f, 1};
        RwFrame &f = frames[i ? i - 1 : 0];
        identity(f.ltm);
        f.ltm.at = {0, float(i), -1};
        rwObjectSetParent(&l, &f);
        l.object.object.privateFlags = RwUInt8(i == 0 ? 5 : 2);
        if (i < 3) rwLinkListAddLLLink(&world.directionalLightList, &l.inWorld);
    }
    frames[0].ltm.at = {0, 0, -1};
    PortLightAtomic(&m.atomic);
    assert(portDraw.lighting && portDraw.lights[5].on && portDraw.lights[2].on && !portDraw.lights[0].on);
    m.material->color = {51, 102, 255, 128};
    m.material->surfaceProps = {.5f, 1, .25f};
    PortBindTexture(NULL);

    // Lit and prelit, white or not modulated: the colour is the emissive term.
    PortRenderMesh(&m.mesh, FULL, true);
    Draw d = draws.back();
    assert(d.mesh.flags == (RWVK_MESH_LIT | RWVK_MESH_COLOR_EMISSIVE | RWVK_MESH_VERTEX_COLOR | RWVK_MESH_TEXTURED |
                            RWVK_MESH_ALPHA_TEST | 2u << RWVK_MESH_LIGHT_SHIFT) && d.blend);
    assert(near(d.block.diffuse[0], .25f) && d.block.diffuse[3] == 1 && near(d.block.ambient[0], .5f * .2f));
    // Slot order, not the list's; towards the light.
    assert(d.block.lightDirection[0][1] == -2 && d.block.lightDirection[0][2] == 1 && near(d.block.lightColor[0][0], .3f));
    assert(d.block.lightDirection[1][2] == 1 && near(d.block.lightColor[1][0], .1f));
    // Modulated by a colour: the ambient term, against the material's colour.
    PortRenderMesh(&m.mesh, FULL | rxGEOMETRY_MODULATE, true);
    d = draws.back();
    assert(d.mesh.flags & RWVK_MESH_COLOR_AMBIENT && near(d.block.ambientLight[0], .2f) && !d.block.ambient[0]);
    assert(near(d.block.emissive[1], .5f * .4f * .2f) && near(d.block.diffuse[0], .25f * .2f) && near(d.block.diffuse[3], 128 / 255.f));
    // Not prelit: the vertices' colour stands for nothing.
    PortRenderMesh(&m.mesh, FULL & ~rpGEOMETRYPRELIT, true);
    assert(!(draws.back().mesh.flags & (RWVK_MESH_COLOR_AMBIENT | RWVK_MESH_COLOR_EMISSIVE | RWVK_MESH_VERTEX_COLOR)));

    m.geometry.flags &= ~rpGEOMETRYLIGHT;
    PortLightAtomic(&m.atomic);
    assert(!portDraw.lighting);

    // Unlit: the vertices' colours, times the material's in the default callback only.
    PortRenderMesh(&m.mesh, FULL | rxGEOMETRY_MODULATE, true);
    d = draws.back();
    assert(d.mesh.flags & RWVK_MESH_MATERIAL_COLOR && near(d.block.materialColor[1], .4f) && !portDraw.materialColor);
    PortRenderMesh(&m.mesh, FULL | rxGEOMETRY_MODULATE, false);
    assert(!(draws.back().mesh.flags & RWVK_MESH_MATERIAL_COLOR) && draws.back().blend);
    // Neither lit nor prelit: opaque in the default callback.
    PortRenderMesh(&m.mesh, rpGEOMETRYTEXTURED, true);
    assert(!draws.back().blend);
    RWSRCGLOBAL(curWorld) = NULL;
}

static void renderStates()
{
    states.clear();
    PortSetState(rwRENDERSTATEVERTEXALPHAENABLE, TRUE);
    PortSetState(rwRENDERSTATEVERTEXALPHAENABLE, TRUE);
    char once[32];
    snprintf(once, sizeof(once), "%u:1,0 ", unsigned(RWVK_BLEND));
    assert(states == once && portDraw.alphaTest);
    PortSetState(rwRENDERSTATEALPHATESTFUNCTIONREF, 100);
    assert(near(portDraw.block.alphaRef, 100.5f / 255));
    PortSetState(rwRENDERSTATEALPHATESTFUNCTION, rwALPHATESTFUNCTIONGREATEREQUAL);
    assert(near(portDraw.block.alphaRef, 99.5f / 255));
    PortSetState(rwRENDERSTATEALPHATESTFUNCTION, rwALPHATESTFUNCTIONALWAYS);
    assert(!portDraw.alphaTest);
    PortSetState(rwRENDERSTATEALPHATESTFUNCTION, rwALPHATESTFUNCTIONGREATER);
    PortSetState(rwRENDERSTATEVERTEXALPHAENABLE, FALSE);
    // A texture with alpha blends and is tested by itself.
    PortBindTexture(&alphaMap.texture);
    assert(blending && portDraw.alphaTest && bound[0] == &alphaMap.device);
    PortBindTexture(&base.texture);
    assert(!blending && !portDraw.alphaTest && portDraw.textured);
    states.clear();
    const unsigned rejected[][2] = {{rwRENDERSTATESRCBLEND, rwBLENDSRCCOLOR}, {rwRENDERSTATEDESTBLEND, rwBLENDDESTCOLOR},
                                    {rwRENDERSTATESTENCILFAIL, 0}, {rwRENDERSTATESTENCILFUNCTION, 9}, {rwRENDERSTATEBORDERCOLOR, 0}};
    for (const auto &r : rejected) assert(!PortSetRenderState(RwRenderState(r[0]), reinterpret_cast<void *>(uintptr_t(r[1]))));
    assert(states.empty());
    // Every other state reads back what was set.
    const unsigned pairs[][2] = {{rwRENDERSTATEZTESTENABLE, 0}, {rwRENDERSTATEZWRITEENABLE, 0}, {rwRENDERSTATESRCBLEND, rwBLENDONE},
                                 {rwRENDERSTATEDESTBLEND, rwBLENDSRCCOLOR}, {rwRENDERSTATECULLMODE, rwCULLMODECULLNONE},
                                 {rwRENDERSTATESTENCILENABLE, 1}, {rwRENDERSTATESTENCILFAIL, rwSTENCILOPERATIONINCR},
                                 {rwRENDERSTATESTENCILZFAIL, rwSTENCILOPERATIONZERO}, {rwRENDERSTATESTENCILPASS, rwSTENCILOPERATIONDECR},
                                 {rwRENDERSTATESTENCILFUNCTION, rwSTENCILFUNCTIONEQUAL}, {rwRENDERSTATESTENCILFUNCTIONREF, 7},
                                 {rwRENDERSTATESTENCILFUNCTIONMASK, 15}, {rwRENDERSTATESTENCILFUNCTIONWRITEMASK, 3}};
    for (const auto &p : pairs) {
        RwUInt32 value = ~0u;
        const std::string before = states;
        assert(PortSetRenderState(RwRenderState(p[0]), reinterpret_cast<void *>(uintptr_t(p[1]))));
        assert(PortGetRenderState(RwRenderState(p[0]), &value) && value == p[1] && states != before);
        const std::string sent = states;
        assert(PortSetRenderState(RwRenderState(p[0]), reinterpret_cast<void *>(uintptr_t(p[1]))) && states == sent);
    }
    PortOpenRenderState();
    RwCamera camera = {};
    camera.fogPlane = 100;
    camera.farPlane = 300;
    RWSRCGLOBAL(curCamera) = &camera;
    PortSetState(rwRENDERSTATEFOGTYPE, rwFOGTYPELINEAR);
    PortSetState(rwRENDERSTATEFOGCOLOR, 0xff336699);
    PortSetState(rwRENDERSTATEFOGENABLE, TRUE);
    assert(portDraw.fog && portDraw.block.fogStart == 100 && near(portDraw.block.fogScale, .005f) && near(portDraw.block.fogColor[0], .2f));
}

static void effects()
{
    const PortMeshPipe &pipe = *reinterpret_cast<PortMeshPipe *>(PortMatFXPipe());
    RwCamera camera = {};
    identity(cameraFrame.ltm);
    rwLinkListInitialize(&cameraFrame.objectList);
    rwObjectSetParent(&camera, &cameraFrame);
    RWSRCGLOBAL(curCamera) = &camera;
    Model m(FULL, 2);
    assert(pipe.instance(&m.atomic, &m.mesh, FALSE) && m.array().layout.mask == 0x8f);
    struct { PortMeshes::Record record; PortMesh mesh; } list = {};
    list.record.numMeshes = 1;
    list.mesh = m.mesh;
    MatFXMaterialDataOffset = sizeof(RpMaterial);
    rpMatFXMaterialData fx = {};
    *MATFXMATERIALGETDATA(m.material) = &fx;
    auto render = [&](RwUInt32 flags) {
        draws.clear();
        pipe.render(&list.record.entry, &m.atomic, rpATOMIC, flags);
        assert(!portDraw.stage && !portDraw.textureMatrix);
        return draws.size();
    };
    RwUInt32 fog;
    // Unlit and not prelit: black, whatever the effect.
    fx.flags = rpMATFXEFFECTENVMAP;
    MatFXEnvMapData &env = fx.data[rpSECONDPASS].data.envMap;
    env.texture = &second.texture;
    env.coef = .5f;
    assert(render(rpGEOMETRYTEXTURED) == 1 && !(draws[0].mesh.flags & (RWVK_MESH_TEXTURED | RWVK_MESH_ENV)));
    // Opaque: in one pass. A map with alpha is weighted by it.
    assert(render(FULL) == 1 && draws[0].mesh.flags & RWVK_MESH_ENV_NORMAL && draws[0].textures[1] == &second.device);
    assert(draws[0].textures[0] == &base.device && draws[0].block.env.combine[3] == RWVK_STAGE_ENV);
    assert(near(draws[0].block.env.combine[0], 127 / 255.f) && draws[0].block.env.u[3] == .5f && draws[0].block.env.v[1] == -.5f);
    assert(second.device.repeatU && second.device.repeatV);
    env.texture = &alphaMap.texture;
    assert(render(FULL) == 1 && draws[0].block.env.combine[3] == RWVK_STAGE_ENV_ALPHA && draws[0].block.env.combine[0] == .5f);
    // Blended: a second pass over the first, in black fog and without depth writes.
    m.material->color.alpha = 200;
    states.clear();
    assert(render(FULL) == 2 && !(draws[0].mesh.flags & RWVK_MESH_ENV) && draws[1].block.env.combine[3] == RWVK_STAGE_ENV_PASS);
    assert(!(draws[1].mesh.flags & RWVK_MESH_TEXTURED) && !draws[1].block.fogColor[0] && near(draws[0].block.fogColor[0], .2f));
    RwBool write;
    RwBlendFunction src, dst;
    PortGetRenderState(rwRENDERSTATEZWRITEENABLE, &write);
    PortGetRenderState(rwRENDERSTATESRCBLEND, &src);
    PortGetRenderState(rwRENDERSTATEDESTBLEND, &dst);
    PortGetRenderState(rwRENDERSTATEFOGCOLOR, &fog);
    assert(write && src == rwBLENDSRCALPHA && dst == rwBLENDINVSRCALPHA && fog == 0xff336699);
    m.material->color.alpha = 255;
    env.coef = .001f; // Rounds to no shininess.
    assert(render(FULL) == 1 && !(draws[0].mesh.flags & RWVK_MESH_ENV));

    // The dual pass: a stage where one gives the blend, else a pass of its own.
    fx.flags = rpMATFXEFFECTDUAL;
    MatFXDualData &dual = fx.data[rpSECONDPASS].data.dual;
    memset(&fx.data, 0, sizeof(fx.data));
    dual.texture = &second.texture;
    const struct { RwBlendFunction src, dst; int op; float fog; } blends[] = {
        {rwBLENDDESTCOLOR, rwBLENDZERO, RWVK_STAGE_MODULATE, 0}, {rwBLENDZERO, rwBLENDSRCCOLOR, RWVK_STAGE_MODULATE, 0},
        {rwBLENDSRCALPHA, rwBLENDINVSRCALPHA, RWVK_STAGE_BLEND_ALPHA, 0}, {rwBLENDDESTCOLOR, rwBLENDSRCCOLOR, RWVK_STAGE_MODULATE2X, 0},
        {rwBLENDONE, rwBLENDONE, RWVK_STAGE_ENV, 0}, {rwBLENDZERO, rwBLENDSRCALPHA, RWVK_STAGE_MODULATE_ALPHA, 0},
        {rwBLENDSRCALPHA, rwBLENDONE, -1, 0}, {rwBLENDDESTCOLOR, rwBLENDONE, -1, 0}, {rwBLENDONE, rwBLENDSRCCOLOR, -1, 1}};
    for (const auto &b : blends) {
        dual.srcBlendMode = b.src;
        dual.dstBlendMode = b.dst;
        const size_t count = render(FULL);
        assert(count == (b.op < 0 ? 2u : 1u));
        const Draw &d = draws.back();
        assert(d.mesh.flags & RWVK_MESH_ENV_TEXCOORD && d.textures[1] == &second.device);
        assert(d.block.env.combine[3] == (b.op < 0 ? int(RWVK_STAGE_MODULATE_PASS) : b.op));
        assert(d.block.env.combine[1] == (b.op == RWVK_STAGE_ENV ? 1 : 0));
        if (b.op < 0) assert(d.block.fogColor[0] == b.fog && !(d.mesh.flags & RWVK_MESH_TEXTURED) && d.blend);
    }
    m.material->texture = NULL;
    dual.srcBlendMode = rwBLENDDESTCOLOR;
    dual.dstBlendMode = rwBLENDZERO;
    assert(render(FULL) == 1 && draws[0].textures[0] == &second.device && !(draws[0].mesh.flags & RWVK_MESH_ENV));
    m.material->texture = &base.texture;

    // Animated coordinates.
    RwMatrix move;
    identity(move);
    fx.flags = rpMATFXEFFECTUVTRANSFORM;
    memset(&fx.data, 0, sizeof(fx.data));
    fx.data[rpSECONDPASS].data.uvAnim.baseTransform = &move;
    assert(render(FULL) == 1 && !(draws[0].mesh.flags & RWVK_MESH_TEXTURE_MATRIX));
    move.pos.x = .25f;
    move.up.x = 2;
    move.flags = 0;
    assert(render(FULL) == 1 && draws[0].mesh.flags & RWVK_MESH_TEXTURE_MATRIX);
    assert(draws[0].block.textureU[0] == 1 && draws[0].block.textureU[1] == 2 && draws[0].block.textureU[2] == .25f && draws[0].block.textureV[1] == 1);

    // The bump map: its own vertices, neither blended nor tested, whose second coordinates lean to the light.
    fx.flags = rpMATFXEFFECTBUMPMAP;
    memset(&fx.data, 0, sizeof(fx.data));
    MatFXBumpMapData &bump = fx.data[rpSECONDPASS].data.bumpMap;
    bump.texture = &alphaMap.texture;
    bump.coef = -1;
    alphaMap.raster.width = 8;
    cameraFrame.ltm.pos = {1, -9, 4};
    rwMatrixSetFlags(&cameraFrame.ltm, rwMATRIXTYPEORTHONORMAL);
    m.material->color.alpha = 200;
    assert(render(FULL) == 1 && !draws[0].mesh.geometry && !draws[0].blend && !(draws[0].mesh.flags & RWVK_MESH_ALPHA_TEST));
    assert(draws[0].block.env.combine[3] == RWVK_STAGE_BUMP && draws[0].mesh.layout.stride == 44);
    bool moved = false;
    for (int i = 0; i < 4; ++i) {
        const RwTexCoords a = at<RwTexCoords>(draws[0].vertices, i * 44 + 28), b = at<RwTexCoords>(draws[0].vertices, i * 44 + 36);
        assert(a.u == m.coordinates[0][i].u && fabsf(a.u - b.u) < .126f && fabsf(a.v - b.v) < .126f);
        moved |= a.u != b.u || a.v != b.v;
    }
    assert(moved && blending); // Blending is back for the mesh's own state.
    m.material->color.alpha = 255;
    RWSRCGLOBAL(curCamera) = NULL;
}

static void customPipes()
{
    const RwV3d down = {0, 0, -1};
    const RwRGBAReal light = {1, .5f, .25f, 1};
    PortPipeSetSpecular(&down, &light, .5f, 20, .1f, .2f);
    assert(portDraw.specular && portDraw.block.specularDirection[2] == 1 && portDraw.block.specularColor[1] == .25f);
    PortPipeResetSpecular();
    const float u[4] = {1, 2, 3, 4};
    PortPipeSetEnvMap(&second.texture, TRUE, u, u, u, .5f, .25f, .75f);
    assert(portDraw.stage == RWVK_MESH_ENV_TEXCOORD && portDraw.block.env.combine[2] == .75f && !portDraw.block.env.combine[3]);
    PortPipeSetEnvMap(NULL, TRUE, u, u, u, .5f, .25f, .75f);
    assert(!portDraw.stage && !portDraw.specular);
}

// Through librw's pipeline: built once, again after a lock, anew for other meshes, and released by its owner.
static void pipelines()
{
    Model m(FULL, 1);
    m.geometry.numMorphTargets = 1;
    struct { RpMeshHeader header; RpMesh mesh; } source = {};
    source.header.flags = rpMESHHEADERTRISTRIP;
    source.header.numMeshes = 1;
    source.header.serialNum = 5;
    source.mesh = {m.order + 1, 3, m.material};
    m.geometry.mesh = &source.header;
    RxPipeline *pipe = PortDefaultPipe();
    draws.clear();
    pipe->render(pipe, &m.atomic);
    RwResEntry *entry = m.geometry.repEntry;
    assert(draws.size() == 1 && draws[0].mesh.vertexCount == 3 && draws[0].mesh.indexCount == 3 && stored == 1);
    assert(at<RwV3d>(draws[0].vertices, 0).x == 1 && entry && entry->owner == &m.geometry && !m.atomic.repEntry);
    pipe->render(pipe, &m.atomic);
    assert(m.geometry.repEntry == entry && stored == 1);
    m.positions[0][1].x = 9;
    m.geometry.lockedSinceLastInst = rpGEOMETRYLOCKVERTICES;
    pipe->render(pipe, &m.atomic);
    assert(m.geometry.repEntry == entry && !m.geometry.lockedSinceLastInst && at<RwV3d>(draws[2].vertices, 0).x == 9);
    source.header.serialNum = 6;
    source.mesh.numIndices = 2;
    pipe->render(pipe, &m.atomic);
    assert(draws[3].mesh.vertexCount == 2);
    m.geometry.repEntry->destroyNotify(m.geometry.repEntry);
    assert(!m.geometry.repEntry && !stored);
    // With morph targets each atomic has its own. A pipeline of the game's keeps its name and callback.
    m.geometry.numMorphTargets = 2;
    static int called;
    RxPipeline *own = PortPipeCreateAtomicPipe(77, [](RwResEntry *e, void *, RwUInt8, RwUInt32) { called += PortPipeGetNumMeshes(e); }, FALSE);
    assert(own->pluginId == 77 && own->pluginData == 77);
    own->instance(own, &m.atomic);
    assert(m.atomic.repEntry && !m.geometry.repEntry && !called);
    own->render(own, &m.atomic);
    assert(called == 1);
    PortReleaseMeshes(); // What the game never destroyed.
    assert(!m.atomic.repEntry);
    RxPipelineDestroy(own);
}

int main()
{
    RwEngineInstance = &engine;
    engine.memoryFuncs.rwmalloc = [](size_t bytes, RwUInt32) { return malloc(bytes); };
    engine.memoryFuncs.rwfree = free;
    open(base, false);
    open(second, false);
    open(alphaMap, true);
    PortOpenRenderState();
    vertices();
    skins();
    lights();
    renderStates();
    effects();
    customPipes();
    pipelines();
    assert(!stored);
    printf("mesh vertices, skins, lights, states and effects passed (%zu draws in the last case)\n", draws.size());
}
