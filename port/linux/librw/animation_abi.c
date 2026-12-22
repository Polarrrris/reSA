#include "animation_abi.h"
#include <math.h>
#include <rpuvanim.h>
#include <stdint.h>
#include <string.h>
#define ABI __attribute__((visibility("default")))
/* Registration precedes AnimOpen: this storage never depends on host services.
 * Keep the original exported table symbols and stable entry addresses. */
#define rtANIMMAXINTERPOLATORS 16
ABI RwInt32 RtAnimInterpolatorInfoBlockNumEntries = 0;
ABI RtAnimInterpolatorInfo RtAnimInterpolatorInfoBlock[rtANIMMAXINTERPOLATORS];

ABI RwBool RtAnimRegisterInterpolationScheme(RtAnimInterpolatorInfo *info)
{
    if (!info || RtAnimInterpolatorInfoBlockNumEntries >= rtANIMMAXINTERPOLATORS)
        return FALSE;
    for (RwInt32 n = 0; n < RtAnimInterpolatorInfoBlockNumEntries; ++n) {
        if (RtAnimInterpolatorInfoBlock[n].typeID == info->typeID) return FALSE;
    }
    RtAnimInterpolatorInfoBlock[RtAnimInterpolatorInfoBlockNumEntries++] = *info;
    return TRUE;
}

ABI RtAnimInterpolatorInfo *RtAnimGetInterpolatorInfo(RwInt32 id)
{
    for (RwInt32 n = 0; n < RtAnimInterpolatorInfoBlockNumEntries; ++n) {
        if (RtAnimInterpolatorInfoBlock[n].typeID == id)
            return &RtAnimInterpolatorInfoBlock[n];
    }
    return NULL;
}

/* Publish both UV schemes together, preserving existing HAnim registrations. */
RwBool LibrwRegisterUVSchemes(void)
{
    RwInt32 count = RtAnimInterpolatorInfoBlockNumEntries;
    if (!RtAnimRegisterInterpolationScheme(&_rpUVAnimLinearInterpolatorInfo)) return FALSE;
    if (RtAnimRegisterInterpolationScheme(&_rpUVAnimParamInterpolatorInfo)) return TRUE;
    RtAnimInterpolatorInfoBlockNumEntries = count;
    return FALSE;
}

ABI void LibrwResetAnimationSchemes(void)
{
    /* The host calls this at AnimClose, after all animation users have closed. */
    RtAnimInterpolatorInfoBlockNumEntries = 0;
}

static void *animationStorage(size_t bytes)
{
    if (bytes > UINT32_MAX) return NULL;
    return RwMalloc((RwUInt32)bytes, rwMEMHINTDUR_EVENT | rwID_ANIMANIMATION);
}
static void animationRelease(void *p) { RwFree(p); }
static void animationMatrixRelease(RwMatrix *p) { RwMatrixDestroy(p); }
ABI void LibrwBindAnimation(const LibrwAnimationHost *host)
{
    (void)host; /* Compatibility only: no host callbacks are retained. */
}

