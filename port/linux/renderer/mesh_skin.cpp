// Skinned atomics: the default instance with bone weights and indices, and the pose as a palette.
#include "mesh_pipe.h"
#include "skin_backend.h"
#include "skin_pose.h"
#include <rphanim.h>
#include <rpskin.h>
#include <string.h>

namespace {
enum { SMALL = 8, LARGE = 12 }; // Bytes per vertex: four 8-bit or 16-bit weights, and four bones.
RxOpenGLAllInOneReinstanceCallBack defaultReinstance;

RpSkin *Skin(const RpAtomic *atomic) { return RpSkinGeometryGetSkin(RpAtomicGetGeometry(atomic)); }

// Without a fourth weight that matters, three of 8 bits do.
bool FourWeights(const RpSkin *skin, const PortMesh *mesh)
{
    if (LibrwSkinWeightCount(skin) != 4) return false;
    const RwMatrixWeights *weights = RpSkinGetVertexBoneWeights(const_cast<RpSkin *>(skin)) + mesh->minVertexIdx;
    for (RwUInt32 i = 0; i < mesh->numVertices; ++i)
        if (weights[i].w3 >= 0.07f) return true;
    return false;
}

void Fill(const RpAtomic *atomic, const PortMesh *mesh, unsigned char *out, RwvkMeshLayout &layout)
{
    RpSkin *skin = Skin(atomic);
    const RwMatrixWeights *weights = RpSkinGetVertexBoneWeights(skin) + mesh->minVertexIdx;
    const RwUInt32 *bones = RpSkinGetVertexBoneIndices(skin) + mesh->minVertexIdx;
    const bool four = FourWeights(skin, mesh);
    const size_t size = four ? LARGE : SMALL, at = layout.stride - size;
    PortSetInput(layout, RWVK_IN_WEIGHTS, four ? VK_FORMAT_R16G16B16A16_UNORM : VK_FORMAT_R8G8B8A8_UNORM, at);
    PortSetInput(layout, RWVK_IN_BONES, VK_FORMAT_R8G8B8A8_UINT, at + size - 4);
    for (RwUInt32 i = 0; i < mesh->numVertices; ++i, out += layout.stride) {
        const RwMatrixWeights &w = weights[i];
        if (four) {
            const RwUInt16 packed[4] = {RwUInt16(w.w0 * 65535), RwUInt16(w.w1 * 65535), RwUInt16(w.w2 * 65535),
                                        RwUInt16(w.w3 * 65535)};
            memcpy(out, packed, sizeof(packed));
        } else {
            const RwReal scale = w.w3 != 0 ? 255 / (w.w0 + w.w1 + w.w2) : 255;
            const RwUInt8 packed[4] = {RwUInt8(w.w0 * scale), RwUInt8(w.w1 * scale), RwUInt8(w.w2 * scale), 0};
            memcpy(out, packed, sizeof(packed));
        }
        const RwUInt32 b = bones[i];
        const RwUInt8 packed[4] = {RwUInt8(b), RwUInt8(b >> 8), RwUInt8(b >> 16), RwUInt8(b >> 24)};
        memcpy(out + size - 4, packed, sizeof(packed));
    }
}

RwBool Pose(const RpAtomic *atomic)
{
    const RpHAnimHierarchy *hierarchy = RpSkinAtomicGetHAnimHierarchy(atomic);
    if (!hierarchy) return TRUE;
    const RwMatrix *bones = LibrwSkinPose(atomic, Skin(atomic), hierarchy, FALSE);
    if (!bones || hierarchy->numNodes > RwInt32(RWVK_MESH_BONES)) return FALSE;
    static float rows[RWVK_MESH_BONE_ROWS][4];
    for (int i = 0; i < hierarchy->numNodes; ++i) {
        const RwMatrix &m = bones[i];
        const float bone[3][4] = {{m.right.x, m.up.x, m.at.x, m.pos.x}, {m.right.y, m.up.y, m.at.y, m.pos.y},
                                  {m.right.z, m.up.z, m.at.z, m.pos.z}};
        memcpy(rows[i * 3], bone, sizeof(bone));
    }
    PortSetBones(rows, hierarchy->numNodes);
    return TRUE;
}

RwBool Instance(void *object, PortMesh *mesh, const RwBool, const RwBool again)
{
    const RpAtomic *atomic = static_cast<const RpAtomic *>(object);
    const RpSkin *skin = Skin(atomic);
    if (!skin) return PortInstanceAtomic(atomic, mesh, again, PORT_NO_SECOND);
    return PortInstanceAtomic(atomic, mesh, again, PORT_NO_SECOND, FourWeights(skin, mesh) ? LARGE : SMALL, Fill) &&
           (again || Pose(atomic));
}

RwBool Reinstance(void *object, RwResEntry *entry, const RpMeshHeader *header, const RwBool arrays,
                  RxOpenGLAllInOneInstanceCallBack instance)
{
    const RpAtomic *atomic = static_cast<const RpAtomic *>(object);
    return defaultReinstance(object, entry, header, arrays, instance) && (!Skin(atomic) || Pose(atomic));
}
} // namespace

extern "C" RwBool PortConfigureSkinNode(RxPipelineNode *node)
{
    if (!node) return FALSE;
    PortMeshNode *data = PortNodeData(node);
    data->instanceCB = Instance;
    if (data->reinstanceCB != Reinstance) defaultReinstance = data->reinstanceCB;
    data->reinstanceCB = Reinstance;
    return defaultReinstance != NULL;
}
