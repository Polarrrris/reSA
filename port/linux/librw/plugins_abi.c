#include "plugins_abi.h"
#include "skin_abi.h"
#include "RenderWare/plugin/skin2/skin.h"
#include "RenderWare/plugin/skin2/d3d9/skind3d9plain.h"
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* These are game-layout records allocated by the PC plugin registries.
 * Never cast them to native rw::Skin or rw::HAnimHierarchy instances. */
#define PLUGIN_ABI __attribute__((visibility("default")))
static RwInt32 hanimFrameOffset;

void LibrwBindHAnim(RwInt32 frameOffset)
{
    hanimFrameOffset = frameOffset;
}

/* Programs, imported records and both legacy codecs share the same storage. */
RpSkin *LibrwAllocateSkin(RwUInt32 numVertices, RwUInt32 numBones, RwUInt32 numUsedBones, RwUInt32 maxWeights)
{
    uint64_t bytes;
    RwUInt32 size;
    RpSkin *skin;
    if (!_rpSkinGlobals.freeList || numBones > rpSKINMAXBONES || numUsedBones > numBones ||
        maxWeights > rpSKINMAXWEIGHTS) return NULL;
    bytes = (uint64_t)sizeof(RwMatrix) * numBones +
            ((uint64_t)sizeof(RwUInt32) + sizeof(RwMatrixWeights)) * numVertices +
            numUsedBones + 15;
    if (bytes > UINT32_MAX)
        return NULL;
    size = (RwUInt32)bytes;
    skin = (RpSkin *)RwFreeListAlloc(_rpSkinGlobals.freeList, rwID_SKINPLUGIN | rwMEMHINTDUR_EVENT);
    if (!skin)
        return NULL;
    memset(skin, 0, sizeof(*skin));
    skin->unaligned = (SkinUnaligned *)RwMalloc(size, rwID_SKINPLUGIN | rwMEMHINTDUR_EVENT);
    if (!skin->unaligned)
    {
        RwFreeListFree(_rpSkinGlobals.freeList, skin);
        return NULL;
    }
    memset(skin->unaligned, 0, size);
    skin->boneData.numBones = numBones;
    skin->boneData.numUsedBones = numUsedBones;
    skin->boneData.usedBoneList = (RwUInt8 *)skin->unaligned;
    skin->boneData.invBoneToSkinMat = (RwMatrix *)
        (((uintptr_t)(skin->boneData.usedBoneList + numUsedBones) + 15) & ~(uintptr_t)15);
    skin->vertexMaps.maxWeights = maxWeights;
    skin->vertexMaps.matrixIndices = (RwUInt32 *)(skin->boneData.invBoneToSkinMat + numBones);
    skin->vertexMaps.matrixWeights = (RwMatrixWeights *)(skin->vertexMaps.matrixIndices + numVertices);
    return skin;
}

RwBool LibrwScanSkin(RpSkin *skin, RwUInt32 numVertices)
{
    RwUInt32 maxWeights = 1, numUsedBones = 0, i, j;
    RwUInt32 numBones = skin->boneData.numBones;
    RwUInt8 *usedBones = skin->boneData.usedBoneList;
    const RwMatrixWeights *vertexWeights = skin->vertexMaps.matrixWeights;
    const RwUInt32 *vertexIndices = skin->vertexMaps.matrixIndices;
    /* Match the original bitwise weight scan without type-punning floats. */
    for (i = 0; i < numVertices && maxWeights < rpSKINMAXWEIGHTS; i++)
    {
        RwUInt32 bits[rpSKINMAXWEIGHTS];
        memcpy(bits, &vertexWeights[i], sizeof(bits));
        for (j = maxWeights; j < rpSKINMAXWEIGHTS; j++)
        {
            if (!bits[j])
                break;
            maxWeights++;
        }
    }
    for (i = 0; i < numVertices; i++)
    {
        RwUInt32 bits[rpSKINMAXWEIGHTS];
        memcpy(bits, &vertexWeights[i], sizeof(bits));
        for (j = 0; j < maxWeights; j++)
        {
            RwUInt32 k, index;
            if (!bits[j])
                continue;
            index = (vertexIndices[i] >> (j * 8)) & 0xff;
            if (index >= numBones)
                return FALSE;
            for (k = 0; k < numUsedBones && usedBones[k] != index; k++)
                ;
            if (k == numUsedBones)
                usedBones[numUsedBones++] = (RwUInt8)index;
        }
    }

    skin->vertexMaps.maxWeights = maxWeights;
    skin->boneData.numUsedBones = numUsedBones;
    return TRUE;
}

