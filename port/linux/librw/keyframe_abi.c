#include "keyframe_abi.h"
#include <math.h>
#include <stdint.h>

/* CPU implementation: no engine instance or PC callback forwarding. */
/* how close to 1 the rotations' cosine may come before the slerp falls back to a lerp */
#define rpHANIMSLERPEPSILON ((RwReal)0.001) /* real name unknown */

/* a key frame's streamed reals: its time, its rotation's four and its translation's three (then its previous frame's
   offset, an RwInt32) */
#define rpHANIMKEYFRAMESTREAMREALS 8 /* real name unknown */

KEYFRAME_ABI void RpHAnimKeyFrameApply(void *pMatrix, void *pVoidIFrame)
{
    RpHAnimInterpFrame *iFrame = (RpHAnimInterpFrame *)pVoidIFrame;

    RtQuatUnitConvertToMatrix(&iFrame->q, (RwMatrix *)pMatrix);
    ((RwMatrix *)pMatrix)->pos.x = iFrame->t.x;
    ((RwMatrix *)pMatrix)->pos.y = iFrame->t.y;
    ((RwMatrix *)pMatrix)->pos.z = iFrame->t.z;
}

/* The flip negates the imaginary part, then the real part, as the SDK object does (Android's stdkey_hanim.cpp has a
   macro of its own in this order); rtquat.h's RtQuatNegate negates the real part first, which gives VC6 other code here
   and in RpHAnimKeyFrameBlend */
KEYFRAME_ABI void RpHAnimKeyFrameInterpolate(void *pVoidOut, void *pVoidIn1, void *pVoidIn2, RwReal time, void *customData)
{
    RpHAnimInterpFrame *pOut = (RpHAnimInterpFrame *)pVoidOut;
    RpHAnimKeyFrame *pIn1 = (RpHAnimKeyFrame *)pVoidIn1;
    RpHAnimKeyFrame *pIn2 = (RpHAnimKeyFrame *)pVoidIn2;
    (void)customData;
    RwReal fAlpha;
    RwReal fCosTheta = (RwV3dDotProduct(&pIn1->q.imag, &pIn2->q.imag) + (pIn1->q.real * pIn2->q.real));
    RwReal fBeta;
    RwBool bObtuseTheta;

    fAlpha = ((time - pIn1->time) / (pIn2->time - pIn1->time));

    RpV3dInterpolate(&pOut->t, &pIn1->t, fAlpha, &pIn2->t);

    bObtuseTheta = (fCosTheta < ((RwReal)0));

    if (bObtuseTheta)
    {
        fCosTheta = -fCosTheta;
        RwV3dNegate(&pIn2->q.imag, &pIn2->q.imag);
        pIn2->q.real = -pIn2->q.real;
    }

    fBeta = ((RwReal)1) - fAlpha;

    if (!(fCosTheta >= (((RwReal)1) - rpHANIMSLERPEPSILON)))
    {
        RwReal fTheta;
        RwReal fCosecTheta;

        fTheta = acosf(fCosTheta);
        fCosecTheta = 1.0f / sinf(fTheta);

        fBeta *= fTheta;
        fBeta = sinf(fBeta);
        fBeta *= fCosecTheta;

        fAlpha *= fTheta;
        fAlpha = sinf(fAlpha);
        fAlpha *= fCosecTheta;
    }

    pOut->q.imag.x = fBeta * pIn1->q.imag.x + fAlpha * pIn2->q.imag.x;
    pOut->q.imag.y = fBeta * pIn1->q.imag.y + fAlpha * pIn2->q.imag.y;
    pOut->q.imag.z = fBeta * pIn1->q.imag.z + fAlpha * pIn2->q.imag.z;
    pOut->q.real = fBeta * pIn1->q.real + fAlpha * pIn2->q.real;
}

KEYFRAME_ABI void RpHAnimKeyFrameBlend(void *pVoidOut, void *pVoidIn1, void *pVoidIn2, RwReal fAlpha)
{
    RpHAnimInterpFrame *pOut = (RpHAnimInterpFrame *)pVoidOut;
    RpHAnimInterpFrame *pIn1 = (RpHAnimInterpFrame *)pVoidIn1;
    RpHAnimInterpFrame *pIn2 = (RpHAnimInterpFrame *)pVoidIn2;
    RwReal fBeta, fTheta;
    RwReal fCosTheta = (RwV3dDotProduct(&pIn1->q.imag, &pIn2->q.imag) + pIn1->q.real * pIn2->q.real);
    RwBool bObtuseTheta;

    RpV3dInterpolate(&pOut->t, &pIn1->t, fAlpha, &pIn2->t);

    bObtuseTheta = (fCosTheta < ((RwReal)0));

    if (bObtuseTheta)
    {
        fCosTheta = -fCosTheta;
        RwV3dNegate(&pIn2->q.imag, &pIn2->q.imag);
        pIn2->q.real = -pIn2->q.real;
    }

    fBeta = ((RwReal)1) - fAlpha;

    if (!(fCosTheta >= (((RwReal)1) - rpHANIMSLERPEPSILON)))
    {
        RwReal fCosecTheta;

        fTheta = acosf(fCosTheta);
        fCosecTheta = 1.0f / sinf(fTheta);

        fBeta *= fTheta;
        fBeta = sinf(fBeta);
        fBeta *= fCosecTheta;

        fAlpha *= fTheta;
        fAlpha = sinf(fAlpha);
        fAlpha *= fCosecTheta;
    }

    pOut->q.imag.x = fBeta * pIn1->q.imag.x + fAlpha * pIn2->q.imag.x;
    pOut->q.imag.y = fBeta * pIn1->q.imag.y + fAlpha * pIn2->q.imag.y;
    pOut->q.imag.z = fBeta * pIn1->q.imag.z + fAlpha * pIn2->q.imag.z;
    pOut->q.real = fBeta * pIn1->q.real + fAlpha * pIn2->q.real;
}