/* Use checked size arithmetic before any allocator callback. */
static void *storage(size_t header, RwInt32 count, RwInt32 stride, size_t extra)
{
    if (count < 0 || stride < 0 ||
        extra > SIZE_MAX - header ||
        (stride && (size_t)count > (SIZE_MAX - header - extra)/(size_t)stride)) return NULL;
    return animationStorage(header + (size_t)count * (size_t)stride + extra);
}
ABI RtAnimAnimation *RtAnimAnimationCreate(RwInt32 id, RwInt32 frames, RwInt32 flags, RwReal duration)
{
    RtAnimInterpolatorInfo *info = RtAnimGetInterpolatorInfo(id);
    if (!info || info->animKeyFrameSize < (RwInt32)sizeof(RtAnimKeyFrameHeader) ||
        info->customDataSize < 0 || !isfinite(duration) || duration < 0) return NULL;
    RtAnimAnimation *a = storage(sizeof(*a), frames, info->animKeyFrameSize, (size_t)info->customDataSize);
    if (!a) return NULL;
    *a = (RtAnimAnimation){0};
    a->interpInfo = info; a->numFrames = frames; a->flags = flags; a->duration = duration;
    a->pFrames = a + 1;
    a->customData = info->customDataSize ? (RwUInt8 *)a->pFrames + (size_t)frames * info->animKeyFrameSize : NULL;
    return a;
}
ABI RwBool RtAnimAnimationDestroy(RtAnimAnimation *a)
{
    if (a) animationRelease(a);
    return TRUE;
}
ABI RtAnimInterpolator *RtAnimInterpolatorCreate(RwInt32 nodes, RwInt32 stride)
{
    if (stride < (RwInt32)sizeof(RtAnimInterpFrameHeader)) return NULL;
    RtAnimInterpolator *i = storage(sizeof(*i), nodes, stride, 0);
    if (!i) return NULL;
    *i = (RtAnimInterpolator){0};
    i->numNodes = nodes; i->maxInterpKeyFrameSize = stride;
    i->currentInterpKeyFrameSize = stride; i->currentAnimKeyFrameSize = -1;
    i->animCallBackTime = -1; i->parentAnimation = i;
    return i;
}
ABI void RtAnimInterpolatorDestroy(RtAnimInterpolator *i)
{
    if (i) animationRelease(i);
}
static void bindScheme(RtAnimInterpolator *i, const RtAnimInterpolatorInfo *s)
{
    i->keyFrameApplyCB = s->keyFrameApplyCB;
    i->keyFrameInterpolateCB = s->keyFrameInterpolateCB;
    i->keyFrameBlendCB = s->keyFrameBlendCB;
    i->keyFrameAddCB = s->keyFrameAddCB;
}
ABI RwBool RtAnimInterpolatorSetKeyFrameCallBacks(RtAnimInterpolator *i, RwInt32 id)
{
    RtAnimInterpolatorInfo *s = RtAnimGetInterpolatorInfo(id);
    if (!i || !s) return FALSE;
    bindScheme(i, s);
    return TRUE;
}
ABI RwBool RtAnimInterpolatorSetCurrentAnim(RtAnimInterpolator *i, RtAnimAnimation *a)
{
    if (!i || !a || !a->interpInfo || i->numNodes < 0 || i->numNodes > a->numFrames / 2) return FALSE;
    RtAnimInterpolatorInfo *s = a->interpInfo;
    if (!a->pFrames || !s->keyFrameInterpolateCB ||
        s->interpKeyFrameSize < (RwInt32)sizeof(RtAnimInterpFrameHeader) ||
        s->interpKeyFrameSize > i->maxInterpKeyFrameSize ||
        s->animKeyFrameSize < (RwInt32)sizeof(RtAnimKeyFrameHeader)) return FALSE;
    i->pCurrentAnim = a; i->currentTime = 0;
    i->currentInterpKeyFrameSize = s->interpKeyFrameSize;
    i->currentAnimKeyFrameSize = s->animKeyFrameSize;
    bindScheme(i, s);
    for (RwInt32 n = 0; n < i->numNodes; ++n) {
        RtAnimInterpFrameHeader *f = rtANIMGETINTERPFRAME(i, n);
        void *first = (RwUInt8 *)a->pFrames + (size_t)n * s->animKeyFrameSize;
        void *second = (RwUInt8 *)a->pFrames + ((size_t)n + i->numNodes) * s->animKeyFrameSize;
        i->keyFrameInterpolateCB(f, first, second, 0, a->customData);
        f->keyFrame1 = first; f->keyFrame2 = second;
    }
    i->pNextFrame = (RwUInt8 *)a->pFrames + (size_t)i->numNodes * 2 * s->animKeyFrameSize;
    return TRUE;
}
ABI void RtAnimInterpolatorSetAnimCallBack(RtAnimInterpolator *i, RtAnimCallBack cb, RwReal time, void *data)
{
    i->pAnimCallBack = cb; i->animCallBackTime = time; i->pAnimCallBackData = data;
}
ABI void RtAnimInterpolatorSetAnimLoopCallBack(RtAnimInterpolator *i, RtAnimCallBack cb, void *data)
{
    i->pAnimLoopCallBack = cb; i->pAnimLoopCallBackData = data;
}
ABI RtAnimInterpolator *RtAnimInterpolatorCreateSubInterpolator(RtAnimInterpolator *parent, RwInt32 start, RwInt32 count, RwInt32 stride)
{
    if (!parent || start < 0 || count < 0 || start > parent->numNodes || count > parent->numNodes - start) return NULL;
    RtAnimInterpolator *i = RtAnimInterpolatorCreate(count, stride == -1 ? parent->maxInterpKeyFrameSize : stride);
    if (i) { i->parentAnimation = parent; i->offsetInParent = start; i->isSubInterpolator = TRUE; }
    return i;
}
ABI RwBool RtAnimInterpolatorCopy(RtAnimInterpolator *out, RtAnimInterpolator *in)
{
    if (!out || !in || out->numNodes != in->numNodes ||
        out->currentInterpKeyFrameSize != in->currentInterpKeyFrameSize) return FALSE;
    memmove(rtANIMGETINTERPFRAME(out, 0), rtANIMGETINTERPFRAME(in, 0),
            (size_t)out->numNodes * out->currentInterpKeyFrameSize);
    return TRUE;
}
static RtQuat scaleQuat(RtQuat q, RwReal s)
{
    q.imag.x *= s; q.imag.y *= s; q.imag.z *= s; q.real *= s;
    return q;
}
static RwReal dotQuat(RtQuat a, RtQuat b)
{
    return a.imag.x*b.imag.x + a.imag.y*b.imag.y + a.imag.z*b.imag.z + a.real*b.real;
}
ABI void RtQuatSetupSlerpCache(RtQuat *from, RtQuat *to, RtQuatSlerpCache *cache)
{
    /* Cache snapshots before writing, so input/cache aliasing is harmless. */
    RtQuat a = *from, b = *to;
    RwReal cosine = dotQuat(a, b);
    if (cosine < 0) { b = scaleQuat(b, -1); cosine = -cosine; }
    cosine = fminf(1, fmaxf(0, cosine));
    cache->omega = acosf(cosine);
    cache->nearlyZeroOm = cosine >= 0.99999f;
    RwReal scale = cache->nearlyZeroOm ? 1 : 1 / sinf(cache->omega);
    cache->raFrom = scaleQuat(a, scale); cache->raTo = scaleQuat(b, scale);
}
static RtQuat unitLog(RtQuat q)
{
    RwReal length = sqrtf(q.imag.x*q.imag.x + q.imag.y*q.imag.y + q.imag.z*q.imag.z);
    RwReal factor = length > 0 ? atan2f(length, q.real)/length : 0;
    q = scaleQuat(q, factor); q.real = 0;
    return q;
}
ABI void RtQuatSetupSlerpArgandCache(RtQuat *from, RtQuat *to, RtQuatSlerpArgandCache *cache)
{
    RtQuat a = *from, b = *to;
    if (dotQuat(a,b) < 0) b = scaleQuat(b,-1);
    a = unitLog(a); b = unitLog(b);
    cache->logTo = b;
    cache->logBase = (RtQuat){{b.imag.x-a.imag.x, b.imag.y-a.imag.y, b.imag.z-a.imag.z},0};
}
ABI RtSlerp *RtSlerpCreate(RwInt32 mask)
{
    RtSlerp *s = storage(sizeof(*s), 0, 0, 0);
    if (!s) return NULL;
    *s = (RtSlerp){.matRefMask = mask};
    if (!(mask & rtSLERPREFSTARTMAT)) s->startMat = RwMatrixCreate();
    if (!(mask & rtSLERPREFENDMAT)) s->endMat = RwMatrixCreate();
    if ((!(mask & rtSLERPREFSTARTMAT) && !s->startMat) ||
        (!(mask & rtSLERPREFENDMAT) && !s->endMat)) { RtSlerpDestroy(s); return NULL; }
    return s;
}
ABI void RtSlerpDestroy(RtSlerp *s)
{
    if (!s) return;
    if (!(s->matRefMask & rtSLERPREFSTARTMAT) && s->startMat) animationMatrixRelease(s->startMat);
    if (!(s->matRefMask & rtSLERPREFENDMAT) && s->endMat) animationMatrixRelease(s->endMat);
    animationRelease(s);
}
ABI RtSlerp *RtSlerpInitialize(RtSlerp *s, RwMatrix *first, RwMatrix *last)
{
    if (!s || !first || !last) return NULL;
    /* Snapshot both matrices before replacing owned storage. */
    RwMatrix a = *first, b = *last, relative;
    RwV3d center;
    if (!RwMatrixInvert(&relative, &a) ||
        !RwMatrixTransform(&relative, &b, rwCOMBINEPOSTCONCAT) ||
        !RwMatrixQueryRotate(&relative, &s->axis, &s->angle, &center)) return NULL;
    if (s->matRefMask & rtSLERPREFSTARTMAT) s->startMat = first; else *s->startMat = a;
    if (s->matRefMask & rtSLERPREFENDMAT) s->endMat = last; else *s->endMat = b;
    s->useLerp = s->angle < 2;
    return s;
}
static RwV3d lerpVector(RwV3d a, RwV3d b, RwReal t, RwBool normalize)
{
    a.x += (b.x-a.x)*t; a.y += (b.y-a.y)*t; a.z += (b.z-a.z)*t;
    RwReal length = sqrtf(a.x*a.x + a.y*a.y + a.z*a.z);
    if (normalize && length > 0) { a.x /= length; a.y /= length; a.z /= length; }
    return a;
}
ABI RwMatrix *RtSlerpGetMatrix(RtSlerp *s, RwMatrix *out, RwReal t)
{
    if (!s || !out || !s->startMat || !s->endMat) return NULL;
    RwMatrix a = *s->startMat, b = *s->endMat, result = a;
    if (t <= 0) { *out = a; return out; }
    if (t >= 1) { *out = b; return out; }
    if (s->useLerp) {
        result.right = lerpVector(a.right,b.right,t,TRUE);
        result.up = lerpVector(a.up,b.up,t,TRUE);
        result.at = lerpVector(a.at,b.at,t,TRUE);
    } else {
        result.pos = (RwV3d){0};
        if (!RwMatrixRotate(&result,&s->axis,s->angle*t,rwCOMBINEPOSTCONCAT)) return NULL;
    }
    result.pos = lerpVector(a.pos,b.pos,t,FALSE);
    /* Interpolated bases cannot inherit identity/orthonormal classification. */
    result.flags &= ~(rwMATRIXINTERNALIDENTITY | rwMATRIXTYPEMASK);
    *out = result;
    return out;
}
ABI RtSlerp *RtSlerpSetLerp(RtSlerp *s, RwBool enabled)
{
    if (s) s->useLerp = enabled;
    return s;
}