PLUGIN_ABI RpSkin *RpSkinCreate(RwUInt32 numVertices, RwUInt32 numBones,
                              RwMatrixWeights *vertexWeights, RwUInt32 *vertexIndices,
                              RwMatrix *inverseMatrices)
{
    if (numVertices && (!vertexWeights || !vertexIndices)) return NULL;
    RpSkin *skin = LibrwAllocateSkin(numVertices, numBones, numBones, 0);
    if (!skin) return NULL;
    if (inverseMatrices && numBones)
        memcpy(skin->boneData.invBoneToSkinMat, inverseMatrices, sizeof(RwMatrix) * numBones);
    if (numVertices)
    {
        memcpy(skin->vertexMaps.matrixIndices, vertexIndices, sizeof(RwUInt32) * numVertices);
        memcpy(skin->vertexMaps.matrixWeights, vertexWeights, sizeof(RwMatrixWeights) * numVertices);
    }
    if (!LibrwScanSkin(skin, numVertices)) return RpSkinDestroy(skin);
    return skin;
}

PLUGIN_ABI RpAtomic *RpSkinAtomicSetType(RpAtomic *atomic, RpSkinType type)
{
    if (!atomic)
        return NULL;
    if (type == rpSKINTYPEMATFX && RwEngineGetPluginOffset(rwID_MATERIALEFFECTSPLUGIN) == -1)
        type = rpSKINTYPEGENERIC;
    else if (type == rpSKINTYPETOON && RwEngineGetPluginOffset(rwID_TOONPLUGIN) == -1)
        type = rpSKINTYPEGENERIC;
    return _rpSkinPipelinesAttach(atomic, type);
}

static SkinAtomicData *skinAtomic(RpAtomic *atomic)
{
    return (SkinAtomicData *)((RwUInt8 *)atomic + _rpSkinGlobals.atomicOffset);
}

static const SkinAtomicData *skinAtomicConst(const RpAtomic *atomic)
{
    return (const SkinAtomicData *)((const RwUInt8 *)atomic + _rpSkinGlobals.atomicOffset);
}

static RpSkin **geometrySkin(RpGeometry *geometry)
{
    return (RpSkin **)((RwUInt8 *)geometry + _rpSkinGlobals.geometryOffset);
}

static RpHAnimFrameExtension *frameExtension(RwFrame *frame)
{
    return (RpHAnimFrameExtension *)((RwUInt8 *)frame + hanimFrameOffset);
}

PLUGIN_ABI RpAtomic *RpSkinAtomicSetHAnimHierarchy(RpAtomic *atomic, RpHAnimHierarchy *hierarchy)
{
    SkinAtomicData *atomicData = skinAtomic(atomic);

    atomicData->hierarchy = hierarchy;

    return atomic;
}

PLUGIN_ABI RpHAnimHierarchy *RpSkinAtomicGetHAnimHierarchy(const RpAtomic *atomic)
{
    const SkinAtomicData *atomicData = skinAtomicConst(atomic);

    return atomicData->hierarchy;
}

PLUGIN_ABI RpSkin *RpSkinGeometryGetSkin(RpGeometry *geometry)
{
    RpSkin *skin;

    skin = *geometrySkin(geometry);

    return skin;
}

PLUGIN_ABI RpGeometry *RpSkinGeometrySetSkin(RpGeometry *geometry, RpSkin *skin)
{
    RpSkin *oldSkin;

    oldSkin = *geometrySkin(geometry);

    if (skin != oldSkin)
    {
        if (oldSkin)
            _rpSkinDeinitialize(geometry);

        *geometrySkin(geometry) = skin;

        if (skin)
        {
            if (!_rpSkinInitialize(geometry))
                return NULL;
        }
    }

    return geometry;
}

PLUGIN_ABI RwUInt32 RpSkinGetNumBones(RpSkin *skin)
{
    return skin->boneData.numBones;
}

PLUGIN_ABI const RwMatrixWeights *RpSkinGetVertexBoneWeights(RpSkin *skin)
{
    return skin->vertexMaps.matrixWeights;
}

PLUGIN_ABI const RwUInt32 *RpSkinGetVertexBoneIndices(RpSkin *skin)
{
    return skin->vertexMaps.matrixIndices;
}

PLUGIN_ABI const RwMatrix *RpSkinGetSkinToBoneMatrices(RpSkin *skin)
{
    return skin->boneData.invBoneToSkinMat;
}

PLUGIN_ABI RwBool RpSkinIsSplit(RpSkin *skin)
{
    RwBool result;

    result = skin->skinSplitData.numMeshes > 0;

    return result;
}

PLUGIN_ABI RpSkinType RpSkinAtomicGetType(RpAtomic *atomic)
{
    RxPipeline *pipeline;

    pipeline = atomic->pipeline;

    /* the skin pipelines keep their RpSkinType in pluginData */
    if (pipeline && pipeline->pluginId == rwID_SKINPLUGIN)
        return (RpSkinType)pipeline->pluginData;

    return rpNASKINTYPE;
}

typedef struct FrameLinkToHierarchyData {
    RpHAnimHierarchy *pHierarchy;
    RwInt32 id;
} FrameLinkToHierarchyData;

