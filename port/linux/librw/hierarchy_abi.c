#include "hierarchy_abi.h"
#include <stdint.h>

static RwLinkList *hierarchyDirty;
static RpHAnimHierarchy *hierarchyRecord(void)
{ return RwMalloc(sizeof(RpHAnimHierarchy), rwMEMHINTDUR_EVENT | rwID_HANIMPLUGIN); }
static void hierarchyRelease(void *p) { RwFree(p); }
static void *hierarchyStorage(RwUInt32 bytes)
{ return RwMalloc(bytes, rwMEMHINTDUR_EVENT | rwID_HANIMPLUGIN); }
void LibrwBindHierarchies(const LibrwHierarchyHost *host)
{
    hierarchyDirty = host ? host->dirty : NULL;
}

HIERARCHY_ABI RpHAnimHierarchy *RpHAnimHierarchyDestroy(RpHAnimHierarchy *h)
{
    if (!h) return NULL;
    if (h->parentFrame && RpHAnimFrameGetHierarchy(h->parentFrame) == h)
        RpHAnimFrameSetHierarchy(h->parentFrame, NULL);
    if (!(h->flags & rpHANIMHIERARCHYSUBHIERARCHY)) {
        if (h->pMatrixArrayUnaligned) hierarchyRelease(h->pMatrixArrayUnaligned);
        if (h->pNodeInfo) hierarchyRelease(h->pNodeInfo);
    }
    if (h->currentAnim) RtAnimInterpolatorDestroy(h->currentAnim);
    hierarchyRelease(h);
    return NULL;
}

HIERARCHY_ABI RpHAnimHierarchy *RpHAnimHierarchyCreate(RwInt32 n, RwUInt32 *flags, RwInt32 *ids,
                                                       RpHAnimHierarchyFlag mode, RwInt32 stride)
{
    if (n <= 0 || (mode & rpHANIMHIERARCHYSUBHIERARCHY) ||
        (size_t)n > (UINT32_MAX - 15) / sizeof(RwMatrix) || (size_t)n > UINT32_MAX / sizeof(RpHAnimNodeInfo))
        return NULL;
    RpHAnimHierarchy *h = hierarchyRecord();
    if (!h) return NULL;
    *h = (RpHAnimHierarchy){.numNodes = n, .flags = mode, .parentHierarchy = h};
    h->currentAnim = RtAnimInterpolatorCreate(n, stride);
    if (!h->currentAnim) return RpHAnimHierarchyDestroy(h);
    if (!(mode & rpHANIMHIERARCHYNOMATRICES)) {
        void *raw = hierarchyStorage(n * sizeof(RwMatrix) + 15);
        if (!raw) return RpHAnimHierarchyDestroy(h);
        h->pMatrixArrayUnaligned = raw;
        h->pMatrixArray = (RwMatrix *)(((uintptr_t)raw + 15) & ~(uintptr_t)15);
    }
    h->pNodeInfo = hierarchyStorage(n * sizeof(*h->pNodeInfo));
    if (!h->pNodeInfo) return RpHAnimHierarchyDestroy(h);
    for (int i = 0; i < n; ++i)
        h->pNodeInfo[i] = (RpHAnimNodeInfo){.nodeID = ids ? ids[i] : 0, .nodeIndex = i,
                                            .flags = flags ? flags[i] : 0};
    return h;
}

HIERARCHY_ABI RpHAnimHierarchy *RpHAnimHierarchyCreateFromHierarchy(RpHAnimHierarchy *src,
                                                                    RpHAnimHierarchyFlag mode, RwInt32 stride)
{
    if (!src || !src->pNodeInfo) return NULL;
    RpHAnimHierarchy *h = RpHAnimHierarchyCreate(src->numNodes, NULL, NULL, mode, stride);
    if (!h) return NULL;
    for (int i = 0; i < h->numNodes; ++i) {
        h->pNodeInfo[i] = src->pNodeInfo[i];
        h->pNodeInfo[i].pFrame = NULL;
    }
    return h;
}

/* Reading a dirty parent must not consume pending object notifications. */
static RwMatrix ancestor(RwFrame *frame)
{
    RwMatrix result = {0};
    RwFrame *p = frame ? RwFrameGetParent(frame) : NULL;
    if (!p) { RwMatrixSetIdentityMacro(&result); }
    else if (!RwFrameDirty(p)) result = *RwFrameGetLTM(p);
    else {
        result = p->modelling;
        while ((p = RwFrameGetParent(p))) {
            RwMatrix previous = result;
            RwMatrixMultiply(&result, &previous, &p->modelling);
        }
    }
    return result;
}

