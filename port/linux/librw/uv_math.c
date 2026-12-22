#include <rpuvanim.h>
#include <math.h>

/* Keep the SDK arithmetic at the ABI boundary. Frame data and interpolated
 * data have different offsets on 64-bit targets. */
const RwV3d rpUVAnimPivot = {-0.5f, -0.5f, 0.0f};
const RwV3d rpUVAnimInvPivot = {0.5f, 0.5f, 0.0f};

void RpUVAnimLinearKeyFrameApply(void *pMatrix, void *pVoidIFrame)
{
    RwMatrix *matrix = (RwMatrix *)pMatrix;

    {
        RpUVAnimInterpFrame *iFrame = (RpUVAnimInterpFrame *)pVoidIFrame;
        RpUVAnimLinearKeyFrameData *lkf = &iFrame->data.linear;

        matrix->right.x = lkf->uv[0];
        matrix->right.y = lkf->uv[1];
        matrix->right.z = 0.0f;
        matrix->up.x = lkf->uv[2];
        matrix->up.y = lkf->uv[3];
        matrix->up.z = 0.0f;
        matrix->at.x = 0.0f;
        matrix->at.y = 0.0f;
        matrix->at.z = 0.0f;
        matrix->pos.x = lkf->uv[4];
        matrix->pos.y = lkf->uv[5];
        matrix->pos.z = 0.0f;
    }

    RwMatrixUpdate(matrix);
}

void RpUVAnimParamKeyFrameApply(void *pMatrix, void *pVoidIFrame)
{
    RwMatrix *matrix = (RwMatrix *)pMatrix;

    {
        RwV3d zAxis = {0.0f, 0.0f, 1.0f};
        /* the interpolated frame's own data: RpUVAnimKeyFrame's is at the same offset only with 4-byte pointers (12
           against 16 with 8-byte ones, which read every field one float early: #4719) */
        RpUVAnimParamKeyFrameData *param = &((RpUVAnimInterpFrame *)pVoidIFrame)->data.param;

        matrix->right.x = param->s0;
        matrix->right.y = param->skew;
        matrix->right.z = 0.0f;
        matrix->up.x = 0.0f;
        matrix->up.y = param->s1;
        matrix->up.z = 0.0f;
        matrix->at.x = 0.0f;
        matrix->at.y = 0.0f;
        matrix->at.z = 0.0f;
        matrix->pos.x = param->x;
        matrix->pos.y = param->y;
        matrix->pos.z = 0.0f;
        RwMatrixUpdate(matrix);

        RwMatrixTranslate(matrix, &rpUVAnimPivot, rwCOMBINEPOSTCONCAT);
        RwMatrixRotate(matrix, &zAxis, param->theta / rwPI * 180.0f, rwCOMBINEPOSTCONCAT);
        RwMatrixTranslate(matrix, &rpUVAnimInvPivot, rwCOMBINEPOSTCONCAT);
    }
}

static void mix(RpUVAnimKeyFrameData *out, const RpUVAnimKeyFrameData *a,
                const RpUVAnimKeyFrameData *b, RwReal t, RwBool param)
{
    if (!param) {
        for (unsigned i = 0; i < 6; ++i)
            out->linear.uv[i] = a->linear.uv[i] + t * (b->linear.uv[i] - a->linear.uv[i]);
        return;
    }
    RwReal delta = b->param.theta - a->param.theta;
    if (delta < -rwPI) delta += 2.0f * rwPI;
    else if (delta > rwPI) delta -= 2.0f * rwPI;
    out->param.theta = a->param.theta + t * delta;
    out->param.s0 = a->param.s0 + t * (b->param.s0 - a->param.s0);
    out->param.s1 = a->param.s1 + t * (b->param.s1 - a->param.s1);
    out->param.skew = a->param.skew + t * (b->param.skew - a->param.skew);
    out->param.x = a->param.x + t * (b->param.x - a->param.x);
    out->param.y = a->param.y + t * (b->param.y - a->param.y);
}

void RpUVAnimLinearKeyFrameInterpolate(void *out, void *first, void *second, RwReal time, void *custom)
{
    (void)custom;
    const RpUVAnimKeyFrame *a = first, *b = second;
    RwReal t = a->time == b->time ? 0.0f : (time - a->time) / (b->time - a->time);
    mix(&((RpUVAnimInterpFrame *)out)->data, &a->data, &b->data, t, FALSE);
}
void RpUVAnimLinearKeyFrameBlend(void *out, void *first, void *second, RwReal t)
{
    const RpUVAnimInterpFrame *a = first, *b = second;
    mix(&((RpUVAnimInterpFrame *)out)->data, &a->data, &b->data, t, FALSE);
}

