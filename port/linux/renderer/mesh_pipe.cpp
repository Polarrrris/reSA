#include "mesh_pipe.h"
#include "mesh_entry.h"
#include "render_state.h"
#include <stdlib.h>
#include <string.h>

namespace {
// Point lists aren't drawn.
const RwUInt32 primitives[] = {0, rwPRIMTYPELINELIST, rwPRIMTYPEPOLYLINE, rwPRIMTYPETRILIST, rwPRIMTYPETRISTRIP,
                               rwPRIMTYPETRIFAN, 0};

PortGeometry *Geometry(u_native ref) { return reinterpret_cast<PortGeometry *>(ref); }
void DeleteArray(u_native ref) { PortDeleteGeometry(Geometry(ref)); }
void DestroyEntry(RwResEntry *entry) { LibrwMeshDestroy(entry, DeleteArray); }

template <class T> void Copy(unsigned char *out, unsigned stride, unsigned count, const T *in)
{
    for (unsigned i = 0; i < count; ++i, out += stride) memcpy(out, in + i, sizeof(T));
}

void Blend(unsigned char *out, unsigned stride, unsigned count, const RwV3d *a, const RwV3d *b, RwReal t)
{
    for (unsigned i = 0; i < count; ++i, out += stride) {
        const RwV3d v = {a[i].x + t * (b[i].x - a[i].x), a[i].y + t * (b[i].y - a[i].y), a[i].z + t * (b[i].z - a[i].z)};
        memcpy(out, &v, sizeof(v));
    }
}

RwBool Translucent(const RwRGBA *colors, unsigned count)
{
    RwUInt8 alpha = 255;
    for (unsigned i = 0; i < count; ++i) alpha &= colors[i].alpha;
    return alpha != 255;
}

// Position, normal, colour and texture coordinates, in this order.
struct Offsets { unsigned normal, color, coordinates, stride; };
Offsets Lay(RwvkMeshLayout &layout, bool normals, bool colors, unsigned sets)
{
    Offsets at;
    at.normal = sizeof(RwV3d);
    at.color = at.normal + (normals ? sizeof(RwV3d) : 0);
    at.coordinates = at.color + (colors ? sizeof(RwRGBA) : 0);
    at.stride = at.coordinates + sets * sizeof(RwTexCoords);
    PortSetInput(layout, RWVK_IN_POSITION, VK_FORMAT_R32G32B32_SFLOAT, 0);
    if (normals) PortSetInput(layout, RWVK_IN_NORMAL, VK_FORMAT_R32G32B32_SFLOAT, at.normal);
    if (colors) PortSetInput(layout, RWVK_IN_COLOR, VK_FORMAT_R8G8B8A8_UNORM, at.color);
    if (sets) PortSetInput(layout, RWVK_IN_TEXCOORD0, VK_FORMAT_R32G32_SFLOAT, at.coordinates);
    return at;
}

void Store(PortMesh *mesh, void *vertices, const RwvkMeshLayout &layout, bool dynamic)
{
    PortDeleteGeometry(Geometry(mesh->emuArrayRef));
    mesh->vertexStride = layout.stride;
    mesh->vertexDataSize = layout.stride * mesh->numVertices;
    mesh->emuArrayRef = reinterpret_cast<u_native>(
        PortCreateGeometry(vertices, mesh->numVertices, mesh->indexData, mesh->numIndices, layout, dynamic));
}

RwBool InstanceAtomic(void *object, PortMesh *mesh, const RwBool, const RwBool again)
{
    return PortInstanceAtomic(static_cast<const RpAtomic *>(object), mesh, again, PORT_NO_SECOND);
}

RwBool InstanceSector(void *object, PortMesh *mesh, const RwBool, const RwBool)
{
    const RpWorldSector *sector = static_cast<const RpWorldSector *>(object);
    const RwUInt32 flags = RpWorldGetFlags(static_cast<RpWorld *>(RWSRCGLOBAL(curWorld)));
    const bool normals = flags & rpWORLDNORMALS, colors = flags & rpWORLDPRELIT;
    const unsigned sets = flags & rpWORLDTEXTURED2 ? 2 : flags & rpWORLDTEXTURED ? 1 : 0;
    const unsigned first = mesh->minVertexIdx, count = mesh->numVertices;
    RwvkMeshLayout layout = {};
    const Offsets at = Lay(layout, normals, colors, sets);
    layout.stride = at.stride;
    unsigned char *out = static_cast<unsigned char *>(malloc(size_t(count) * at.stride));
    if (!out) return !count;
    Copy(out, at.stride, count, sector->vertices + first);
    if (normals)
        for (unsigned i = 0; i < count; ++i) {
            const RpVertexNormal &n = sector->normals[first + i];
            const RwV3d v = {n.x * (1.0f / 128), n.y * (1.0f / 128), n.z * (1.0f / 128)};
            memcpy(out + i * at.stride + at.normal, &v, sizeof(v));
        }
    mesh->vertexAlpha = FALSE;
    if (colors) {
        const RwRGBA *in = sector->preLitLum + first, m = mesh->material->color;
        mesh->vertexAlpha = Translucent(in, count);
        if (!(flags & rpWORLDMODULATEMATERIALCOLOR) || (m.red & m.green & m.blue & m.alpha) == 255)
            Copy(out + at.color, at.stride, count, in);
        else
            for (unsigned i = 0; i < count; ++i) {
                const RwRGBA v = {RwUInt8(in[i].red * (m.red + 1) >> 8), RwUInt8(in[i].green * (m.green + 1) >> 8),
                                  RwUInt8(in[i].blue * (m.blue + 1) >> 8), RwUInt8(in[i].alpha * (m.alpha + 1) >> 8)};
                memcpy(out + i * at.stride + at.color, &v, sizeof(v));
            }
    }
    for (unsigned s = 0; s < sets; ++s)
        Copy(out + at.coordinates + s * sizeof(RwTexCoords), at.stride, count, sector->texCoords[s] + first);
    mesh->vertexDesc = flags;
    Store(mesh, out, layout, false);
    return TRUE;
}

void Render(RwResEntry *entry, void *, const RwUInt8, const RwUInt32 flags)
{
    for (const PortMesh &mesh : PortMeshes(entry)) PortRenderMesh(&mesh, flags, true);
}

RwBool AtomicNode(RxPipelineNode *self, const RxPipelineNodeParam *params)
{
    RpAtomic *atomic = static_cast<RpAtomic *>(RxPipelineNodeParamGetData(params));
    RpGeometry *geometry = RpAtomicGetGeometry(atomic);
    if (geometry->numVertices <= 0 || !geometry->mesh->numMeshes) return TRUE;
    const PortMeshNode *node = PortNodeData(self);
    RwResEntry *entry = LibrwMeshAtomic(atomic, node, primitives, DestroyEntry);
    if (!entry) return FALSE;
    if (node->renderCB) {
        if (node->lightingCB) node->lightingCB(atomic);
        PortSetWorld(RwFrameGetLTM(RpAtomicGetFrame(atomic)));
        node->renderCB(entry, atomic, rpATOMIC, RpGeometryGetFlags(geometry));
        PortSetWorld(NULL);
    }
    portDraw.lighting = false;
    return TRUE;
}

RwBool SectorNode(RxPipelineNode *self, const RxPipelineNodeParam *params)
{
    RpWorldSector *sector = static_cast<RpWorldSector *>(RxPipelineNodeParamGetData(params));
    if (!sector->numVertices || !sector->mesh->numMeshes) return TRUE;
    const PortMeshNode *node = PortNodeData(self);
    RwResEntry *entry = LibrwMeshSector(sector, node, primitives, DestroyEntry);
    if (!entry) return FALSE;
    if (node->lightingCB) node->lightingCB(sector);
    if (node->renderCB)
        node->renderCB(entry, sector, rwSECTORATOMIC, RpWorldGetFlags(static_cast<RpWorld *>(RWSRCGLOBAL(curWorld))));
    portDraw.lighting = false;
    return TRUE;
}

RwBool InitAtomicNode(RxPipelineNode *node)
{
    *PortNodeData(node) = {FALSE, InstanceAtomic, LibrwMeshReinstance, PortLightAtomic, Render};
    return TRUE;
}

RwBool InitSectorNode(RxPipelineNode *node)
{
    *PortNodeData(node) = {FALSE, InstanceSector, NULL, PortLightSector, Render};
    return TRUE;
}

void Define(RxNodeDefinition &d, const char *name, RxNodeBodyFn body, RxPipelineNodeInitFn init)
{
    d.name = const_cast<RwChar *>(name);
    d.nodeMethods.nodeBody = body;
    d.nodeMethods.pipelineNodeInit = init;
    d.pipelineNodePrivateDataSize = sizeof(PortMeshNode);
    d.editable = rxNODEDEFCONST;
}
} // namespace

