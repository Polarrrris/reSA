#include "hanim_reader.h"
#include "attach_abi.h"
#include "registry.h"
#include "hierarchy_abi.h"
#include "plugins_abi.h"
#include "RenderWare/src/baframe.h"
#include <stdint.h>
#include <string.h>
#define FRAMEEXT(frame) RWPLUGINOFFSET(RpHAnimFrameExtension, frame, RpHAnimAtomicGlobals.engineOffset)
#define FRAMEEXTCONST(frame) RWPLUGINOFFSETCONST(RpHAnimFrameExtension, frame, RpHAnimAtomicGlobals.engineOffset)
#define rpHANIMMAXSTACKDEPTH 32
__attribute__((visibility("default"))) RpHAnimAtomicGlobalVars RpHAnimAtomicGlobals;
static LibrwHAnimObserver observer;
void LibrwObserveHAnim(LibrwHAnimObserver callback) { observer = callback; }
static void *HAnimOpen(void *, RwInt32, RwInt32);
static void *HAnimClose(void *, RwInt32, RwInt32);
static void *HAnimConstructor(void *, RwInt32, RwInt32);
static void *HAnimDestructor(void *, RwInt32, RwInt32);
static void *HAnimCopy(void *, const void *, RwInt32, RwInt32);
static RwStream *HAnimRead(RwStream *, RwInt32, void *, RwInt32, RwInt32);
static RwStream *HAnimWrite(RwStream *, RwInt32, const void *, RwInt32, RwInt32);
static RwInt32 HAnimSize(const void *, RwInt32, RwInt32);

__attribute__((visibility("default"))) void RpHAnimHierarchySetFreeListCreateParams(RwInt32 blockSize, RwInt32 prealloc)
{ (void)blockSize; (void)prealloc; }

__attribute__((visibility("default"))) void PortDescribeHAnim(void)
{
    const LibrwModulePlan plan = {
        .engine = {{0, rwID_HANIMPLUGIN, HAnimOpen, HAnimClose}},
        .extensions = {{LibrwRwFrameRegistry(), sizeof(RpHAnimFrameExtension), &RpHAnimAtomicGlobals.engineOffset,
                        HAnimConstructor, HAnimDestructor, HAnimCopy, HAnimRead, HAnimWrite, HAnimSize}},
    };
    LibrwDescribeModule(LIBRW_HANIM_MODULE, &plan);
}

static void *HAnimOpen(void *instance, RwInt32 offset, RwInt32 size)
{
    RtAnimInterpolatorInfo interpInfo;

    interpInfo.typeID = rpHANIMSTDKEYFRAMETYPEID;
    interpInfo.interpKeyFrameSize = sizeof(RpHAnimInterpFrame);
    interpInfo.animKeyFrameSize = sizeof(RpHAnimKeyFrame);
    interpInfo.keyFrameApplyCB = RpHAnimKeyFrameApply;
    interpInfo.keyFrameBlendCB = RpHAnimKeyFrameBlend;
    interpInfo.keyFrameInterpolateCB = RpHAnimKeyFrameInterpolate;
    interpInfo.keyFrameAddCB = RpHAnimKeyFrameAdd;
    interpInfo.keyFrameMulRecipCB = RpHAnimKeyFrameMulRecip;
    interpInfo.keyFrameStreamReadCB = RpHAnimKeyFrameStreamRead;
    interpInfo.keyFrameStreamWriteCB = RpHAnimKeyFrameStreamWrite;
    interpInfo.keyFrameStreamGetSizeCB = RpHAnimKeyFrameStreamGetSize;
    interpInfo.customDataSize = 0;

    if (!RtAnimRegisterInterpolationScheme(&interpInfo)) return NULL;
    if (instance) {
        const LibrwHierarchyHost host = {NULL, NULL, NULL, NULL,
                                         &RWSRCGLOBAL(dirtyFrameList)};
        LibrwBindHierarchies(&host);
    }

    return instance;
}

static void *HAnimClose(void *instance, RwInt32 offset, RwInt32 size)
{
    LibrwBindHierarchies(NULL);
    return instance;
}