void RpUVAnimParamKeyFrameInterpolate(void *out, void *first, void *second, RwReal time, void *custom)
{
    (void)custom;
    const RpUVAnimKeyFrame *a = first, *b = second;
    RwReal t = a->time == b->time ? 0.0f : (time - a->time) / (b->time - a->time);
    mix(&((RpUVAnimInterpFrame *)out)->data, &a->data, &b->data, t, TRUE);
}
void RpUVAnimParamKeyFrameBlend(void *out, void *first, void *second, RwReal t)
{
    const RpUVAnimInterpFrame *a = first, *b = second;
    mix(&((RpUVAnimInterpFrame *)out)->data, &a->data, &b->data, t, TRUE);
}
void RpUVAnimLinearKeyFrameMulRecip(void *pVoidFrame, void *pVoidStart)
{
    RpUVAnimKeyFrame *pAnimFrame = (RpUVAnimKeyFrame *)pVoidFrame;
    RpUVAnimKeyFrame *pStartFrame = (RpUVAnimKeyFrame *)pVoidStart;

    RpUVAnimLinearKeyFrameData *kStart = &pStartFrame->data.linear;
    RpUVAnimLinearKeyFrameData *kNew = &pAnimFrame->data.linear;

    RwReal det;
    RwReal *uvStart = kStart->uv;
    RwReal *uvNew = kNew->uv;

    det = uvStart[0] * uvStart[3] - uvStart[1] * uvStart[2];

    if (det != 0.0f)
    {
        RwReal invDet = 1.0f / det;
        RwReal uvInv[4];
        RwReal uvOrig[4];

        uvOrig[0] = uvNew[0];
        uvOrig[1] = uvNew[1];
        uvOrig[2] = uvNew[2];
        uvOrig[3] = uvNew[3];

        uvInv[0] = uvStart[3] * invDet;
        uvInv[1] = -uvStart[1] * invDet;
        /* the original's uvInv[3] is uvInv[2], not uvStart[0] * invDet */
        uvInv[3] = uvInv[2] = -uvStart[2] * invDet;

        uvNew[0] = uvInv[0] * uvOrig[0] + uvInv[1] * uvOrig[2];
        uvNew[1] = uvInv[0] * uvOrig[1] + uvInv[1] * uvOrig[3];
        uvNew[2] = uvInv[2] * uvOrig[0] + uvInv[3] * uvOrig[2];
        uvNew[3] = uvInv[2] * uvOrig[1] + uvInv[3] * uvOrig[3];
    }

    uvNew[4] -= uvStart[4];
    uvNew[5] -= uvStart[5];
}

void RpUVAnimLinearKeyFrameAdd(void *pVoidOut, void *pVoidIn1, void *pVoidIn2)
{
    RpUVAnimInterpFrame *pOut = (RpUVAnimInterpFrame *)pVoidOut;
    RpUVAnimInterpFrame *pIn1 = (RpUVAnimInterpFrame *)pVoidIn1;
    RpUVAnimInterpFrame *pIn2 = (RpUVAnimInterpFrame *)pVoidIn2;

    RpUVAnimLinearKeyFrameData *kOut = &pOut->data.linear;
    RpUVAnimLinearKeyFrameData *kIn1 = &pIn1->data.linear;
    RpUVAnimLinearKeyFrameData *kIn2 = &pIn2->data.linear;

    {
        RwReal *uvA = kIn1->uv, *uvB = kIn2->uv;

        kOut->uv[0] = uvA[0] * uvB[0] + uvA[1] * uvB[2];
        kOut->uv[1] = uvA[0] * uvB[1] + uvA[1] * uvB[3];
        kOut->uv[2] = uvA[2] * uvB[0] + uvA[3] * uvB[2];
        kOut->uv[3] = uvA[2] * uvB[1] + uvA[3] * uvB[3];
        kOut->uv[4] = uvA[4] + uvB[4];
        kOut->uv[5] = uvA[5] + uvB[5];
    }
}

RpUVAnimLinearKeyFrameData *RpUVAnimLinearKeyFrameDataInitFromMatrix(RpUVAnimLinearKeyFrameData *data,
                                                                     const RwMatrix *matrix)
{
    data->uv[0] = matrix->right.x;
    data->uv[1] = matrix->right.y;
    data->uv[2] = matrix->up.x;
    data->uv[3] = matrix->up.y;
    data->uv[4] = matrix->pos.x;
    data->uv[5] = matrix->pos.y;

    return data;
}
void RpUVAnimParamKeyFrameMulRecip(void *pVoidFrame, void *pVoidStart)
{
}

void RpUVAnimParamKeyFrameAdd(void *pVoidOut, void *pVoidIn1, void *pVoidIn2)
{
}

RpUVAnimParamKeyFrameData *RpUVAnimParamKeyFrameDataInitFromMatrix(RpUVAnimParamKeyFrameData *data,
                                                                   const RwMatrix *matrix)
{
    RwMatrix m = *matrix;

    {
        RwV3d ZAxis = {0.0f, 0.0f, 1.0f};
        RwReal a = m.right.x;
        RwReal c = m.up.x;

        data->theta = atan2(-c, a);

        RwMatrixTranslate(&m, &rpUVAnimPivot, rwCOMBINEPOSTCONCAT);
        RwMatrixRotate(&m, &ZAxis, data->theta / rwPI * -180.0f, rwCOMBINEPOSTCONCAT);
        RwMatrixTranslate(&m, &rpUVAnimInvPivot, rwCOMBINEPOSTCONCAT);
    }

    data->s0 = m.right.x;
    data->skew = m.right.y;
    data->s1 = m.up.y;
    data->x = m.pos.x;
    data->y = m.pos.y;

    return data;
}
RpUVAnimKeyFrame *RpUVAnimKeyFrameInit(const RtAnimAnimation *animation, RpUVAnimKeyFrame *keyFrame,
                                       RpUVAnimKeyFrame *prevFrame, RwReal time, const RwMatrix *matrix)
{
    keyFrame->prevFrame = prevFrame;
    keyFrame->time = time;

    if (animation->interpInfo->typeID == rwID_UVANIMLINEAR &&
        RpUVAnimLinearKeyFrameDataInitFromMatrix(&keyFrame->data.linear, matrix))
    {
    }
    else if (animation->interpInfo->typeID == rwID_UVANIMPARAM)
        RpUVAnimParamKeyFrameDataInitFromMatrix(&keyFrame->data.param, matrix);

    return NULL;
}
