#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "RenderWare/plugin/skin2/skin.h"
#include "device_abi.h"
#include "skin_backend.h"
#ifdef GTASA_LIBRW_OBJECT_ABI
#pragma GCC visibility push(default)
__attribute__((visibility("default"))) SkinGlobals _rpSkinGlobals;
static LibrwSkinConfigureNode configureNode;
RwBool LibrwBindSkinBackend(LibrwSkinConfigureNode configure)
{
    if (LibrwActiveDevice() || _rpSkinGlobals.module.numInstances || _rpSkinGlobals.platform.pipelines[0])
        return FALSE;
    configureNode = configure;
    return TRUE;
}
RxPipeline *_rpSkinD3D9CreatePlainPipe(void)
{
    const LibrwDevice *device = LibrwActiveDevice();
    RxPipeline *pipe;
    RxLockedPipe *locked;
    RxPipelineNode *node;
    if (!device || !device->atomic || !configureNode)
        return NULL;
    pipe = RxPipelineCreate();
    if (!pipe)
        return NULL;
    pipe->pluginId = rwID_SKINPLUGIN;
    pipe->pluginData = rpSKINTYPEGENERIC;
    locked = RxPipelineLock(pipe);
    if (!locked)
        goto fail;
    locked = RxLockedPipeAddFragment(locked, NULL, device->atomic, (RxNodeDefinition *)NULL);
    if (!locked || !RxLockedPipeUnlock(locked))
        goto fail;
    node = RxPipelineFindNodeByName(pipe, device->atomic->name, NULL, NULL);
    if (!node || !configureNode(node))
        goto fail;
    return pipe;
fail:
    _rxPipelineDestroy(pipe);
    return NULL;
}
RwBool _rpSkinPipelinesCreate(RwUInt32 pipes)
{
    if (!(pipes & rpSKINPIPELINESKINGENERIC)) return TRUE;
    RxPipeline **slot = &_rpSkinGlobals.platform.pipelines[rpSKIND3D9PIPELINEGENERIC - 1];
    if (*slot) return FALSE;
    *slot = _rpSkinD3D9CreatePlainPipe();
    return *slot != NULL;
}

RpAtomic *_rpSkinPipelinesAttach(RpAtomic *atomic, RpSkinType type)
{
    (void)type;
    RxPipeline *pipe = _rpSkinGlobals.platform.pipelines[rpSKIND3D9PIPELINEGENERIC - 1];
    if (!atomic || !pipe) return NULL;
    RpAtomicSetPipeline(atomic, pipe);
    return atomic;
}

RwBool _rpSkinPipelinesDestroy(void)
{
    for (unsigned i = 0; i < rpSKIND3D9PIPELINEMAX - 1; ++i) {
        RxPipeline *pipe = _rpSkinGlobals.platform.pipelines[i];
        _rpSkinGlobals.platform.pipelines[i] = NULL;
        if (pipe) _rxPipelineDestroy(pipe);
    }
    return TRUE;
}

static RwInt32 SkinWeightBits(RwReal value)
{
    RwInt32 bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}
#define WEIGHTBITS(_w) SkinWeightBits(_w)

// PC: qsort's comparison of two used bone indices (PC's skind3d9.c's, for its _rpSkinInitialize's sort)
static int BonesUsedSort(const void *a, const void *b)
{
    return *(const RwUInt8 *)a - *(const RwUInt8 *)b;
}

RpGeometry *_rpSkinInitialize(RpGeometry *geometry)
{
    RpSkin *skin;

    skin = *RPSKINGEOMETRYGETDATA(geometry);

    if (skin && !(RpGeometryGetFlags(geometry) & rpGEOMETRYNATIVE))
    {
        RwMatrixWeights *matrixWeights;
        RwUInt32 *matrixIndexMap;
        RwInt32 idx;

        matrixWeights = skin->vertexMaps.matrixWeights;
        matrixIndexMap = skin->vertexMaps.matrixIndices;

        // PC: no platformData.maxWeights (PC's SkinPlatformData has none): the instancing reads vertexMaps.maxWeights,
        // which PC's rpskin.c sets

        for (idx = 0; idx < geometry->numVertices; idx++)
        {
            // A first weight below 1.0f (0x3F800000), compared as bits: positive floats order as their bits do
            if (WEIGHTBITS(matrixWeights->w0) < 0x3F800000)
            {
                RwBool bCheck;

                do
                {
                    bCheck = FALSE;

                    if (WEIGHTBITS(matrixWeights->w0) < WEIGHTBITS(matrixWeights->w1))
                    {
                        RwUInt8 *indices = (RwUInt8 *)&matrixIndexMap[idx];
                        const RwUInt8 temp = indices[0];
                        const RwReal tempf = matrixWeights->w0;

                        indices[0] = indices[1];
                        indices[1] = temp;
                        matrixWeights->w0 = matrixWeights->w1;
                        matrixWeights->w1 = tempf;
                        bCheck = TRUE;
                    }

                    if (WEIGHTBITS(matrixWeights->w1) < WEIGHTBITS(matrixWeights->w2))
                    {
                        RwUInt8 *indices = (RwUInt8 *)&matrixIndexMap[idx];
                        const RwUInt8 temp = indices[1];
                        const RwReal tempf = matrixWeights->w1;

                        indices[1] = indices[2];
                        indices[2] = temp;
                        matrixWeights->w1 = matrixWeights->w2;
                        matrixWeights->w2 = tempf;
                        bCheck = TRUE;
                    }

                    if (WEIGHTBITS(matrixWeights->w2) < WEIGHTBITS(matrixWeights->w3))
                    {
                        RwUInt8 *indices = (RwUInt8 *)&matrixIndexMap[idx];
                        const RwUInt8 temp = indices[2];
                        const RwReal tempf = matrixWeights->w2;

                        indices[2] = indices[3];
                        indices[3] = temp;
                        matrixWeights->w2 = matrixWeights->w3;
                        matrixWeights->w3 = tempf;
                        bCheck = TRUE;
                    }
                } while (bCheck);
            }

            matrixWeights++;
        }

        // PC: as PC's _rpSkinInitialize (skind3d9.c), the used bones in order (it sorts them with or without a skin)
        if (skin->boneData.usedBoneList)
            qsort(skin->boneData.usedBoneList, skin->boneData.numUsedBones, sizeof(RwUInt8), BonesUsedSort);
    }

    return geometry;
}