static void *HAnimConstructor(void *object, RwInt32 offset, RwInt32 size)
{
    RpHAnimFrameExtension *frameExt = FRAMEEXT(object);

    frameExt->hierarchy = NULL;
    frameExt->id = -1;

    return object;
}

static void *HAnimDestructor(void *object, RwInt32 offset, RwInt32 size)
{
    RpHAnimFrameExtension *frameExt = FRAMEEXT(object);

    if (frameExt->hierarchy)
    {
        RpHAnimHierarchy *pHierarchy = frameExt->hierarchy;
        RwInt32 frameNum;

        for (frameNum = 0; frameNum < pHierarchy->numNodes; frameNum++)
            pHierarchy->pNodeInfo[frameNum].pFrame = NULL;

        if (pHierarchy->parentFrame == object)
            RpHAnimHierarchyDestroy(pHierarchy);

        frameExt->hierarchy = NULL;
    }

    frameExt->id = -1;

    return object;
}

static void *HAnimCopy(void *dstObject, const void *srcObject, RwInt32 offset, RwInt32 size)
{
    const RpHAnimFrameExtension *srcFrameExt;
    RpHAnimFrameExtension *dstFrameExt;
    RpHAnimHierarchy *srcHierarchy;

    srcFrameExt = FRAMEEXTCONST(srcObject);
    dstFrameExt = FRAMEEXT(dstObject);

    dstFrameExt->id = srcFrameExt->id;

    srcHierarchy = srcFrameExt->hierarchy;

    if (srcHierarchy && !(srcHierarchy->flags & rpHANIMHIERARCHYSUBHIERARCHY))
    {
        RpHAnimHierarchy *dstHierarchy;
        RwInt32 i;

        dstHierarchy = RpHAnimHierarchyCreate(srcHierarchy->numNodes, NULL, NULL,
                                              (RpHAnimHierarchyFlag)srcHierarchy->flags,
                                              srcHierarchy->currentAnim->maxInterpKeyFrameSize);

        if (!dstHierarchy) return NULL;
        for (i = 0; i < dstHierarchy->numNodes; i++)
        {
            dstHierarchy->pNodeInfo[i].pFrame = NULL;
            dstHierarchy->pNodeInfo[i].flags = srcHierarchy->pNodeInfo[i].flags;
            dstHierarchy->pNodeInfo[i].nodeIndex = srcHierarchy->pNodeInfo[i].nodeIndex;
            dstHierarchy->pNodeInfo[i].nodeID = srcHierarchy->pNodeInfo[i].nodeID;
        }

        dstFrameExt->hierarchy = dstHierarchy;
        dstHierarchy->parentFrame = (RwFrame *)dstObject;
    }

    return dstObject;
}

static RwStream *HAnimWrite(RwStream *stream, RwInt32 binaryLength, const void *object, RwInt32 offsetInObject,
                            RwInt32 sizeInObject)
{
    RwInt32 i;
    const RpHAnimFrameExtension *frameExt;
    RpHAnimNodeInfo *pNodeInfo;
    RpHAnimHierarchy *animHierarchy;
    RwInt32 streamVersion = rpHANIMSTREAMCURRENTVERSION;

    if (!RwStreamWriteInt32(stream, &streamVersion, sizeof(RwInt32)))
        return NULL;

    frameExt = FRAMEEXTCONST(object);

    if (!RwStreamWriteInt32(stream, &frameExt->id, sizeof(RwInt32)))
        return NULL;

    animHierarchy = frameExt->hierarchy;

    if (animHierarchy && !(animHierarchy->flags & rpHANIMHIERARCHYSUBHIERARCHY))
    {
        if (!RwStreamWriteInt32(stream, &animHierarchy->numNodes, sizeof(RwInt32)))
            return NULL;

        if (!RwStreamWriteInt32(stream, &animHierarchy->flags, sizeof(RwInt32)))
            return NULL;

        if (!RwStreamWriteInt32(stream, &animHierarchy->currentAnim->maxInterpKeyFrameSize, sizeof(RwInt32)))
            return NULL;

        pNodeInfo = animHierarchy->pNodeInfo;

        for (i = 0; i < animHierarchy->numNodes; i++)
        {
            if (!RwStreamWriteInt32(stream, &pNodeInfo->nodeID, sizeof(RwInt32)))
                return NULL;

            if (!RwStreamWriteInt32(stream, &pNodeInfo->nodeIndex, sizeof(RwInt32)))
                return NULL;

            if (!RwStreamWriteInt32(stream, &pNodeInfo->flags, sizeof(RwInt32)))
                return NULL;

            pNodeInfo++;
        }
    }
    else
    {
        RwInt32 numNodes = 0;

        if (!RwStreamWriteInt32(stream, &numNodes, sizeof(RwInt32)))
            return NULL;
    }

    return stream;
}

