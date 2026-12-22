#include "skin_pose.h"
#include "RenderWare/plugin/skin2/skin.h"
#include <string.h>

RwUInt32 LibrwSkinWeightCount(const RpSkin *skin)
{
    return skin ? skin->vertexMaps.maxWeights : 0;
}

const RwMatrix *LibrwSkinPose(const RpAtomic *atomic, const RpSkin *skin,
                             const RpHAnimHierarchy *h, RwBool worldSpace)
{
    RwMatrix *out = _rpSkinGetAlignedMatrixCache();
    if (!out || !skin || !skin->boneData.invBoneToSkinMat || !h || h->numNodes <= 0 ||
        h->numNodes > rpSKINMAXBONES || (RwUInt32)h->numNodes > skin->boneData.numBones) return NULL;

    /* A frame-only hierarchy supplies world LTMs even when the local flag is set. */
    RwBool frames = h->flags & rpHANIMHIERARCHYNOMATRICES;
    RwBool local = !frames && (h->flags & rpHANIMHIERARCHYLOCALSPACEMATRICES);
    if (frames) {
        if (!h->pNodeInfo) return NULL;
        for (int i = 0; i < h->numNodes; ++i) {
            RwFrame *node = h->pNodeInfo[i].pFrame;
            if (!node || !node->root) return NULL;
        }
    } else if (!h->pMatrixArray) return NULL;

    RwMatrix inverse;
    const RwMatrix *convert = NULL;
    if (local == !!worldSpace) {
        RwFrame *frame = atomic ? RpAtomicGetFrame(atomic) : NULL;
        if (!frame || !frame->root) return NULL;
        const RwMatrix *ltm = RwFrameGetLTM(frame);
        convert = local ? ltm : RwMatrixInvert(&inverse, ltm);
    }
    /* Hierarchy and frame number alone do not identify the skin bind pose
     * or the atomic's LTM. Reuse storage, never another draw's contents. */
    for (int i = 0; i < h->numNodes; ++i) {
        const RwMatrix *node = frames ? RwFrameGetLTM(h->pNodeInfo[i].pFrame) : &h->pMatrixArray[i];
        RwMatrix tmp;
        RwMatrixMultiply(convert ? &tmp : out+i, skin->boneData.invBoneToSkinMat+i, node);
        if (convert) RwMatrixMultiply(out+i, &tmp, convert);
        if (!worldSpace) out[i].flags = 0;
    }
    return out;
}

static RwV3d transform(const RwMatrix *m, RwV3d v, RwBool point)
{
    RwV3d result = {
        m->right.x*v.x + m->up.x*v.y + m->at.x*v.z,
        m->right.y*v.x + m->up.y*v.y + m->at.y*v.z,
        m->right.z*v.x + m->up.z*v.y + m->at.z*v.z
    };
    if (point) {
        result.x += m->pos.x;
        result.y += m->pos.y;
        result.z += m->pos.z;
    }
    return result;
}

static void contribute(RwV3d *sum, RwV3d v, RwReal w, RwBool first)
{
    RwV3d term = {v.x*w, v.y*w, v.z*w};
    if (first) *sum = term;
    else {
        sum->x += term.x;
        sum->y += term.y;
        sum->z += term.z;
    }
}

RwBool LibrwSkinBlend(RwUInt32 count, const RwMatrixWeights *weights, const RwUInt32 *indices,
                      const RwMatrix *palette, RwUInt32 bones, RwUInt8 *positions, const RwV3d *vertices,
                      RwUInt8 *normals, const RwV3d *directions, RwUInt32 stride)
{
    if (!count) return TRUE;
    if (!weights || !indices || !palette || !bones || bones > rpSKINMAXBONES || !positions || !vertices ||
        (directions && !normals) || stride < sizeof(RwV3d)) return FALSE;
    for (RwUInt32 i = 0; i < count; ++i) {
        const RwMatrixWeights *w = &weights[i];
        const RwReal lanes[] = {w->w0, w->w1, w->w2, w->w3};
        RwV3d p, n;
        unsigned j = 0;
        for (; j < 4; ++j) {
            /* Match RWMBR's signed bit test and contiguous positive prefix. */
            RwInt32 bits;
            memcpy(&bits, &lanes[j], sizeof(bits));
            if (bits <= 0) break;
            unsigned k = (indices[i] >> (8*j)) & 255;
            if (k >= bones) return FALSE;
            contribute(&p, transform(palette+k, vertices[i], TRUE), lanes[j], !j);
            if (directions) contribute(&n, transform(palette+k, directions[i], FALSE), lanes[j], !j);
        }
        if (!j) continue;
        size_t offset = (size_t)i * stride;
        memcpy(positions + offset, &p, sizeof(p));
        if (directions) memcpy(normals + offset, &n, sizeof(n));
    }
    return TRUE;
}
