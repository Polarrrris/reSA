#include "mesh_pipe.h"
#include "render_state.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

namespace {
RwUInt32 Primitive(RwUInt32 flags)
{
    switch (flags & rpMESHHEADERPRIMMASK) {
    case 0: return rwPRIMTYPETRILIST;
    case rpMESHHEADERTRISTRIP: return rwPRIMTYPETRISTRIP;
    case rpMESHHEADERTRIFAN: return rwPRIMTYPETRIFAN;
    case rpMESHHEADERLINELIST: return rwPRIMTYPELINELIST;
    case rpMESHHEADERPOLYLINE: return rwPRIMTYPEPOLYLINE;
    default: return 0; // Point lists aren't drawn.
    }
}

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

RwLinkList built = {{&built.link, &built.link}};

void Destroy(RwResEntry *entry)
{
    rwLinkListRemoveLLLink(&entry->link);
    for (PortMesh &mesh : PortMeshes(entry)) {
        PortDeleteGeometry(mesh.geometry);
        if (mesh.indexData) RwFree(mesh.indexData);
    }
    *entry->ownerRef = NULL;
    RwFree(entry);
}

RwBool CopyIndices(PortMesh &mesh, const RpMesh &from)
{
    const RwUInt32 count = from.numIndices;
    if (!count) return TRUE;
    mesh.indexData = static_cast<RwUInt16 *>(RwMalloc(count * sizeof(RwUInt16), rwID_WORLDPIPEMODULE | rwMEMHINTDUR_EVENT));
    if (!mesh.indexData) return FALSE;
    RwUInt32 low = UINT16_MAX, high = 0;
    for (RwUInt32 i = 0; i < count; ++i) {
        const RwUInt32 index = from.indices[i];
        if (index < low) low = index;
        if (index > high) high = index;
    }
    mesh.numIndices = count;
    mesh.minVertexIdx = low;
    mesh.numVertices = high - low + 1;
    for (RwUInt32 i = 0; i < count; ++i) mesh.indexData[i] = RwUInt16(from.indices[i] - low);
    return TRUE;
}

RwResEntry *Build(const PortMeshPipe *pipe, RpAtomic *atomic, void *owner, RwResEntry **slot)
{
    const RpMeshHeader *header = atomic->geometry->mesh;
    typedef PortMeshes::Record Record;
    const size_t bytes = sizeof(Record) + header->numMeshes * sizeof(PortMesh);
    Record *record = static_cast<Record *>(RwMalloc(bytes, rwID_WORLDPIPEMODULE | rwMEMHINTDUR_EVENT));
    if (!record) return NULL;
    memset(record, 0, bytes);
    RwResEntry *entry = *slot = &record->entry;
    entry->owner = owner;
    entry->ownerRef = slot;
    entry->destroyNotify = Destroy;
    rwLinkListAddLLLink(&built, &entry->link);
    record->serialNumber = header->serialNum;
    record->numMeshes = header->numMeshes;
    const RpMesh *from = reinterpret_cast<const RpMesh *>(reinterpret_cast<const RwUInt8 *>(header + 1) +
                                                          header->firstMeshOffset);
    RwUInt32 first = 0;
    for (PortMesh &mesh : PortMeshes(entry)) {
        mesh.primType = Primitive(header->flags);
        mesh.material = from->material;
        if (header->flags & rpMESHHEADERUNINDEXED) {
            mesh.minVertexIdx = first;
            mesh.numVertices = from->numIndices;
            first += from->numIndices;
        } else if (!CopyIndices(mesh, *from)) return Destroy(entry), static_cast<RwResEntry *>(NULL);
        if (!pipe->instance(atomic, &mesh, FALSE)) return Destroy(entry), static_cast<RwResEntry *>(NULL);
        ++from;
    }
    return entry;
}

// The atomic's meshes, new or as they last were, with what was locked since built again.
RwResEntry *Prepare(const PortMeshPipe *pipe, RpAtomic *atomic)
{
    RpGeometry *geometry = atomic->geometry;
    const bool shared = geometry->numMorphTargets == 1;
    RwResEntry **slot = shared ? &geometry->repEntry : &atomic->repEntry;
    if (RwResEntry *entry = *slot) {
        const PortMeshes::Record *record = reinterpret_cast<PortMeshes::Record *>(entry);
        if (record->serialNumber == geometry->mesh->serialNum && record->numMeshes == geometry->mesh->numMeshes) {
            if (geometry->lockedSinceLastInst)
                for (PortMesh &mesh : PortMeshes(entry))
                    if (!pipe->instance(atomic, &mesh, TRUE)) return NULL;
            geometry->lockedSinceLastInst = 0;
            return entry;
        }
        entry->destroyNotify(entry);
    }
    RwResEntry *entry = Build(pipe, atomic, shared ? static_cast<void *>(geometry) : atomic, slot);
    if (entry) geometry->lockedSinceLastInst = 0;
    return entry;
}

bool Empty(const RpGeometry *geometry) { return geometry->numVertices <= 0 || !geometry->mesh->numMeshes; }

void InstancePipe(RxPipeline *pipe, RpAtomic *atomic)
{
    if (!Empty(atomic->geometry)) Prepare(reinterpret_cast<PortMeshPipe *>(pipe), atomic);
}

void RenderPipe(RxPipeline *self, RpAtomic *atomic)
{
    const PortMeshPipe *pipe = reinterpret_cast<PortMeshPipe *>(self);
    const RpGeometry *geometry = atomic->geometry;
    if (Empty(geometry)) return;
    RwResEntry *entry = Prepare(pipe, atomic);
    if (!entry || (pipe->pose && !pipe->pose(atomic))) return;
    PortLightAtomic(atomic);
    PortSetWorld(RwFrameGetLTM(RpAtomicGetFrame(atomic)));
    pipe->render(entry, atomic, rpATOMIC, RpGeometryGetFlags(geometry));
    PortSetWorld(NULL);
    portDraw.lighting = false;
}

RwBool Instance(const RpAtomic *atomic, PortMesh *mesh, RwBool again)
{
    return PortInstanceAtomic(atomic, mesh, again, PORT_NO_SECOND);
}

void Render(RwResEntry *entry, void *, RwUInt8, RwUInt32 flags)
{
    for (const PortMesh &mesh : PortMeshes(entry)) PortRenderMesh(&mesh, flags, true);
}
} // namespace