/* Module lifetime belongs to the reader, independent of the PC toolkit. */
#include "attach_abi.h"
ABI RwFreeList *RtAnimAnimationFreeList;
ABI RwFreeList RtAnimAnimationFreeListSpace;
ABI void RtAnimAnimationFreeListCreateParams(RwInt32 blockSize, RwInt32 prealloc)
{ (void)blockSize; (void)prealloc; /* Contiguous reader records need no pool. */ }
static void *animationOpen(void *instance, RwInt32 offset, RwInt32 size)
{ (void)offset; (void)size; return instance; }
static void *animationClose(void *instance, RwInt32 offset, RwInt32 size)
{ (void)offset; (void)size; LibrwResetAnimationSchemes(); return instance; }
ABI void PortDescribeAnimation(void)
{
    const LibrwModulePlan plan = {.engine = {{0, rwID_ANIMTOOLKIT, animationOpen, animationClose}}};
    LibrwDescribeModule(LIBRW_ANIMATION_MODULE, &plan);
}

/* Platform-independent toolkit algorithm now owned by the reader. */
ABI RtAnimAnimation *RtAnimAnimationRead(const RwChar *filename)
{
    RtAnimAnimation *pAnimation;
    RwStream *pStream;

    pStream = RwStreamOpen(rwSTREAMFILENAME, rwSTREAMREAD, filename);
    if (!pStream)
    {
        return NULL;
    }

    if (!RwStreamFindChunk(pStream, rwID_ANIMANIMATION, NULL, NULL))
    {
        RwStreamClose(pStream, NULL);
        return NULL;
    }

    pAnimation = RtAnimAnimationStreamRead(pStream);

    RwStreamClose(pStream, NULL);

    return pAnimation;
}

