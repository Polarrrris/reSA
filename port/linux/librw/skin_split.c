#include "RenderWare/plugin/skin2/skin.h"
#include "RenderWare/plugin/skin2/bsplit.h"
#include "skin_abi.h"
#include <limits.h>
#include <stdint.h>
#include <string.h>

#define SPLIT_ABI __attribute__((visibility("default")))
/* Header words are signed on disk. Validate before computing offsets or
 * replacing any live allocation. RLE pairs and mesh counts occupy two bytes. */
static RwInt32 splitBytes(RwUInt32 bones, RwUInt32 meshes, RwUInt32 runs)
{
    if (!meshes) return runs ? -1 : 0;
    uint64_t n = bones + 2 * ((uint64_t)meshes + runs);
    return n > INT_MAX - 12 ? -1 : (RwInt32)n;
}
SPLIT_ABI RwBool _rpSkinSplitDataDestroy(RpSkin *skin)
{
    if (!skin) return FALSE;
    if (skin->skinSplitData.matrixRemapIndices) RwFree(skin->skinSplitData.matrixRemapIndices);
    skin->skinSplitData = (SkinSplitData){0};
    return TRUE;
}
SPLIT_ABI RwInt32 _rpSkinSplitDataStreamGetSize(const RpSkin *skin)
{
    const SkinSplitData *s = &skin->skinSplitData;
    RwInt32 n = splitBytes(skin->boneData.numBones, s->numMeshes, s->numRLE);
    return n < 0 ? -1 : n + 12;
}
SPLIT_ABI RwStream *_rpSkinSplitDataStreamWrite(RwStream *stream, const RpSkin *skin)
{
    const SkinSplitData *s = &skin->skinSplitData;
    RwInt32 n = splitBytes(skin->boneData.numBones, s->numMeshes, s->numRLE);
    RwInt32 header[3] = {s->boneLimit, s->numMeshes, s->numRLE};
    if (n < 0 || (n && !s->matrixRemapIndices) || !RwStreamWriteInt32(stream, header, sizeof(header))) return NULL;
    return n ? RwStreamWrite(stream, s->matrixRemapIndices, n) : stream;
}
SPLIT_ABI RwStream *_rpSkinSplitDataStreamRead(RwStream *stream, RpSkin *skin)
{
    return LibrwReadSkinSplit(stream, skin, -1);
}
RwStream *LibrwReadSkinSplit(RwStream *stream, RpSkin *skin, RwInt32 available)
{
    RwInt32 header[3];
    if (!RwStreamReadInt32(stream, header, sizeof(header)) || header[0] < 0 || header[1] < 0 || header[2] < 0)
        return NULL;
    RwUInt32 bones = skin->boneData.numBones;
    RwInt32 n = splitBytes(bones, header[1], header[2]);
    if (n < 0 || (available >= 0 && available != n + 12)) return NULL;
    SkinSplitData next = {0};
    if (n) {
        RwUInt8 *bytes = RwMalloc(n, rwID_SKINPLUGIN | rwMEMHINTDUR_EVENT);
        if (!bytes) return NULL;
        if (RwStreamRead(stream, bytes, n) != (RwUInt32)n) {
            RwFree(bytes);
            return NULL;
        }
        next.boneLimit = header[0];
        next.numMeshes = header[1];
        next.numRLE = header[2];
        next.matrixRemapIndices = bytes;
        next.meshRLECount = bytes + bones;
        next.meshRLE = next.meshRLECount + 2 * next.numMeshes;
    }
    _rpSkinSplitDataDestroy(skin);
    skin->skinSplitData = next;
    return stream;
}
