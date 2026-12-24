#include "draw_state.h"
#include "vkrenderer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static PortDrawState InitialState()
{
    PortDrawState s = {};
    for (int i = 0; i < 16; i += 5) s.block.projection[i] = s.block.view[i] = s.block.world[i] = 1;
    s.block.ambientLight[0] = s.block.ambientLight[1] = s.block.ambientLight[2] = 1;
    // An unlit mesh without vertex colours is black.
    s.block.ambient[3] = s.block.diffuse[3] = s.block.globalColor[3] = 1;
    s.block.textureU[0] = s.block.textureV[1] = 1;
    s.block.env.w[3] = 1;
    s.block.specularDirection[2] = 1;
    return s;
}
PortDrawState portDraw = InitialState();

static float palette[RWVK_MESH_BONE_ROWS][4];
static uint32_t paletteRows, paletteSerial;

void PortSetBones(const float (*rows)[4], uint32_t bones)
{
    paletteRows = bones * 3;
    memcpy(palette, rows, paletteRows * sizeof(*palette));
    if (!++paletteSerial) ++paletteSerial; // Zero is the stream's empty palette.
}

uint32_t PortMeshFlags(const RwvkMeshLayout &layout)
{
    const bool colors = layout.mask & 1u << RWVK_IN_COLOR, normals = layout.mask & 1u << RWVK_IN_NORMAL;
    uint32_t flags = portDraw.stage;
    if (portDraw.textured) flags |= RWVK_MESH_TEXTURED;
    if (portDraw.alphaTest) flags |= RWVK_MESH_ALPHA_TEST;
    if (portDraw.fog) flags |= RWVK_MESH_FOG;
    if (portDraw.materialColor) flags |= RWVK_MESH_MATERIAL_COLOR;
    if (portDraw.textureMatrix) flags |= RWVK_MESH_TEXTURE_MATRIX;
    if (portDraw.specular) flags |= RWVK_MESH_SPECULAR;
    if (layout.mask & 1u << RWVK_IN_BONES)
        flags |= layout.inputs[RWVK_IN_WEIGHTS].format == VK_FORMAT_R16G16B16A16_UNORM ? RWVK_MESH_SKIN4 : RWVK_MESH_SKIN3;
    if (portDraw.lighting) {
        uint32_t count = 0;
        if (normals)
            for (const PortLight &light : portDraw.lights) count += light.on;
        flags |= RWVK_MESH_LIT | (count < 7 ? count : 7) << RWVK_MESH_LIGHT_SHIFT | portDraw.vertexColor;
        if (colors && portDraw.vertexColor) flags |= RWVK_MESH_VERTEX_COLOR;
    } else if (colors)
        flags |= RWVK_MESH_VERTEX_COLOR;
    return flags;
}

static void Draw(RwvkMesh &mesh)
{
    if (mesh.primitive < rwPRIMTYPELINELIST || mesh.primitive > rwPRIMTYPETRIFAN || !mesh.vertexCount) return;
    mesh.flags = PortMeshFlags(mesh.layout);
    if (mesh.flags & RWVK_MESH_LIGHTS) {
        unsigned n = 0;
        for (const PortLight &light : portDraw.lights)
            if (light.on && n < 7) {
                memcpy(portDraw.block.lightDirection[n], light.direction, sizeof(light.direction));
                memcpy(portDraw.block.lightColor[n++], light.color, sizeof(light.color));
            }
    }
    const float alphaRef = portDraw.block.alphaRef;
    if (portConsoleColors) portDraw.block.alphaRef = -63 / 128.0f; // The grass has this one at any distance.
    mesh.block = &portDraw.block;
    mesh.bones = palette[0];
    mesh.boneRows = paletteRows;
    mesh.paletteSerial = paletteSerial;
    if (rwvkTrySend(RWVK_MESH, &mesh, sizeof(mesh)) != RWVK_STREAM_OK)
        fprintf(stderr, "rwvk: rejected mesh draw %05x (%u vertices, %u indices)\n", mesh.flags, mesh.vertexCount,
                mesh.indexCount);
    portDraw.block.alphaRef = alphaRef;
}

void PortDrawVertices(uint32_t primitive, const void *vertices, uint32_t vertexCount, const uint16_t *indices,
                      uint32_t indexCount, const RwvkMeshLayout &layout)
{
    RwvkMesh mesh = {};
    mesh.primitive = primitive;
    mesh.vertices = vertices;
    mesh.vertexCount = vertexCount;
    mesh.indices = indexCount ? indices : NULL;
    mesh.indexCount = indexCount;
    mesh.layout = layout;
    Draw(mesh);
}

PortGeometry *PortCreateGeometry(void *vertices, uint32_t vertexCount, const uint16_t *indices, uint32_t indexCount,
                                 const RwvkMeshLayout &layout, bool dynamic)
{
    PortGeometry *g = new PortGeometry();
    g->vertices = vertices;
    g->indices = indices;
    g->vertexCount = vertexCount;
    g->indexCount = indices ? indexCount : 0;
    g->layout = layout;
    if (!dynamic && vertexCount && vertices) {
        const RwvkGeometry stored = {rwvkNewGeometry(), vertices, indices, vertexCount * layout.stride, g->indexCount * 2};
        if (rwvkTrySend(RWVK_GEOMETRY, &stored, sizeof(stored)) == RWVK_STREAM_OK) {
            g->gpu = stored.handle;
            free(vertices);
            g->vertices = NULL;
        } else
            rwvkReleaseGeometry(stored.handle); // Too large for the stream: it stays on this side.
    }
    return g;
}

void PortDeleteGeometry(PortGeometry *g)
{
    if (!g) return;
    if (g->gpu) rwvkSend(RWVK_RELEASE_GEOMETRY, g->gpu);
    free(g->vertices);
    delete g;
}