/* Platform-independent toolkit algorithm now owned by the reader. */
ABI RwBool RtAnimAnimationWrite(const RtAnimAnimation *animation, const RwChar *filename)
{
    RwStream *pStream;

    pStream = RwStreamOpen(rwSTREAMFILENAME, rwSTREAMWRITE, filename);
    if (!pStream)
    {
        return FALSE;
    }

    RwBool result = RtAnimAnimationStreamWrite(animation, pStream);

    RwStreamClose(pStream, NULL);

    return result;
}

/* Platform-independent toolkit algorithm now owned by the reader. */
ABI RtAnimAnimation *RtAnimAnimationStreamRead(RwStream *stream)
{
    RwInt32 streamVersion;
    RwInt32 typeID;
    RtAnimInterpolatorInfo *interpInfo;
    RtAnimAnimation *pAnimation;
    RwInt32 numFrames;
    RwInt32 flags;
    RwReal duration;

    if (!RwStreamReadInt32(stream, &streamVersion, sizeof(RwInt32)))
    {
        return NULL;
    }

    if (streamVersion != rtANIMSTREAMCURRENTVERSION)
    {
        return NULL;
    }

    if (!RwStreamReadInt32(stream, &typeID, sizeof(RwInt32)))
    {
        return NULL;
    }

    interpInfo = RtAnimGetInterpolatorInfo(typeID);
    if (!interpInfo)
    {
        return NULL;
    }

    if (!RwStreamReadInt32(stream, &numFrames, sizeof(RwInt32)))
    {
        return NULL;
    }

    if (!RwStreamReadInt32(stream, &flags, sizeof(RwInt32)))
    {
        return NULL;
    }

    if (!RwStreamReadReal(stream, &duration, sizeof(RwReal)))
    {
        return NULL;
    }

    pAnimation = RtAnimAnimationCreate(typeID, numFrames, flags, duration);
    if (!pAnimation)
    {
        return NULL;
    }

    if (!interpInfo->keyFrameStreamReadCB || !interpInfo->keyFrameStreamReadCB(stream, pAnimation)) {
        RtAnimAnimationDestroy(pAnimation); return NULL;
    }

    return pAnimation;
}