RxNodeDefinition *PortAtomicNode()
{
    static RxNodeDefinition node;
    if (!node.name) Define(node, "OpenGLAtomicAllInOne.csl", AtomicNode, InitAtomicNode);
    return &node;
}

RxNodeDefinition *PortSectorNode()
{
    static RxNodeDefinition node;
    if (!node.name) Define(node, "OpenGLWorldSectorAllInOne.csl", SectorNode, InitSectorNode);
    return &node;
}

// Always the whole vertex, whichever parts were locked: the array is a new one.
RwBool PortInstanceAtomic(const RpAtomic *atomic, PortMesh *mesh, RwBool again, PortSecondCoordinates second,
                          unsigned extra, PortFillVertices fill)
{
    const RpGeometry *geometry = RpAtomicGetGeometry(atomic);
    const RwUInt32 flags = RpGeometryGetFlags(geometry);
    mesh->vertexDesc = flags;
    // PC's files hold no native geometry.
    if ((again && !(geometry->lockedSinceLastInst & rpGEOMETRYLOCKALL)) || flags & rpGEOMETRYNATIVE) return TRUE;

    const RpInterpolator &morph = atomic->interpolator;
    const RpMorphTarget *from = geometry->morphTarget + morph.startMorphTarget;
    const RpMorphTarget *to = geometry->morphTarget + morph.endMorphTarget;
    const RwReal t = morph.recipTime * morph.position;
    const bool normals = flags & rpGEOMETRYNORMALS, colors = flags & rpGEOMETRYPRELIT;
    const unsigned sets = RpGeometryGetNumTexCoordSets(geometry);
    const unsigned first = mesh->minVertexIdx, count = mesh->numVertices;
    RwvkMeshLayout layout = {};
    const Offsets at = Lay(layout, normals, colors, sets);
    layout.stride = at.stride + extra;
    if (second != PORT_NO_SECOND && sets > (second == PORT_SECOND_SET ? 1 : 0))
        PortSetInput(layout, RWVK_IN_TEXCOORD1, VK_FORMAT_R32G32_SFLOAT,
                     at.coordinates + (sets > 1 ? sizeof(RwTexCoords) : 0));

    unsigned char *out = static_cast<unsigned char *>(malloc(size_t(count) * layout.stride));
    if (!out) return !count;
    if (from == to) {
        Copy(out, layout.stride, count, from->verts + first);
        if (normals) Copy(out + at.normal, layout.stride, count, from->normals + first);
    } else {
        Blend(out, layout.stride, count, from->verts + first, to->verts + first, t);
        if (normals) Blend(out + at.normal, layout.stride, count, from->normals + first, to->normals + first, t);
    }
    mesh->vertexAlpha = colors && Translucent(geometry->preLitLum + first, count);
    if (colors) Copy(out + at.color, layout.stride, count, geometry->preLitLum + first);
    for (unsigned s = 0; s < sets; ++s)
        Copy(out + at.coordinates + s * sizeof(RwTexCoords), layout.stride, count, geometry->texCoords[s] + first);
    if (fill) fill(atomic, mesh, out + at.stride, layout);
    // What was locked once usually is again (the day and night buildings' colours): keep it on this side. A skinned
    // mesh moves by its bones.
    Store(mesh, out, layout, again && !fill);
    return TRUE;
}