void PortDrawGeometry(const PortGeometry *g, uint32_t primitive)
{
    if (!g) return;
    if (!g->gpu) return PortDrawVertices(primitive, g->vertices, g->vertexCount, g->indices, g->indexCount, g->layout);
    RwvkMesh mesh = {};
    mesh.primitive = primitive;
    mesh.geometry = g->gpu;
    mesh.vertexCount = g->vertexCount;
    mesh.indexCount = g->indexCount;
    mesh.layout = g->layout;
    Draw(mesh);
}

void PortSetInput(RwvkMeshLayout &layout, RwvkMeshInput input, VkFormat format, size_t offset)
{
    layout.mask |= 1u << input;
    layout.inputs[input].format = uint16_t(format);
    layout.inputs[input].offset = uint16_t(offset);
}

void PortSetView(const float projection[16], const float view[16])
{
    memcpy(portDraw.block.projection, projection, sizeof(portDraw.block.projection));
    memcpy(portDraw.block.view, view, sizeof(portDraw.block.view));
    PortSetWorld(NULL);
}

void PortSetWorld(const RwMatrix *m)
{
    static const float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    if (!m) {
        memcpy(portDraw.block.world, identity, sizeof(identity));
        return;
    }
    const RwV3d *columns[] = {&m->right, &m->up, &m->at, &m->pos};
    for (int i = 0; i < 4; ++i) {
        float *out = portDraw.block.world + i * 4;
        out[0] = columns[i]->x;
        out[1] = columns[i]->y;
        out[2] = columns[i]->z;
        out[3] = i == 3;
    }
}

void PortSetStage(RwvkTexture *texture, uint32_t source, const float u[4], const float v[4], const float w[4],
                  RwvkMeshStage op, float weight, float diffuseWeight, float blend)
{
    rwvkSelectTexture(texture, 1);
    rwvkSetWrap(texture, true, true);
    memcpy(portDraw.block.env.u, u, sizeof(portDraw.block.env.u));
    memcpy(portDraw.block.env.v, v, sizeof(portDraw.block.env.v));
    memcpy(portDraw.block.env.w, w, sizeof(portDraw.block.env.w));
    const float combine[4] = {weight, diffuseWeight, blend, float(op)};
    memcpy(portDraw.block.env.combine, combine, sizeof(combine));
    portDraw.stage = source;
}

void PortSetMaterialColor(const RwRGBA *color)
{
    portDraw.materialColor = color != NULL;
    if (!color) return;
    const float whole = portConsoleColors ? 128.0f : 255.0f;
    const float value[4] = {color->red / whole, color->green / whole, color->blue / whole, color->alpha / whole};
    memcpy(portDraw.block.materialColor, value, sizeof(value));
}

void PortSetTextureMatrix(const RwMatrix *m)
{
    portDraw.textureMatrix = m != NULL;
    if (!m) return;
    const float u[4] = {m->right.x, m->up.x, m->pos.x, 0}, v[4] = {m->right.y, m->up.y, m->pos.y, 0};
    memcpy(portDraw.block.textureU, u, sizeof(u));
    memcpy(portDraw.block.textureV, v, sizeof(v));
}

// Met in a play-through. Any other variant is built at its first draw.
void PortPrepareMeshes()
{
    static const uint32_t usual[] = {
        0x00000, 0x00001, 0x00003, 0x0000c, 0x0000d, 0x0000e, 0x0000f, 0x00040, 0x00041, 0x00042,
        0x00043, 0x00044, 0x00045, 0x00046, 0x00047, 0x0005c, 0x0005d, 0x0005e, 0x0005f, 0x0006c,
        0x0006d, 0x0006e, 0x0006f, 0x000c5, 0x000c7, 0x0016f, 0x0025d, 0x0026f, 0x0080d, 0x0080f,
        0x00c0d, 0x01000, 0x0400b, 0x0400c, 0x0400d, 0x0400e, 0x0400f, 0x0405b, 0x0405d, 0x0406b,
        0x0406f, 0x0420d, 0x0440d, 0x0440f, 0x0480c, 0x0480d, 0x0480e, 0x0480f, 0x04a0d, 0x04a0f,
        0x04c0d, 0x04c0f, 0x0500d, 0x0500f, 0x0600d, 0x0600f, 0x0800c, 0x0800d, 0x0800e, 0x0800f,
        0x0820d, 0x0840d, 0x0880d, 0x0880f, 0x08a0d, 0x08a0f, 0x08c0d, 0x08c0f, 0x0900d, 0x0900f,
        0x0a00d, 0x0a00f, 0x0c00c, 0x0c00d, 0x0c00e, 0x0c00f, 0x0c20d, 0x0c40d, 0x0c80d, 0x0c80f,
        0x0ca0d, 0x0cc0d, 0x0cc0f, 0x0d00d, 0x0d00f, 0x0e00d, 0x0e00f, 0x1000c, 0x1000d, 0x1000e,
        0x1000f, 0x1080d, 0x10a0d, 0x10c0d, 0x10c0f, 0x1100d, 0x1100f, 0x1200d, 0x1400c, 0x1400d,
        0x1400e, 0x1400f, 0x1480d, 0x14a0d, 0x14c0d, 0x14c0f, 0x1500d, 0x1500f, 0x1600d, 0x1800c,
        0x1800d, 0x1800f, 0x1900d, 0x1900f,
    };
    const char *setting = getenv("GTASA_PORT_SHADER_PREBUILD");
    if (setting && !atoi(setting)) return;
    for (uint32_t flags : usual) rwvkSend(RWVK_PREPARE_MESH, flags);
}