/* Platform-independent toolkit algorithm now owned by the reader. */
ABI RwBool RtAnimAnimationStreamWrite(const RtAnimAnimation *animation, RwStream *stream)
{
    RwInt32 streamVersion = rtANIMSTREAMCURRENTVERSION;

    if (!animation || !animation->interpInfo || !animation->interpInfo->keyFrameStreamWriteCB ||
        !RwStreamWriteChunkHeader(stream, rwID_ANIMANIMATION, RtAnimAnimationStreamGetSize(animation))) return FALSE;

    if (!RwStreamWriteInt32(stream, &streamVersion, sizeof(RwInt32)))
    {
        return FALSE;
    }

    if (!RwStreamWriteInt32(stream, &animation->interpInfo->typeID, sizeof(RwInt32)))
    {
        return FALSE;
    }

    if (!RwStreamWriteInt32(stream, &animation->numFrames, sizeof(RwInt32)))
    {
        return FALSE;
    }

    if (!RwStreamWriteInt32(stream, &animation->flags, sizeof(RwInt32)))
    {
        return FALSE;
    }

    if (!RwStreamWriteReal(stream, &animation->duration, sizeof(RwReal)))
    {
        return FALSE;
    }

    return animation->interpInfo->keyFrameStreamWriteCB(animation, stream);
}

/* Platform-independent toolkit algorithm now owned by the reader. */
ABI RwInt32 RtAnimAnimationStreamGetSize(const RtAnimAnimation *animation)
{
    RwInt32 size;

    size = sizeof(RwInt32) * 4 + sizeof(RwReal); /* four ints and a real ahead of the key frames (#4452) */
    size += animation->interpInfo->keyFrameStreamGetSizeCB(animation);

    return size;
}

/* Platform-independent toolkit algorithm now owned by the reader. */
ABI RwUInt32 RtAnimAnimationGetNumNodes(const RtAnimAnimation *a)
{
    if (!a || !a->interpInfo || !a->pFrames || a->interpInfo->animKeyFrameSize < (RwInt32)sizeof(RtAnimKeyFrameHeader)) return 0;
    for (RwInt32 n = 0; n < a->numFrames; ++n) {
        const RtAnimKeyFrameHeader *f = (const void *)((const RwUInt8 *)a->pFrames + (size_t)n*a->interpInfo->animKeyFrameSize);
        if (f->prevFrame == a->pFrames) return n;
    }
    return 0;
}

/* Platform-independent toolkit algorithm now owned by the reader. */
ABI RwBool RtAnimInterpolatorSubAnimTime(RtAnimInterpolator *interp, RwReal time)
{
    if (!interp || !interp->pCurrentAnim || interp->numNodes <= 0 ||
        !isfinite(time) || time < 0 || !isfinite(interp->pCurrentAnim->duration) ||
        interp->pCurrentAnim->duration <= 0 || !isfinite(interp->currentTime + time)) return FALSE;
    RtAnimAnimation *anim;
    RwBool triggered = FALSE;
    RwBool looped = FALSE;

    triggered |=
        (interp->currentTime > interp->animCallBackTime) && (interp->currentTime - time <= interp->animCallBackTime);

    interp->currentTime -= time;
    anim = interp->pCurrentAnim;

    if (interp->currentTime < 0.0f)
    {
        RwReal duration = anim->duration;

        interp->currentTime = fmodf(interp->currentTime, duration);
        if (interp->currentTime < 0) interp->currentTime += duration;

        time = interp->currentTime;

        RtAnimInterpolatorSetCurrentAnim(interp, anim);
        RtAnimInterpolatorAddAnimTime(interp, time);

        triggered |= (interp->currentTime < interp->animCallBackTime);

        looped = TRUE;
    }
    else
    {
        RwInt32 numNodes;
        RtAnimInterpFrameHeader *interpFrameHdr;

        numNodes = interp->numNodes;

        interpFrameHdr = (RtAnimInterpFrameHeader *)rtANIMGETINTERPFRAME(interp, 0);

        while (numNodes--)
        {
            RwInt32 remaining = anim->numFrames;
            while (interp->currentTime < interpFrameHdr->keyFrame1->time)
            {
                if (remaining-- <= 0 || !interpFrameHdr->keyFrame1->prevFrame) return FALSE;
                interpFrameHdr->keyFrame2 = interpFrameHdr->keyFrame1;
                interpFrameHdr->keyFrame1 = (RtAnimKeyFrameHeader *)interpFrameHdr->keyFrame1->prevFrame;
            }

            RtAnimKeyFrameInterpolateMacro(interp, interpFrameHdr, interpFrameHdr->keyFrame1, interpFrameHdr->keyFrame2,
                                           interp->currentTime);

            interpFrameHdr = (RtAnimInterpFrameHeader *)((RwUInt8 *)interpFrameHdr + interp->currentInterpKeyFrameSize);
        }

        interp->pNextFrame = NULL;
    }

    if (triggered && interp->pAnimCallBack)
    {
        if (!interp->pAnimCallBack(interp, interp->pAnimCallBackData))
        {
            interp->pAnimCallBack = NULL;
        }
    }

    if (looped && interp->pAnimLoopCallBack)
    {
        if (!interp->pAnimLoopCallBack(interp, interp->pAnimLoopCallBackData))
        {
            interp->pAnimLoopCallBack = NULL;
        }
    }

    return TRUE;
}