void PortDrawMesh(const PortMesh *mesh) { PortDrawGeometry(Geometry(mesh->emuArrayRef), mesh->primType); }

//  - vertex alpha (blending) from the vertices' or the material's, but off for an unlit mesh that isn't prelit in the
//    default callback, which draws it black with only its texture's alpha;
//  - unlit and prelit: the vertex colours, in the default callback times the material's under rxGEOMETRY_MODULATE.
void PortRenderMesh(const PortMesh *mesh, RwUInt32 flags, bool fixed)
{
    const RpMaterial *material = mesh->material;
    if (!material) return;
    const RwRGBA *color = RpMaterialGetColor(material);
    const bool prelit = flags & rxGEOMETRY_PRELIT, black = fixed && !portDraw.lighting && !prelit;
    PortSetState(rwRENDERSTATEVERTEXALPHAENABLE, !black && (mesh->vertexAlpha || color->alpha != 255));
    if (portDraw.lighting) PortSetSurface(material, flags);
    const bool tinted = (color->red & color->green & color->blue & color->alpha) != 255;
    const bool times = fixed && !portDraw.lighting && prelit && flags & rxGEOMETRY_MODULATE && tinted;
    PortSetMaterialColor(times ? color : NULL);
    PortBindTexture(flags & (rpGEOMETRYTEXTURED | rpGEOMETRYTEXTURED2) ? material->texture : NULL);
    PortDrawMesh(mesh);
    PortSetMaterialColor(NULL);
}