static RwStream *HAnimRead(RwStream *stream, RwInt32 binaryLength, void *object, RwInt32 offsetInObject,
                           RwInt32 sizeInObject)
{
    RwInt32 i;
    RwInt32 numNodes;
    RwInt32 streamVersion;
    RpHAnimNodeInfo *pNodeInfo;
    RpHAnimHierarchy *pHierarchy;
    RpHAnimFrameExtension *frameExt = FRAMEEXT(object);

    const LibrwHAnim *h;
    int imported = observer ? observer(stream, binaryLength, &h) : 0;
    if (imported < 0)
        return NULL;
    if (imported)
    {
        frameExt->id = h->id;
        if (h->count)
        {
            pHierarchy = RpHAnimHierarchyCreate(h->count, NULL, NULL, (RpHAnimHierarchyFlag)h->flags, h->keySize);
            if (!pHierarchy)
                return NULL;
            pHierarchy->parentFrame = (RwFrame *)object;
            pHierarchy->rootParentOffset = 0;
            for (i = 0; i < h->count; ++i)
            {
                pNodeInfo = &pHierarchy->pNodeInfo[i];
                pNodeInfo->nodeID = h->nodes[i].id;
                pNodeInfo->nodeIndex = h->nodes[i].index;
                pNodeInfo->flags = h->nodes[i].flags;
            }
            frameExt->hierarchy = pHierarchy;
        }
        return stream;
    }
    if (!RwStreamReadInt32(stream, &streamVersion, sizeof(RwInt32)))
        return NULL;

    if (streamVersion != rpHANIMSTREAMCURRENTVERSION)
        return NULL;

    if (!RwStreamReadInt32(stream, &frameExt->id, sizeof(RwInt32)))
        return NULL;

    if (!RwStreamReadInt32(stream, &numNodes, sizeof(RwInt32)))
        return NULL;

    if (numNodes < 0 || binaryLength < 12 || (numNodes > 0 && (binaryLength < 20 || numNodes > (binaryLength - 20)/12))) return NULL;
    if (numNodes > 0)
    {
        RpHAnimHierarchyFlag flags;
        RwInt32 maxInterpKeyFrameSize;

        if (!RwStreamReadInt32(stream, (RwInt32 *)&flags, sizeof(RwInt32)))
            return NULL;

        if (!RwStreamReadInt32(stream, &maxInterpKeyFrameSize, sizeof(RwInt32)))
            return NULL;

        pHierarchy = RpHAnimHierarchyCreate(numNodes, NULL, NULL, flags, maxInterpKeyFrameSize);
        if (!pHierarchy) return NULL;
        for (i = 0; i < numNodes; ++i) {
            pNodeInfo = &pHierarchy->pNodeInfo[i];
            if (!RwStreamReadInt32(stream, &pNodeInfo->nodeID, sizeof(RwInt32)) ||
                !RwStreamReadInt32(stream, &pNodeInfo->nodeIndex, sizeof(RwInt32)) ||
                !RwStreamReadInt32(stream, &pNodeInfo->flags, sizeof(RwInt32))) {
                RpHAnimHierarchyDestroy(pHierarchy);
                return NULL;
            }
        }
        pHierarchy->parentFrame = (RwFrame *)object;
        frameExt->hierarchy = pHierarchy;
    }

    return stream;
}

static RwInt32 HAnimSize(const void *object, RwInt32 offsetInObject, RwInt32 sizeInObject)
{
    RwBool needToStream;
    const RpHAnimFrameExtension *frameExt = FRAMEEXTCONST(object);

    needToStream = (frameExt->id != -1) || (frameExt->hierarchy != NULL);

    if (needToStream)
    {
        RwInt32 size;

        size = sizeof(RwInt32) * 3;

        if (frameExt->hierarchy && !(frameExt->hierarchy->flags & rpHANIMHIERARCHYSUBHIERARCHY))
        {
            size += sizeof(RwInt32) * 2;
            size += frameExt->hierarchy->numNodes * sizeof(RwInt32) * 3;
        }

        return size;
    }

    return 0;
}