/* Platform-independent toolkit algorithm now owned by the reader. */
ABI RwBool RtAnimInterpolatorAddAnimTime(RtAnimInterpolator *interp, RwReal time)
{
    if (!interp || !interp->pCurrentAnim || interp->numNodes <= 0 ||
        !isfinite(time) || time < 0 || !isfinite(interp->pCurrentAnim->duration) ||
        interp->pCurrentAnim->duration <= 0 || !isfinite(interp->currentTime + time)) return FALSE;
    if (time > 0.0f)
    {
        RtAnimAnimation *anim = interp->pCurrentAnim;
        RwReal duration = anim->duration;
        RwInt32 numNodes = interp->numNodes;
        RwBool looped = FALSE;
        RwBool triggered = FALSE;
        RwInt32 interpFrameIndex;
        RtAnimInterpFrameHeader *interpFrame;
        void *endGuard;

        triggered |= (interp->currentTime < interp->animCallBackTime) &&
                     (interp->currentTime + time >= interp->animCallBackTime);

        interp->currentTime += time;

        if (interp->currentTime > duration)
        {
            RwReal saveTime = interp->currentTime;

            looped = TRUE;

            triggered |= (saveTime - duration >= interp->animCallBackTime);
            saveTime = fmodf(saveTime, duration);
            if (saveTime == 0) saveTime = duration;

            interp->currentTime = saveTime;
            RtAnimInterpolatorSetCurrentAnim(interp, anim);
            interp->currentTime = saveTime;
        }

        if (!interp->pNextFrame)
        {
            RwReal saveTime = interp->currentTime;

            RtAnimInterpolatorSetCurrentAnim(interp, anim);
            interp->currentTime = saveTime;
        }

        endGuard = (RwUInt8 *)anim->pFrames + anim->numFrames * interp->currentAnimKeyFrameSize;

        /* Android tests its RunUVAnim here: PC always moves to the next key frames */
        interpFrameIndex = 0;
        while (interp->pNextFrame < endGuard)
        {
            RtAnimKeyFrameHeader *prevFrame;

            prevFrame = (RtAnimKeyFrameHeader *)((RtAnimKeyFrameHeader *)interp->pNextFrame)->prevFrame;

            if (prevFrame->time > interp->currentTime)
            {
                break;
            }

            RwInt32 attempts = 0;
            do
            {
                if (++attempts > numNodes) return FALSE;
                interpFrame = (RtAnimInterpFrameHeader *)rtANIMGETINTERPFRAME(interp, interpFrameIndex);

                interpFrameIndex++;
                if (interpFrameIndex >= numNodes)
                {
                    interpFrameIndex = 0;
                }
            } while (interpFrame->keyFrame2 != prevFrame);

            interpFrame->keyFrame1 = interpFrame->keyFrame2;
            interpFrame->keyFrame2 = (RtAnimKeyFrameHeader *)interp->pNextFrame;

            interp->pNextFrame = (RwUInt8 *)interp->pNextFrame + interp->currentAnimKeyFrameSize;
        }

        interpFrame = (RtAnimInterpFrameHeader *)rtANIMGETINTERPFRAME(interp, 0);
        for (interpFrameIndex = 0; interpFrameIndex < numNodes; interpFrameIndex++)
        {
            RtAnimKeyFrameInterpolateMacro(interp, interpFrame, interpFrame->keyFrame1, interpFrame->keyFrame2,
                                           interp->currentTime);

            interpFrame = (RtAnimInterpFrameHeader *)((RwUInt8 *)interpFrame + interp->currentInterpKeyFrameSize);
        }

        if (triggered && interp->pAnimCallBack)
        {
            if (!interp->pAnimCallBack(interp, interp->pAnimCallBackData))
            {
                interp->pAnimCallBack = NULL;
            }
        }

        if (looped && interp->pAnimLoopCallBack)
        {
            if (!interp->pAnimLoopCallBack(interp, interp->pAnimLoopCallBackData))
            {
                interp->pAnimLoopCallBack = NULL;
            }
        }
    }

    return TRUE;
}