/* A streamed key has eight floats and one signed 32-bit byte offset. */
#define KEYFRAME_DISK_SIZE 36

static RwBool validFrames(const RtAnimAnimation *animation)
{
    return animation && animation->numFrames >= 0 &&
           animation->numFrames <= INT32_MAX / KEYFRAME_DISK_SIZE &&
           (animation->numFrames == 0 || animation->pFrames);
}

KEYFRAME_ABI RtAnimAnimation *RpHAnimKeyFrameStreamRead(RwStream *stream, RtAnimAnimation *animation)
{
    if (!stream || !validFrames(animation)) return NULL;
    RpHAnimKeyFrame *frames = animation->pFrames;
    for (RwInt32 i = 0; i < animation->numFrames; ++i) {
        RwInt32 offset;
        RwReal values[8];
        if (!RwStreamReadReal(stream, values, sizeof(values)) ||
            !RwStreamReadInt32(stream, &offset, sizeof(offset))) return NULL;
        if (offset < 0 || offset % KEYFRAME_DISK_SIZE != 0 ||
            offset / KEYFRAME_DISK_SIZE >= animation->numFrames) return NULL;
        frames[i].time = values[0];
        frames[i].q = (RtQuat){{values[1], values[2], values[3]}, values[4]};
        frames[i].t = (RwV3d){values[5], values[6], values[7]};
        frames[i].prevFrame = &frames[offset / KEYFRAME_DISK_SIZE];
    }
    return animation;
}

KEYFRAME_ABI RwBool RpHAnimKeyFrameStreamWrite(const RtAnimAnimation *animation, RwStream *stream)
{
    if (!stream || !validFrames(animation)) return FALSE;
    const RpHAnimKeyFrame *frames = animation->pFrames;
    for (RwInt32 i = 0; i < animation->numFrames; ++i) {
        uintptr_t base = (uintptr_t)frames, previous = (uintptr_t)frames[i].prevFrame;
        if (previous < base) return FALSE;
        uintptr_t bytes = previous - base;
        if (bytes % sizeof(*frames) != 0 ||
            bytes / sizeof(*frames) >= (uintptr_t)animation->numFrames) return FALSE;
        RwInt32 offset = (RwInt32)(bytes / sizeof(*frames)) * KEYFRAME_DISK_SIZE;
        RwReal values[8] = {frames[i].time, frames[i].q.imag.x, frames[i].q.imag.y,
            frames[i].q.imag.z, frames[i].q.real, frames[i].t.x, frames[i].t.y, frames[i].t.z};
        if (!RwStreamWriteReal(stream, values, sizeof(values)) ||
            !RwStreamWriteInt32(stream, &offset, sizeof(offset))) return FALSE;
    }
    return TRUE;
}

KEYFRAME_ABI RwInt32 RpHAnimKeyFrameStreamGetSize(const RtAnimAnimation *animation)
{
    return validFrames(animation) ? animation->numFrames * KEYFRAME_DISK_SIZE : 0;
}

KEYFRAME_ABI void RpHAnimKeyFrameMulRecip(void *pVoidFrame, void *pVoidStart)
{
    RpHAnimKeyFrame *pAnimFrame = (RpHAnimKeyFrame *)pVoidFrame;
    RpHAnimKeyFrame *pStartFrame = (RpHAnimKeyFrame *)pVoidStart;
    RtQuat qInverse, qFrame;
    /* Reciprocal is undefined for a zero quaternion; do not use uninitialized data. */
    if (!(RtQuatModulusSquaredMacro(&pStartFrame->q) > 0)) return;

    RtQuatReciprocal(&qInverse, &pStartFrame->q);

    qFrame = pAnimFrame->q;
    RtQuatMultiply(&pAnimFrame->q, &qInverse, &qFrame);

    RwV3dSub(&pAnimFrame->t, &pAnimFrame->t, &pStartFrame->t);
}

KEYFRAME_ABI void RpHAnimKeyFrameAdd(void *pVoidOut, void *pVoidIn1, void *pVoidIn2)
{
    RpHAnimInterpFrame *pOut = (RpHAnimInterpFrame *)pVoidOut;
    RpHAnimInterpFrame *pIn1 = (RpHAnimInterpFrame *)pVoidIn1;
    RpHAnimInterpFrame *pIn2 = (RpHAnimInterpFrame *)pVoidIn2;

    /* Snapshot both operands because SDK multiply macros are not alias-safe. */
    RtQuat first = pIn1->q, second = pIn2->q;
    RtQuatMultiply(&pOut->q, &first, &second);

    RwV3dAdd(&pOut->t, &pIn1->t, &pIn2->t);
}