HIERARCHY_ABI RwBool RpHAnimHierarchyUpdateMatrices(RpHAnimHierarchy *h)
{
    RtAnimInterpolator *anim = h ? h->currentAnim : NULL;
    if (!anim || !anim->keyFrameApplyCB || !h->pNodeInfo || h->numNodes <= 0 || h->numNodes > anim->numNodes ||
        anim->currentInterpKeyFrameSize <= 0 || anim->currentInterpKeyFrameSize > anim->maxInterpKeyFrameSize)
        return FALSE;
    RwBool store = !(h->flags & rpHANIMHIERARCHYNOMATRICES);
    RwBool local = store && (h->flags & rpHANIMHIERARCHYLOCALSPACEMATRICES);
    RwBool update = h->flags & rpHANIMHIERARCHYUPDATELTMS;
    RwBool sub = store && (h->flags & rpHANIMHIERARCHYSUBHIERARCHY) && h->rootParentOffset != -1;
    if ((store && !h->pMatrixArray) || (update && (!hierarchyDirty || !h->parentFrame))) return FALSE;
    if (sub && (!h->parentHierarchy || !h->parentHierarchy->pMatrixArray || h->rootParentOffset < 0 ||
                h->rootParentOffset >= h->parentHierarchy->numNodes)) return FALSE;

    /* Validate topology before touching the queue. A final POP terminates
     * the root; PUSH|POP leaves the current parent unchanged. */
    enum { depthLimit = 32 };
    RwMatrix stack[depthLimit];
    int depth = 0;
    for (int i = 0; i < h->numNodes; ++i) {
        int op = h->pNodeInfo[i].flags & (rpHANIMPUSHPARENTMATRIX | rpHANIMPOPPARENTMATRIX);
        if (op == rpHANIMPUSHPARENTMATRIX && ++depth > depthLimit) return FALSE;
        if (op == rpHANIMPOPPARENTMATRIX && --depth < 0 && i + 1 < h->numNodes) return FALSE;
    }
    RwMatrix world = {0}, parent = {0};
    if ((!local && !sub) || (local && update)) world = ancestor(sub ? h->parentHierarchy->parentFrame : h->parentFrame);
    if (sub) parent = h->parentHierarchy->pMatrixArray[h->rootParentOffset];
    else if (local) { RwMatrixSetIdentityMacro(&parent); }
    else parent = world;
    if (update) {
        RwFrame *root = h->parentFrame->root;
        if (!RwFrameDirty(root)) {
            rwLinkListAddLLLink(hierarchyDirty, &root->inDirtyListLink);
            root->object.privateFlags |= rwFRAMEPRIVATEHIERARCHYSYNCOBJ;
        }
    }
    depth = 0;
    for (int i = 0; i < h->numNodes; ++i) {
        RpHAnimNodeInfo *node = &h->pNodeInfo[i];
        RwMatrix model = {0}, result;
        anim->keyFrameApplyCB(&model, rtANIMGETINTERPFRAME(anim, (size_t)i));
        RwMatrixMultiply(&result, &model, &parent);
        if (store) h->pMatrixArray[i] = result;
        RwFrame *frame = node->pFrame;
        if (frame && (h->flags & rpHANIMHIERARCHYUPDATEMODELLINGMATRICES)) {
            frame->modelling = model;
            if (!update) RwFrameUpdateObjects(frame);
        }
        if (frame && update) {
            if (local) RwMatrixMultiply(&frame->ltm, &result, &world);
            else frame->ltm = result;
            frame->object.privateFlags &= ~rwFRAMEPRIVATESUBTREESYNCLTM;
            frame->object.privateFlags |= rwFRAMEPRIVATESUBTREESYNCOBJ;
        }
        switch (node->flags & (rpHANIMPUSHPARENTMATRIX | rpHANIMPOPPARENTMATRIX)) {
        case rpHANIMPUSHPARENTMATRIX: stack[depth++] = parent; parent = result; break;
        case rpHANIMPOPPARENTMATRIX: if (depth) parent = stack[--depth]; break;
        case 0: parent = result; break;
        }
    }
    return TRUE;
}