/* Platform-independent toolkit algorithm now owned by the reader. */
ABI RwBool RtAnimInterpolatorSetCurrentTime(RtAnimInterpolator *anim, RwReal time)
{
    if (!anim || !isfinite(time)) return FALSE;
    RwReal offset;

    offset = time - anim->currentTime;

    if (offset < 0.0f)
    {
        return RtAnimInterpolatorSubAnimTime(anim, -offset);
    }
    else
    {
        return RtAnimInterpolatorAddAnimTime(anim, offset);
    }

    return TRUE;
}

/* Platform-independent toolkit algorithm now owned by the reader. */
ABI RwBool RtAnimAnimationMakeDelta(RtAnimAnimation *animation, RwInt32 numNodes, RwReal time)
{
    RtAnimInterpolator *pAnim;
    RwInt32 i;
    RwInt32 interpKeyFrameSize;
    RtAnimKeyFrameHeader *pAnimNodeFrame;
    RtAnimKeyFrameHeader *pAnimationNodeFrame;
    RtAnimKeyFrameHeader *pNextAnimFrame;
    RtAnimKeyFrameHeader *pSearchFrame;

    interpKeyFrameSize = animation->interpInfo->interpKeyFrameSize;
    pAnim = RtAnimInterpolatorCreate(numNodes, interpKeyFrameSize);

    if (!pAnim)
    {
        return FALSE;
    }

    RtAnimInterpolatorSetCurrentAnim(pAnim, animation);
    RtAnimInterpolatorSetCurrentTime(pAnim, time);

    pAnimNodeFrame = (RtAnimKeyFrameHeader *)rtANIMGETINTERPFRAME(pAnim, 0);

    pAnimationNodeFrame = (RtAnimKeyFrameHeader *)animation->pFrames;

    for (i = 0; i < numNodes; i++)
    {
        pNextAnimFrame = pAnimationNodeFrame;

        while (TRUE)
        {
            animation->interpInfo->keyFrameMulRecipCB(pNextAnimFrame, pAnimNodeFrame);

            if (pNextAnimFrame->time == animation->duration)
            {
                break;
            }

            pSearchFrame = pNextAnimFrame;
            while (pSearchFrame->prevFrame != pNextAnimFrame)
            {
                pSearchFrame = (RtAnimKeyFrameHeader *)((RwUInt8 *)pSearchFrame + pAnim->currentAnimKeyFrameSize);
            }

            pNextAnimFrame = pSearchFrame;
        }

        pAnimNodeFrame = (RtAnimKeyFrameHeader *)((RwUInt8 *)pAnimNodeFrame + pAnim->currentInterpKeyFrameSize);
        pAnimationNodeFrame = (RtAnimKeyFrameHeader *)((RwUInt8 *)pAnimationNodeFrame + pAnim->currentAnimKeyFrameSize);
    }

    RtAnimInterpolatorDestroy(pAnim);

    return TRUE;
}

/* Platform-independent toolkit algorithm now owned by the reader. */
ABI RwBool RtAnimInterpolatorBlend(RtAnimInterpolator *outAnim, RtAnimInterpolator *inAnim1, RtAnimInterpolator *inAnim2,
                               RwReal alpha)
{
    RwInt32 i;

    for (i = 0; i < outAnim->numNodes; i++)
    {
        outAnim->keyFrameBlendCB(rtANIMGETINTERPFRAME(outAnim, i), rtANIMGETINTERPFRAME(inAnim1, i),
                                 rtANIMGETINTERPFRAME(inAnim2, i), alpha);
    }

    return TRUE;
}

/* Platform-independent toolkit algorithm now owned by the reader. */
ABI RwBool RtAnimInterpolatorAddTogether(RtAnimInterpolator *outAnim, RtAnimInterpolator *inAnim1,
                                     RtAnimInterpolator *inAnim2)
{
    RwInt32 i;

    for (i = 0; i < outAnim->numNodes; i++)
    {
        outAnim->keyFrameAddCB(rtANIMGETINTERPFRAME(outAnim, i), rtANIMGETINTERPFRAME(inAnim1, i),
                               rtANIMGETINTERPFRAME(inAnim2, i));
    }

    return TRUE;
}