__attribute__((visibility("default"))) RpHAnimHierarchy *RpHAnimHierarchyCreateSubHierarchy(RpHAnimHierarchy *parentHierarchy, RwInt32 startNode,
                                                     RpHAnimHierarchyFlag flags, RwInt32 maxInterpKeyFrameSize)
{
    void *ptr;
    RpHAnimHierarchy *pHierarchy;
    RwInt32 numNodes;
    RwInt32 framesOnStack;
    RpHAnimNodeInfo *pNodeInfo;

    if (!parentHierarchy || !parentHierarchy->pNodeInfo || startNode < 0 || startNode >= parentHierarchy->numNodes) return NULL;
    numNodes = 1;
    framesOnStack = 0;
    pNodeInfo = &parentHierarchy->pNodeInfo[startNode];
    if (!(pNodeInfo->flags & rpHANIMPOPPARENTMATRIX))
    {
        framesOnStack = 1;
        pNodeInfo++;
    }
    while (framesOnStack)
    {
        if (startNode + numNodes >= parentHierarchy->numNodes) return NULL;
        if (pNodeInfo->flags & rpHANIMPUSHPARENTMATRIX)
            framesOnStack++;
        if (pNodeInfo->flags & rpHANIMPOPPARENTMATRIX)
            framesOnStack--;
        numNodes++;
        pNodeInfo++;
    }

    ptr = RwMalloc(sizeof(RpHAnimHierarchy), rwMEMHINTDUR_EVENT | rwID_HANIMPLUGIN);
    if (!ptr) return NULL;
    memset(ptr, 0, sizeof(RpHAnimHierarchy));
    pHierarchy = (RpHAnimHierarchy *)ptr;

    pHierarchy->flags = flags | rpHANIMHIERARCHYSUBHIERARCHY;
    pHierarchy->numNodes = numNodes;
    pHierarchy->currentAnim = RtAnimInterpolatorCreateSubInterpolator(parentHierarchy->currentAnim, startNode,
                                                                      numNodes, maxInterpKeyFrameSize);

    if (!pHierarchy->currentAnim) { RwFree(pHierarchy); return NULL; }
    if (startNode == 0)
    {
        pHierarchy->rootParentOffset = -1;
    }
    else
    {
        RwInt32 i;
        RwInt32 pNodeStack[rpHANIMMAXSTACKDEPTH];
        RwInt32 *pNodeStackPtr = pNodeStack;
        RwInt32 parentNode = -1;

        for (i = 0; i < startNode; i++)
        {
            if (parentHierarchy->pNodeInfo[i].flags & rpHANIMPUSHPARENTMATRIX)
            {
                if (pNodeStackPtr == pNodeStack + rpHANIMMAXSTACKDEPTH) { RtAnimInterpolatorDestroy(pHierarchy->currentAnim); RwFree(pHierarchy); return NULL; }
                *pNodeStackPtr++ = parentNode;
            }

            if (parentHierarchy->pNodeInfo[i].flags & rpHANIMPOPPARENTMATRIX)
            {
                if (pNodeStackPtr == pNodeStack) { RtAnimInterpolatorDestroy(pHierarchy->currentAnim); RwFree(pHierarchy); return NULL; }
                parentNode = *--pNodeStackPtr;
            }
            else
                parentNode = i;
        }

        pHierarchy->rootParentOffset = parentNode;
    }

    pHierarchy->parentFrame = parentHierarchy->pNodeInfo[startNode].pFrame;
    pHierarchy->pMatrixArray = parentHierarchy->pMatrixArray ? &parentHierarchy->pMatrixArray[startNode] : NULL;
    pHierarchy->pMatrixArrayUnaligned = NULL;
    pHierarchy->pNodeInfo = &parentHierarchy->pNodeInfo[startNode];
    pHierarchy->parentHierarchy = parentHierarchy;

    return pHierarchy;
}
