#include <rpuvanim.h>
#include <stdint.h>
#include <math.h>
#include <string.h>
#include "animation_abi.h"
#define ABI __attribute__((visibility("default")))

RtAnimInterpolatorInfo _rpUVAnimLinearInterpolatorInfo = {
    rwID_UVANIMLINEAR,
    sizeof(RpUVAnimInterpFrame),
    sizeof(RpUVAnimKeyFrame),
    RpUVAnimLinearKeyFrameApply,
    RpUVAnimLinearKeyFrameBlend,
    RpUVAnimLinearKeyFrameInterpolate,
    RpUVAnimLinearKeyFrameAdd,
    RpUVAnimLinearKeyFrameMulRecip,
    RpUVAnimKeyFrameStreamRead,
    RpUVAnimKeyFrameStreamWrite,
    RpUVAnimKeyFrameStreamGetSize,
    sizeof(_rpUVAnimCustomData),
};

RtAnimInterpolatorInfo _rpUVAnimParamInterpolatorInfo = {
    rwID_UVANIMPARAM,
    sizeof(RpUVAnimInterpFrame),
    sizeof(RpUVAnimKeyFrame),
    RpUVAnimParamKeyFrameApply,
    RpUVAnimParamKeyFrameBlend,
    RpUVAnimParamKeyFrameInterpolate,
    RpUVAnimParamKeyFrameAdd,
    RpUVAnimParamKeyFrameMulRecip,
    RpUVAnimKeyFrameStreamRead,
    RpUVAnimKeyFrameStreamWrite,
    RpUVAnimKeyFrameStreamGetSize,
    sizeof(_rpUVAnimCustomData),
};

/* The animation allocation already has room for the channel map and name.
 * Never replace its tail with a separately managed freelist allocation. */
ABI void RpUVAnimSetFreeListCreateParams(RwInt32 count, RwInt32 blocks)
{ (void)count; (void)blocks; }

ABI RpUVAnim *RpUVAnimCreate(const RwChar *name, RwUInt32 nodes, RwUInt32 frames, RwReal duration,
                             RwUInt32 *map, RpUVAnimKeyFrameType type)
{
    if (!name || !map || !nodes || nodes > 8 || frames < 2 * nodes || frames > INT32_MAX ||
        (type != rpUVANIMLINEARKEYFRAMES && type != rpUVANIMPARAMKEYFRAMES)) return NULL;
    RwInt32 id = type == rpUVANIMLINEARKEYFRAMES ? rwID_UVANIMLINEAR : rwID_UVANIMPARAM;
    RtAnimInterpolatorInfo *info = RtAnimGetInterpolatorInfo(id);
    if (!info || info->customDataSize != sizeof(_rpUVAnimCustomData) ||
        info->animKeyFrameSize != sizeof(RpUVAnimKeyFrame)) return NULL;
    RpUVAnim *a = RtAnimAnimationCreate(id, frames, 0, duration);
    if (!a) return NULL;
    _rpUVAnimCustomData *data = a->customData;
    *data = (_rpUVAnimCustomData){.refCount = 1};
    strncpy(data->name, name, sizeof(data->name) - 1);
    memcpy(data->nodeToUVChannelMap, map, nodes * sizeof(*map));
    return a;
}
ABI RpUVAnim *RpUVAnimAddRef(RpUVAnim *a)
{
    _rpUVAnimCustomData *data = a ? a->customData : NULL;
    if (!data || !data->refCount || data->refCount == UINT32_MAX) return NULL;
    ++data->refCount;
    return a;
}
ABI RwBool RpUVAnimDestroy(RpUVAnim *a)
{
    _rpUVAnimCustomData *data = a ? a->customData : NULL;
    if (!data || !data->refCount) return FALSE;
    return --data->refCount ? TRUE : RtAnimAnimationDestroy(a);
}
ABI const RwChar *RpUVAnimGetName(const RpUVAnim *a)
{
    const _rpUVAnimCustomData *data = a ? a->customData : NULL;
    return data ? data->name : NULL;
}

enum { frameBytes = 7 * sizeof(RwReal) + sizeof(RwInt32),
       prefixBytes = sizeof(RwInt32) + rpUVANIMNAMELENGTH + 8 * sizeof(RwUInt32) };
ABI RwInt32 RpUVAnimKeyFrameStreamGetSize(const RtAnimAnimation *a)
{
    if (!a || a->numFrames < 2 || a->numFrames > (INT32_MAX - prefixBytes) / frameBytes) return 0;
    return prefixBytes + frameBytes * a->numFrames;
}
ABI RtAnimAnimation *RpUVAnimKeyFrameStreamRead(RwStream *stream, RtAnimAnimation *a)
{
    RwInt32 version;
    _rpUVAnimCustomData data = {.refCount = 1};
    if (!stream || !RpUVAnimKeyFrameStreamGetSize(a) || !a->customData || !a->pFrames ||
        !RwStreamReadInt32(stream, &version, sizeof(version)) ||
        RwStreamRead(stream, data.name, sizeof(data.name)) != sizeof(data.name) ||
        !RwStreamReadInt32(stream, (RwInt32 *)data.nodeToUVChannelMap, sizeof(data.nodeToUVChannelMap)))
        return NULL;
    data.name[sizeof(data.name) - 1] = 0;
    RpUVAnimKeyFrame *frames = a->pFrames;
    for (RwInt32 i = 0; i < a->numFrames; ++i) {
        RwInt32 prev;
        if (!RwStreamReadReal(stream, &frames[i].time, sizeof(RwReal) + sizeof(frames[i].data)) ||
            !isfinite(frames[i].time) || !RwStreamReadInt32(stream, &prev, sizeof(prev)) ||
            prev < 0 || prev >= a->numFrames) return NULL;
        frames[i].prevFrame = &frames[prev];
    }
    *(_rpUVAnimCustomData *)a->customData = data;
    return a;
}
ABI RwBool RpUVAnimKeyFrameStreamWrite(const RtAnimAnimation *a, RwStream *stream)
{
    if (!stream || !RpUVAnimKeyFrameStreamGetSize(a) || !a->customData || !a->pFrames) return FALSE;
    const _rpUVAnimCustomData *data = a->customData;
    const RpUVAnimKeyFrame *frames = a->pFrames;
    RwInt32 version = 0;
    if (!RwStreamWriteInt32(stream, &version, sizeof(version)) ||
        !RwStreamWrite(stream, data->name, sizeof(data->name)) ||
        !RwStreamWriteInt32(stream, (const RwInt32 *)data->nodeToUVChannelMap, sizeof(data->nodeToUVChannelMap)))
        return FALSE;
    for (RwInt32 i = 0; i < a->numFrames; ++i) {
        uintptr_t delta = (uintptr_t)frames[i].prevFrame - (uintptr_t)frames;
        if (delta % sizeof(*frames) || delta / sizeof(*frames) >= (size_t)a->numFrames) return FALSE;
        RwInt32 index = delta / sizeof(*frames);
        if (!RwStreamWriteReal(stream, &frames[i].time, sizeof(RwReal) + sizeof(frames[i].data)) ||
            !RwStreamWriteInt32(stream, &index, sizeof(index))) return FALSE;
    }
    return TRUE;
}