/* Platform-independent toolkit algorithm now owned by the reader. */
ABI RwBool RtAnimInterpolatorBlendSubInterpolator(RtAnimInterpolator *outAnim, RtAnimInterpolator *inAnim1,
                                              RtAnimInterpolator *inAnim2, RwReal alpha)
{
    RwInt32 i;

    if (outAnim->isSubInterpolator == TRUE)
    {
        RwInt32 outOffset = outAnim->offsetInParent;
        RwInt32 in1Offset = inAnim1->offsetInParent;
        RwInt32 in2Offset = inAnim2->offsetInParent;

        for (i = outAnim->offsetInParent; i < outAnim->numNodes + outAnim->offsetInParent; i++)
        {
            outAnim->keyFrameBlendCB(rtANIMGETINTERPFRAME(outAnim, i - outOffset),
                                     rtANIMGETINTERPFRAME(inAnim1, i - in1Offset),
                                     rtANIMGETINTERPFRAME(inAnim2, i - in2Offset), alpha);
        }
    }
    else if (inAnim1->isSubInterpolator == TRUE)
    {
        memcpy(rtANIMGETINTERPFRAME(outAnim, 0), rtANIMGETINTERPFRAME(inAnim2, 0),
               inAnim1->offsetInParent * outAnim->currentInterpKeyFrameSize);

        for (i = inAnim1->offsetInParent; i < inAnim1->offsetInParent + inAnim1->numNodes; i++)
        {
            outAnim->keyFrameBlendCB(rtANIMGETINTERPFRAME(outAnim, i),
                                     rtANIMGETINTERPFRAME(inAnim1, i - inAnim1->offsetInParent),
                                     rtANIMGETINTERPFRAME(inAnim2, i), alpha);
        }

        memcpy(rtANIMGETINTERPFRAME(outAnim, inAnim1->numNodes + inAnim1->offsetInParent),
               rtANIMGETINTERPFRAME(inAnim2, inAnim1->numNodes + inAnim1->offsetInParent),
               (outAnim->numNodes - (inAnim1->numNodes + inAnim1->offsetInParent)) *
                   outAnim->currentInterpKeyFrameSize);
    }
    else
    {
        memcpy(rtANIMGETINTERPFRAME(outAnim, 0), rtANIMGETINTERPFRAME(inAnim1, 0),
               inAnim2->offsetInParent * outAnim->currentInterpKeyFrameSize);

        for (i = inAnim2->offsetInParent; i < inAnim2->offsetInParent + inAnim2->numNodes; i++)
        {
            outAnim->keyFrameBlendCB(rtANIMGETINTERPFRAME(outAnim, i), rtANIMGETINTERPFRAME(inAnim1, i),
                                     rtANIMGETINTERPFRAME(inAnim2, i - inAnim2->offsetInParent), alpha);
        }

        memcpy(rtANIMGETINTERPFRAME(outAnim, inAnim2->numNodes + inAnim2->offsetInParent),
               rtANIMGETINTERPFRAME(inAnim1, inAnim2->numNodes + inAnim2->offsetInParent),
               (outAnim->numNodes - (inAnim2->numNodes + inAnim2->offsetInParent)) *
                   outAnim->currentInterpKeyFrameSize);
    }

    return TRUE;
}

/* Platform-independent toolkit algorithm now owned by the reader. */
ABI RwBool RtAnimInterpolatorAddSubInterpolator(RtAnimInterpolator *outAnim, RtAnimInterpolator *mainAnim,
                                            RtAnimInterpolator *subAnim)
{
    RwInt32 i;
    RwInt32 outOffset;

    if (!outAnim || !mainAnim || !subAnim) return FALSE;
    outOffset = 0;
    if (!outAnim->isSubInterpolator)
    {
        outOffset = subAnim->offsetInParent;
    }

    if (!outAnim || !mainAnim || !subAnim || !outAnim->keyFrameAddCB ||
        subAnim->offsetInParent < 0 || subAnim->numNodes < 0 ||
        subAnim->offsetInParent > mainAnim->numNodes ||
        subAnim->numNodes > mainAnim->numNodes - subAnim->offsetInParent ||
        outOffset > outAnim->numNodes || subAnim->numNodes > outAnim->numNodes - outOffset) return FALSE;
    for (i = 0; i < subAnim->numNodes; i++)
    {
        outAnim->keyFrameAddCB(rtANIMGETINTERPFRAME(outAnim, i + outOffset),
                               rtANIMGETINTERPFRAME(mainAnim, i + subAnim->offsetInParent),
                               rtANIMGETINTERPFRAME(subAnim, i));
    }

    return TRUE;
}