RpGeometry *_rpSkinDeinitialize(RpGeometry *geometry)
{
    // PC: PC's geometry is never native (native.c reads none), so there's no native skin's matrices to free
    return geometry;
}

RwInt32 _rpSkinGeometryNativeSize(const RpGeometry *geometry)
{
    RwInt32 size;
    const RpSkin *skin;

    skin = *RPSKINGEOMETRYGETCONSTDATA(geometry);

    size = rwCHUNKHEADERSIZE + sizeof(RwPlatformID) + sizeof(RwUInt32);
    size += sizeof(RwMatrix) * skin->boneData.numBones;

    return size;
}

RwStream *_rpSkinGeometryNativeWrite(RwStream *stream, const RpGeometry *geometry)
{
    RwPlatformID id = rwID_PCD3D9 /* PC: was rwID_PCOGL */;
    RwInt32 size;
    const RpSkin *skin;

    size = _rpSkinGeometryNativeSize(geometry) - rwCHUNKHEADERSIZE;

    // PC: PC's RenderWare 3.6 has no build number to write, so a plain chunk header, as PC's skind3d9.c writes
    if (!RwStreamWriteChunkHeader(stream, rwID_STRUCT, size))
        return NULL;

    if (!RwStreamWriteInt32(stream, (RwInt32 *)&id, sizeof(RwPlatformID)))
        return NULL;

    skin = *RPSKINGEOMETRYGETCONSTDATA(geometry);

    if (!RwStreamWriteInt32(stream, (const RwInt32 *)&skin->boneData.numBones, sizeof(RwUInt32)))
        return NULL;

    if (!RwStreamWrite(stream, skin->boneData.invBoneToSkinMat, sizeof(RwMatrix) * skin->boneData.numBones))
        return NULL;

    return stream;
}

RwStream *_rpSkinGeometryNativeRead(RwStream *stream, RpGeometry *geometry)
{
    RwUInt32 version, size, count;
    RwInt32 id;
    RpSkin *skin;
    if (!RwStreamFindChunk(stream, rwID_STRUCT, &size, &version) ||
        version < rwLIBRARYBASEVERSION || version > rwLIBRARYCURRENTVERSION ||
        size < 8 || !RwStreamReadInt32(stream, &id, 4) || id != rwID_PCD3D9 ||
        !RwStreamReadInt32(stream, (RwInt32 *)&count, 4) || count > rpSKINMAXBONES ||
        size != 8 + count * sizeof(RwMatrix))
        return NULL;
    skin = (RpSkin *)RwFreeListAlloc(_rpSkinGlobals.freeList, rwID_SKINPLUGIN | rwMEMHINTDUR_EVENT);
    if (!skin)
        return NULL;
    memset(skin, 0, sizeof(*skin));
    skin->boneData.numBones = count;
    skin->unaligned = (SkinUnaligned *)RwMalloc(count * sizeof(RwMatrix) + 15, rwID_SKINPLUGIN | rwMEMHINTDUR_EVENT);
    if (!skin->unaligned)
        goto fail;
    skin->boneData.invBoneToSkinMat = (RwMatrix *)(((uintptr_t)skin->unaligned + 15) & ~(uintptr_t)15);
    if (RwStreamRead(stream, skin->boneData.invBoneToSkinMat, count * sizeof(RwMatrix)) != count * sizeof(RwMatrix))
        goto fail;
    (void)RwMemNative32(skin->boneData.invBoneToSkinMat, count * sizeof(RwMatrix));
    if (!RpSkinGeometrySetSkin(geometry, skin))
        goto fail;
    return stream;
fail:
    RpSkinDestroy(skin);
    return NULL;
}

#pragma GCC visibility pop
#endif