static RwFrame *HAnimFramesLinkToHierarchy(RwFrame *rootFrame, void *pData)
{
    RpHAnimHierarchy *pHierarchy = (RpHAnimHierarchy *)pData;
    RwInt32 i;

    for (i = 0; i < pHierarchy->numNodes; i++)
    {
        if (RpHAnimFrameGetID(rootFrame) == pHierarchy->pNodeInfo[i].nodeID)
            pHierarchy->pNodeInfo[i].pFrame = rootFrame;
    }

    RwFrameUpdateObjects(rootFrame);

    RwFrameForAllChildren(rootFrame, HAnimFramesLinkToHierarchy, pData);

    return rootFrame;
}

static RwFrame *HAnimFrameLinkToHierarchy(RwFrame *rootFrame, void *pData)
{
    FrameLinkToHierarchyData *fdata = (FrameLinkToHierarchyData *)pData;
    RwInt32 i;
    RpHAnimHierarchy *pHierarchy = fdata->pHierarchy;

    if (RpHAnimFrameGetID(rootFrame) == fdata->id)
    {
        for (i = 0; i < pHierarchy->numNodes; i++)
        {
            if (pHierarchy->pNodeInfo[i].nodeID == fdata->id)
                pHierarchy->pNodeInfo[i].pFrame = rootFrame;
        }
    }

    RwFrameUpdateObjects(rootFrame);

    RwFrameForAllChildren(rootFrame, HAnimFrameLinkToHierarchy, pData);

    return rootFrame;
}

PLUGIN_ABI RpHAnimHierarchy *RpHAnimHierarchyAttach(RpHAnimHierarchy *hierarchy)
{
    HAnimFramesLinkToHierarchy(hierarchy->parentFrame, (void *)hierarchy);

    return hierarchy;
}

PLUGIN_ABI RpHAnimHierarchy *RpHAnimHierarchyDetach(RpHAnimHierarchy *hierarchy)
{
    RwInt32 i;

    for (i = 0; i < hierarchy->numNodes; i++)
        hierarchy->pNodeInfo[i].pFrame = NULL;

    return hierarchy;
}

PLUGIN_ABI RpHAnimHierarchy *RpHAnimHierarchyAttachFrameIndex(RpHAnimHierarchy *hierarchy, RwInt32 nodeIndex)
{
    FrameLinkToHierarchyData linkInfo;

    linkInfo.id = hierarchy->pNodeInfo[nodeIndex].nodeID;
    linkInfo.pHierarchy = hierarchy;

    HAnimFrameLinkToHierarchy(hierarchy->parentFrame, (void *)&linkInfo);

    return hierarchy;
}

PLUGIN_ABI RpHAnimHierarchy *RpHAnimHierarchyDetachFrameIndex(RpHAnimHierarchy *hierarchy, RwInt32 nodeIndex)
{
    hierarchy->pNodeInfo[nodeIndex].pFrame = NULL;

    return hierarchy;
}

PLUGIN_ABI RwMatrix *RpHAnimHierarchyGetMatrixArray(RpHAnimHierarchy *hierarchy)
{
    return hierarchy->pMatrixArray;
}

PLUGIN_ABI RwBool RpHAnimFrameSetHierarchy(RwFrame *frame, RpHAnimHierarchy *hierarchy)
{
    RpHAnimFrameExtension *frameExt = frameExtension(frame);

    if (frameExt->hierarchy)
        frameExt->hierarchy->parentFrame = NULL;

    frameExt->hierarchy = hierarchy;

    if (hierarchy)
        hierarchy->parentFrame = frame;

    return TRUE;
}

PLUGIN_ABI RpHAnimHierarchy *RpHAnimFrameGetHierarchy(RwFrame *frame)
{
    return frameExtension(frame)->hierarchy;
}

PLUGIN_ABI RwBool RpHAnimFrameSetID(RwFrame *frame, RwInt32 id)
{
    frameExtension(frame)->id = id;

    return TRUE;
}

PLUGIN_ABI RwInt32 RpHAnimFrameGetID(RwFrame *frame)
{
    return frameExtension(frame)->id;
}

PLUGIN_ABI RwInt32 RpHAnimIDGetIndex(RpHAnimHierarchy *hierarchy, RwInt32 ID)
{
    RwInt32 result = -1;
    RwInt32 i;
    RpHAnimNodeInfo *pNodeInfo = hierarchy->pNodeInfo;

    for (i = 0; i < hierarchy->numNodes; i++)
    {
        if (ID == pNodeInfo[i].nodeID)
        {
            result = i;
            break;
        }
    }

    return result;
}

/* Reader-owned destruction matches reader creation and native stream allocation. */
#include "RenderWare/plugin/skin2/bsplit.h"
PLUGIN_ABI RpSkin *RpSkinDestroy(RpSkin *skin)
{
    if (!skin) return NULL;
    if (skin->unaligned)
        RwFree(skin->unaligned);

    _rpSkinSplitDataDestroy(skin);

    RwFreeListFree(_rpSkinGlobals.freeList, skin);

    return NULL;
}

