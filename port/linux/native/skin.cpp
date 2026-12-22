// Skins: rw::Skin on the geometry, the hierarchy on the atomic, and the bones' matrices for a draw.
#include "native.h"
#include "../librw/skin_pose.h"
#include <rphanim.h>
#include <cstring>

NATIVE_TYPE(RpSkin, Skin)

NATIVE RwBool RpSkinPluginAttach(void)
{
    rw::registerSkinPlugin();
    return TRUE;
}
NATIVE RpSkin *RpSkinCreate(RwUInt32 vertices, RwUInt32 bones, RwMatrixWeights *weights, RwUInt32 *indices, RwMatrix *inverse)
{
    rw::Skin *s = rwNewT(rw::Skin, 1, rw::MEMDUR_EVENT | rwID_SKINPLUGIN);
    s->init(bones, bones, vertices);
    memcpy(s->inverseMatrices, inverse, bones * sizeof(RwMatrix));
    memcpy(s->indices, indices, vertices * sizeof(*indices));
    memcpy(s->weights, weights, vertices * sizeof(*weights));
    s->sortWeights(vertices);
    s->findNumWeights(vertices);
    s->findUsedBones(vertices);
    return game(s);
}
NATIVE RpSkin *RpSkinGeometryGetSkin(RpGeometry *g) { return game(rw::Skin::get(lib(g))); }
NATIVE RpGeometry *RpSkinGeometrySetSkin(RpGeometry *g, RpSkin *s)
{
    rw::Skin::set(lib(g), lib(s));
    return g;
}
NATIVE RwUInt32 RpSkinGetNumBones(RpSkin *s) { return lib(s)->numBones; }
NATIVE const RwMatrixWeights *RpSkinGetVertexBoneWeights(RpSkin *s) { return reinterpret_cast<RwMatrixWeights *>(lib(s)->weights); }
NATIVE const RwUInt32 *RpSkinGetVertexBoneIndices(RpSkin *s) { return reinterpret_cast<RwUInt32 *>(lib(s)->indices); }
NATIVE const RwMatrix *RpSkinGetSkinToBoneMatrices(RpSkin *s) { return reinterpret_cast<RwMatrix *>(lib(s)->inverseMatrices); }
NATIVE RwUInt32 LibrwSkinWeightCount(const RpSkin *s) { return lib(s)->numWeights; }

NATIVE RpAtomic *RpSkinAtomicSetType(RpAtomic *a, RpSkinType type)
{
    rw::Skin::setPipeline(lib(a), type);
    return a;
}
NATIVE RpAtomic *RpSkinAtomicSetHAnimHierarchy(RpAtomic *a, RpHAnimHierarchy *h)
{
    rw::Skin::setHierarchy(lib(a), lib(h));
    return a;
}
NATIVE RpHAnimHierarchy *RpSkinAtomicGetHAnimHierarchy(const RpAtomic *a)
{
    return game(rw::Skin::getHierarchy(const_cast<rw::Atomic *>(lib(a))));
}

// From the skin's space to the atomic's, valid until the next call.
NATIVE const RwMatrix *LibrwSkinPose(const RpAtomic *atomic, const RpSkin *skin, const RpHAnimHierarchy *hierarchy)
{
    static rw::Matrix out[LIBRW_POSE_BONES];
    const rw::HAnimHierarchy *h = lib(hierarchy);
    const rw::Matrix *inverse = reinterpret_cast<const rw::Matrix *>(lib(skin)->inverseMatrices);
    if (h->numNodes > LIBRW_POSE_BONES || h->numNodes > lib(skin)->numBones) return NULL;
    // A hierarchy without matrices of its own has them in its frames, in the world.
    const bool frames = h->flags & rw::HAnimHierarchy::NOMATRICES;
    const bool local = !frames && h->flags & rw::HAnimHierarchy::LOCALSPACEMATRICES;
    rw::Matrix toAtomic, bone;
    if (!local) rw::Matrix::invert(&toAtomic, lib(atomic)->getFrame()->getLTM());
    for (int i = 0; i < h->numNodes; ++i) {
        const rw::Matrix *node = frames ? h->nodeInfo[i].frame->getLTM() : &h->matrices[i];
        rw::Matrix::mult(local ? &out[i] : &bone, &inverse[i], node);
        if (!local) rw::Matrix::mult(&out[i], &bone, &toAtomic);
    }
    return game(out);
}