PortMeshPipe PortMakeMeshPipe(RwUInt32 pluginId, RwUInt32 pluginData)
{
    PortMeshPipe made = {};
    made.pipe.pluginId = pluginId;
    made.pipe.pluginData = pluginData;
    made.pipe.instance = InstancePipe;
    made.pipe.render = RenderPipe;
    made.instance = Instance;
    made.render = Render;
    return made;
}

RxPipeline *PortDefaultPipe()
{
    static PortMeshPipe pipe = PortMakeMeshPipe(0, 0);
    return &pipe.pipe;
}

// Always the whole vertex, whichever parts were locked: the array is a new one.
RwBool PortInstanceAtomic(const RpAtomic *atomic, PortMesh *mesh, RwBool again, PortSecondCoordinates second,
                          unsigned extra, PortFillVertices fill)
{
    const RpGeometry *geometry = RpAtomicGetGeometry(atomic);
    const RwUInt32 flags = RpGeometryGetFlags(geometry);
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
    PortDeleteGeometry(mesh->geometry);
    mesh->geometry = PortCreateGeometry(out, count, mesh->indexData, mesh->numIndices, layout, again && !fill);
    return TRUE;
}

void PortReleaseMeshes()
{
    while (!rwLinkListEmpty(&built)) Destroy(rwLLLinkGetData(rwLinkListGetFirstLLLink(&built), RwResEntry, link));
}

void PortDrawMesh(const PortMesh *mesh) { PortDrawGeometry(mesh->geometry, mesh->primType); }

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
