#include "math_abi.h"
#include <stddef.h>
#include <math.h>
#include <stdlib.h>
#include <rpcriter.h>
#include "quaternion_abi.h"

_Static_assert(sizeof(RwMatrix) == 64 && offsetof(RwMatrix, right) == 0 && offsetof(RwMatrix, flags) == 12 &&
               offsetof(RwMatrix, up) == 16 && offsetof(RwMatrix, at) == 32 && offsetof(RwMatrix, pos) == 48 &&
               sizeof(RwV3d) == 12 && rwMATRIXTYPEORTHONORMAL == 3 && rwMATRIXINTERNALIDENTITY == 0x20000, "Matrix ABI");
void ReaderMatrixProduct(void *, const void *, const void *, int);
void ReaderMatrixInverse(void *, const void *, int);
void ReaderTransform(void *, const void *, int, const void *, int);
static RwInt32 optimizations = rwMATRIXOPTIMIZE_IDENTITY;
static RwMatrixTolerance tolerances = {0.01f, 0.01f, 0.01f};
static RwInt32 blockSize = 256, preallocBlocks = 1;
static RwFreeList *matrixPool;
static RwFreeList poolStorage;
static void MathError(RwBool zeroLength)
{
    RwError error = {0};
    error.pluginID = rwID_COREPLUGIN;
    error.errorCode = zeroLength ? _rwerror(E_RW_ZEROLENGTH) :
        _rwerror(E_RW_BADPARAM, "Invalid combination type");
    RwErrorSet(&error);
}
static rwMatrixMultFn product;
static rwVectorMultFn transformPoint, transformVector;
static rwVectorsMultFn transformPoints, transformVectors;

void LibrwBindMath(const LibrwMathHost *host)
{
    (void)host; /* Compatibility only: reader owns services and state. */
    product = NULL;
    LibrwVectorOverride(NULL, NULL, NULL, NULL);
}
void LibrwMatrixOverride(rwMatrixMultFn multiply) { product = multiply; }
void LibrwVectorOverride(rwVectorMultFn point, rwVectorsMultFn points, rwVectorMultFn vector, rwVectorsMultFn vectors)
{
    transformPoint = point;
    transformPoints = points;
    transformVector = vector;
    transformVectors = vectors;
}

static int identity(void) { return optimizations & rwMATRIXINTERNALIDENTITY; }
RwReal ReaderRoot(float x) { return _rwSqrt(x); }
RwReal ReaderInverseRoot(float x) { return _rwInvSqrt(x); }

MATH_ABI RwMatrix *RwMatrixCreate(void)
{
    RwMatrix *m = matrixPool ? (RwMatrix *)RwFreeListAlloc(matrixPool, rwMEMHINTDUR_EVENT | rwID_MATRIX) : NULL;
    if (m) { *m = (RwMatrix){0}; RwMatrixSetIdentityMacro(m); }
    return m;
}
MATH_ABI RwBool RwMatrixDestroy(RwMatrix *m)
{
    if (!m || !matrixPool) return FALSE;
    RwFreeListFree(matrixPool, m);
    return TRUE;
}
MATH_ABI RwMatrix *RwMatrixUpdate(RwMatrix *m)
{
    m->flags &= ~(rwMATRIXINTERNALIDENTITY | rwMATRIXTYPEMASK);
    return m;
}
MATH_ABI RwMatrix *RwMatrixMultiply(RwMatrix *out, const RwMatrix *a, const RwMatrix *b)
{
    if (product && !(identity() && ((a->flags | b->flags) & rwMATRIXINTERNALIDENTITY))) {
        RwUInt32 flags = a->flags & b->flags;
        product(out, a, b);
        out->flags = flags;
    } else ReaderMatrixProduct(out, a, b, identity());
    return out;
}
MATH_ABI RwMatrix *RwMatrixInvert(RwMatrix *out, const RwMatrix *m)
{
    ReaderMatrixInverse(out, m, identity());
    return out;
}
static RwMatrix *badOp(void)
{
    MathError(FALSE);
    return NULL;
}
MATH_ABI RwMatrix *RwMatrixTransform(RwMatrix *m, const RwMatrix *t, RwOpCombineType op)
{
    RwMatrix result;
    switch (op) {
    case rwCOMBINEREPLACE: *m = *t; return m;
    case rwCOMBINEPRECONCAT: RwMatrixMultiply(&result, t, m); break;
    case rwCOMBINEPOSTCONCAT: RwMatrixMultiply(&result, m, t); break;
    default: return badOp();
    }
    *m = result;
    return m;
}
MATH_ABI RwMatrix *RwMatrixTranslate(RwMatrix *m, const RwV3d *v, RwOpCombineType op)
{
    RwV3d d = *v;
    if (op == rwCOMBINEREPLACE) {
        RwMatrixSetIdentityMacro(m);
        m->pos = d;
    } else if (op == rwCOMBINEPOSTCONCAT) {
        RwV3dAdd(&m->pos, &m->pos, &d);
    } else if (op == rwCOMBINEPRECONCAT) {
        /* PC groups the last two terms before adding the first. */
        m->pos.x += d.x * m->right.x + (d.y * m->up.x + d.z * m->at.x);
        m->pos.y += d.x * m->right.y + (d.y * m->up.y + d.z * m->at.y);
        m->pos.z += d.x * m->right.z + (d.y * m->up.z + d.z * m->at.z);
    } else return badOp();
    m->flags &= ~rwMATRIXINTERNALIDENTITY;
    return m;
}
MATH_ABI RwMatrix *RwMatrixScale(RwMatrix *m, const RwV3d *v, RwOpCombineType op)
{
    RwV3d scale = *v;
    if (op == rwCOMBINEREPLACE) {
        RwMatrixSetIdentityMacro(m);
        m->right.x = scale.x;
        m->up.y = scale.y;
        m->at.z = scale.z;
    } else if (op == rwCOMBINEPRECONCAT) {
        RwV3dScale(&m->right, &m->right, scale.x);
        RwV3dScale(&m->up, &m->up, scale.y);
        RwV3dScale(&m->at, &m->at, scale.z);
    } else if (op == rwCOMBINEPOSTCONCAT) {
        RwV3d *rows[] = {&m->right, &m->up, &m->at, &m->pos};
        for (int i = 0; i < 4; ++i) {
            rows[i]->x *= scale.x;
            rows[i]->y *= scale.y;
            rows[i]->z *= scale.z;
        }
    } else return badOp();
    return RwMatrixUpdate(m);
}
MATH_ABI RwMatrix *RwMatrixRotateOneMinusCosineSine(RwMatrix *m, const RwV3d *axis, RwReal t, RwReal s, RwOpCombineType op)
{
    const float x = axis->x, y = axis->y, z = axis->z;
    RwMatrix rotation = {.flags = rwMATRIXTYPEORTHONORMAL,
        .right = {1 - (1 - x*x)*t, x*y*t + z*s, z*x*t - y*s},
        .up = {x*y*t - z*s, 1 - (1 - y*y)*t, y*z*t + x*s},
        .at = {z*x*t + y*s, y*z*t - x*s, 1 - (1 - z*z)*t}};
    return RwMatrixTransform(m, &rotation, op);
}
static float unit(RwV3d *v, const RwV3d *src)
{
    float length2 = RwV3dDotProduct(src, src);
    float factor = ReaderInverseRoot(length2);
    RwV3dScale(v, src, factor);
    return length2;
}
MATH_ABI RwMatrix *RwMatrixRotate(RwMatrix *m, const RwV3d *axis, RwReal angle, RwOpCombineType op)
{
    RwV3d v;
    unit(&v, axis);
    float a = angle * (rwPI / 180.0f);
    return RwMatrixRotateOneMinusCosineSine(m, &v, 1 - (float)cos(a), (float)sin(a), op);
}
MATH_ABI RwMatrix *RwMatrixOrthoNormalize(RwMatrix *dst, const RwMatrix *src)
{
    RwV3d rows[] = {src->right, src->up, src->at};
    float lengths[3], dots[3];
    for (int i = 0; i < 3; ++i) lengths[i] = unit(&rows[i], &rows[i]);
    for (int i = 0; i < 3; ++i) dots[i] = fabsf(RwV3dDotProduct(&rows[(i+1)%3], &rows[(i+2)%3]));
    int w = 2;
    if (!lengths[0]) w = 0;
    else if (!lengths[1]) w = 1;
    else if (lengths[2]) {
        int best = dots[0] < dots[1] ? 0 : 1;
        if (dots[best] < dots[2]) w = best;
    }
    int u = (w + 1) % 3, v = (w + 2) % 3;
    RwV3dCrossProduct(&rows[w], &rows[u], &rows[v]);
    unit(&rows[w], &rows[w]);
    RwV3dCrossProduct(&rows[v], &rows[w], &rows[u]);
    unit(&rows[v], &rows[v]);
    dst->right = rows[0]; dst->up = rows[1]; dst->at = rows[2]; dst->pos = src->pos;
    dst->flags = (dst->flags & ~(rwMATRIXTYPEMASK | rwMATRIXINTERNALIDENTITY)) | rwMATRIXTYPEORTHONORMAL;
    return dst;
}
MATH_ABI RwReal RwV3dLength(const RwV3d *v) { return ReaderRoot(RwV3dDotProduct(v, v)); }
MATH_ABI RwReal RwV3dNormalize(RwV3d *out, const RwV3d *in)
{
    float length = ReaderRoot(unit(out, in));
    if (length <= 0) MathError(TRUE);
    return length;
}
MATH_ABI RwV3d *RwV3dTransformPoint(RwV3d *out, const RwV3d *in, const RwMatrix *m)
{
    if (transformPoint) transformPoint(out, in, m);
    else ReaderTransform(out, in, 1, m, TRUE);
    return out;
}
MATH_ABI RwV3d *RwV3dTransformVector(RwV3d *out, const RwV3d *in, const RwMatrix *m)
{
    if (transformVector) transformVector(out, in, m);
    else ReaderTransform(out, in, 1, m, FALSE);
    return out;
}
MATH_ABI RwV3d *RwV3dTransformPoints(RwV3d *out, const RwV3d *in, RwInt32 count, const RwMatrix *m)
{
    if (transformPoints) transformPoints(out, in, count, m);
    else ReaderTransform(out, in, count, m, TRUE);
    return out;
}
MATH_ABI RwV3d *RwV3dTransformVectors(RwV3d *out, const RwV3d *in, RwInt32 count, const RwMatrix *m)
{
    if (transformVectors) transformVectors(out, in, count, m);
    else ReaderTransform(out, in, count, m, FALSE);
    return out;
}

static RwSplitBits roots[4096], inverseRoots[4096];
static RwBool tablesReady;
static void makeTables(void)
{
    for (RwUInt32 i = 0; i < 4096; ++i) {
        RwSplitBits input, value;
        input.nUInt = (i < 2048 ? 0x40000000u : 0x3f800000u) + ((i & 2047u) << 12);
        value.nReal = (RwReal)sqrt(input.nReal);
        roots[i].nUInt = value.nUInt - (i < 2048 ? 0x20000000u : 0x1fc00000u);
        value.nReal = (RwReal)(1.0f / sqrt(input.nReal));
        inverseRoots[i].nUInt = value.nUInt - (i < 2048 ? 0x1fc00000u : 0x20000000u);
    }
    tablesReady = TRUE;
}
static RwReal tableRoot(RwReal number, RwBool inverse)
{
    RwSplitBits bits;
    if (!tablesReady) makeTables();
    bits.nReal = number;
    if (bits.nUInt) {
        RwUInt32 rounded = bits.nUInt + 2048u;
        RwUInt32 index = (rounded & 0xfff000u) >> 12;
        bits.nUInt = (inverse ? inverseRoots[index].nUInt : roots[index].nUInt) +
            (((inverse ? ~rounded : rounded) >> 1) & 0x3fc00000u);
    }
    return bits.nReal;
}
MATH_ABI RwReal _rwSqrt(RwReal number) { return tableRoot(number, FALSE); }
MATH_ABI RwReal _rwInvSqrt(RwReal number) { return tableRoot(number, TRUE); }
MATH_ABI RwReal _rwV3dNormalize(RwV3d *out, const RwV3d *in)
{
    RwReal reciprocal = _rwInvSqrt(RwV3dDotProduct(in, in));
    RwV3dScale(out, in, reciprocal);
    return reciprocal;
}
MATH_ABI RwReal RwV2dLength(const RwV2d *in) { return _rwSqrt(in->x*in->x + in->y*in->y); }
MATH_ABI RwReal RwV2dNormalize(RwV2d *out, const RwV2d *in)
{
    RwReal squared = in->x*in->x + in->y*in->y;
    RwReal length = _rwSqrt(squared), reciprocal = _rwInvSqrt(squared);
    out->x = in->x * reciprocal; out->y = in->y * reciprocal;
    if (length <= 0) MathError(TRUE);
    return length;
}
MATH_ABI RwBool _rwVectorSetMultFn(rwVectorMultFn p, rwVectorsMultFn ps, rwVectorMultFn v, rwVectorsMultFn vs)
{ LibrwVectorOverride(p, ps, v, vs); return TRUE; }
MATH_ABI RwBool _rwMatrixSetMultFn(rwMatrixMultFn fn) { LibrwMatrixOverride(fn); return TRUE; }
MATH_ABI RwBool _rwMatrixSetOptimizations(RwInt32 flags) { optimizations = flags; return TRUE; }
MATH_ABI void *_rwVectorOpen(void *instance, RwInt32 offset, RwInt32 size)
{ (void)offset; (void)size; makeTables(); LibrwVectorOverride(NULL,NULL,NULL,NULL); return instance; }
MATH_ABI void *_rwVectorClose(void *instance, RwInt32 offset, RwInt32 size)
{ (void)offset; (void)size; LibrwVectorOverride(NULL,NULL,NULL,NULL); tablesReady = FALSE; return instance; }
MATH_ABI void RwMatrixSetFreeListCreateParams(RwInt32 block, RwInt32 prealloc)
{ blockSize = block; preallocBlocks = prealloc; }
MATH_ABI void *_rwMatrixOpen(void *instance, RwInt32 offset, RwInt32 size)
{
    (void)offset; (void)size;
    matrixPool = RwFreeListCreateAndPreallocateSpace(sizeof(RwMatrix), blockSize,
        rwMATRIXALIGNMENT, preallocBlocks, &poolStorage, rwMEMHINTDUR_GLOBAL | rwID_MATRIX);
    if (!matrixPool) return NULL;
    optimizations = rwMATRIXOPTIMIZE_IDENTITY;
    tolerances = (RwMatrixTolerance){0.01f,0.01f,0.01f};
    LibrwBindMath(NULL); LibrwBindQuaternion(NULL);
    return instance;
}
MATH_ABI void *_rwMatrixClose(void *instance, RwInt32 offset, RwInt32 size)
{
    (void)offset; (void)size;
    LibrwBindMath(NULL); LibrwBindQuaternion(NULL);
    if (matrixPool) RwFreeListDestroy(matrixPool);
    matrixPool = NULL;
    return instance;
}
MATH_ABI RwBool RwEngineGetMatrixTolerances(RwMatrixTolerance *out) { *out = tolerances; return TRUE; }
MATH_ABI RwBool RwEngineSetMatrixTolerances(const RwMatrixTolerance *in) { tolerances = *in; return TRUE; }

MATH_ABI RwReal _rwMatrixDeterminant(const RwMatrix *matrix)
{
    RwReal result;
    const RwV3d *mx = &matrix->right;
    const RwV3d *my = &matrix->up;
    const RwV3d *mz = &matrix->at;
    RwV3d cross;

    RwV3dCrossProduct(&cross, my, mz);
    result = RwV3dDotProduct(&cross, mx);

    return result;
}

MATH_ABI RwReal _rwMatrixOrthogonalError(const RwMatrix *matrix)
{
    RwReal result;
    const RwV3d *mx = &matrix->right;
    const RwV3d *my = &matrix->up;
    const RwV3d *mz = &matrix->at;
    RwV3d dot;

    dot.x = RwV3dDotProduct(my, mz);
    dot.y = RwV3dDotProduct(mz, mx);
    dot.z = RwV3dDotProduct(my, mx);
    result = RwV3dDotProduct(&dot, &dot);

    return result;
}

MATH_ABI RwReal _rwMatrixNormalError(const RwMatrix *matrix)
{
    RwReal result;
    const RwV3d *x = &matrix->right;
    const RwV3d *y = &matrix->up;
    const RwV3d *z = &matrix->at;
    RwV3d dot;

    dot.x = RwV3dDotProduct(x, x) - ((RwReal)1);
    dot.y = RwV3dDotProduct(y, y) - ((RwReal)1);
    dot.z = RwV3dDotProduct(z, z) - ((RwReal)1);
    result = RwV3dDotProduct(&dot, &dot);

    return result;
}

MATH_ABI RwReal _rwMatrixIdentityError(const RwMatrix *matrix)
{
    RwReal result;
    const RwV3d *mx = &matrix->right;
    const RwV3d *my = &matrix->up;
    const RwV3d *mz = &matrix->at;
    const RwV3d *mw = &matrix->pos;
    RwReal error_x;
    RwReal error_y;
    RwReal error_z;
    RwReal error_w;

    /* The three differences from 1 bracketed alike: their bracket nodes put VC6's scheduler region edge where the
     * original's at.x and up.x copies show it (docs/symptoms/2026-11-13-1532-*); bare, those copies come one multiply
     * early. Only the first one moves anything; the y and z ones compile the same either way (#2274) */
    error_x = (mx->x - ((RwReal)1));
    error_x = error_x * error_x + mx->y * mx->y + mx->z * mx->z;

    error_y = (my->y - ((RwReal)1));
    error_y = my->x * my->x + error_y * error_y + my->z * my->z;

    error_z = (mz->z - ((RwReal)1));
    error_z = mz->x * mz->x + mz->y * mz->y + error_z * error_z;

    /* Written out: RwV3dDotProduct(mw, mw) brackets each product, and VC6 schedules those differently from the
       original */
    error_w = mw->x * mw->x + mw->y * mw->y + mw->z * mw->z;

    result = error_x + error_y + error_z + error_w;

    return result;
}

MATH_ABI RwMatrix *RwMatrixOptimize(RwMatrix *matrix, const RwMatrixTolerance *tolerance)
{
    RwBool normal, orthogonal, identity;
    RwUInt32 flags;

    if (!tolerance)
    {
        tolerance = &tolerances;
    }

    normal = tolerance->Normal >= _rwMatrixNormalError(matrix);
    orthogonal = tolerance->Orthogonal >= _rwMatrixOrthogonalError(matrix);
    identity = normal && orthogonal && tolerance->Identity >= _rwMatrixIdentityError(matrix);

    flags = rwMatrixGetFlags(matrix);

    if (normal)
    {
        flags |= rwMATRIXTYPENORMAL;
    }
    else
    {
        flags &= ~rwMATRIXTYPENORMAL;
    }

    if (orthogonal)
    {
        flags |= rwMATRIXTYPEORTHOGONAL;
    }
    else
    {
        flags &= ~rwMATRIXTYPEORTHOGONAL;
    }

    if (identity)
    {
        flags |= rwMATRIXINTERNALIDENTITY;
    }
    else
    {
        flags &= ~rwMATRIXINTERNALIDENTITY;
    }

    rwMatrixSetFlags(matrix, flags);

    return matrix;
}

static RwMatrix *MatrixInvertGeneric(RwMatrix *dst, const RwMatrix *src)
{
    rwMat03Inv(dst->right.x, dst->right.y, dst->right.z,
               dst->up.x, dst->up.y, dst->up.z,
               dst->at.x, dst->at.y, dst->at.z,
               src->right.x, src->right.y, src->right.z,
               src->up.x, src->up.y, src->up.z,
               src->at.x, src->at.y, src->at.z);

    dst->pos.x = -(((src->pos.x) * (dst->right.x)) + ((src->pos.y) * (dst->up.x)) + ((src->pos.z) * (dst->at.x)));
    dst->pos.y = -(((src->pos.x) * (dst->right.y)) + ((src->pos.y) * dst->up.y) + ((src->pos.z) * (dst->at.y)));
    dst->pos.z = -(((src->pos.x) * dst->right.z) + ((src->pos.y) * (dst->up.z)) + src->pos.z * dst->at.z);

    rwMatrixSetFlags(dst, 0);

    return dst;
}

static const RwMatrix *MatrixQueryRotateDegenerateUnitAxis(const RwMatrix *matrix, RwV3d *unitAxis)
{
    RwV3d vTwoSinThetaAxis;
    RwReal recip;

    if (matrix->right.x > matrix->up.y)
    {
        if (matrix->right.x > matrix->at.z)
        {
            vTwoSinThetaAxis.x = matrix->right.x + ((RwReal)1);
            vTwoSinThetaAxis.x = vTwoSinThetaAxis.x * ((RwReal)2);
            vTwoSinThetaAxis.y = matrix->right.y + matrix->up.x;
            vTwoSinThetaAxis.z = matrix->right.z + matrix->at.x;
        }
        else
        {
            vTwoSinThetaAxis.z = matrix->at.z + ((RwReal)1);
            vTwoSinThetaAxis.z = vTwoSinThetaAxis.z * ((RwReal)2);
            vTwoSinThetaAxis.x = matrix->at.x + matrix->right.z;
            vTwoSinThetaAxis.y = matrix->at.y + matrix->up.z;
        }
    }
    else
    {
        if (matrix->up.y > matrix->at.z)
        {
            vTwoSinThetaAxis.y = matrix->up.y + ((RwReal)1);
            vTwoSinThetaAxis.y = vTwoSinThetaAxis.y * ((RwReal)2);
            vTwoSinThetaAxis.z = matrix->up.z + matrix->at.y;
            vTwoSinThetaAxis.x = matrix->up.x + matrix->right.y;
        }
        else
        {
            vTwoSinThetaAxis.z = matrix->at.z + ((RwReal)1);
            vTwoSinThetaAxis.z = vTwoSinThetaAxis.z * ((RwReal)2);
            vTwoSinThetaAxis.x = matrix->at.x + matrix->right.z;
            vTwoSinThetaAxis.y = matrix->at.y + matrix->up.z;
        }
    }

    {
        RwReal length2 = RwV3dDotProduct(&vTwoSinThetaAxis, &vTwoSinThetaAxis);
        recip = _rwInvSqrt(length2);
    }

    RwV3dScale(unitAxis, &vTwoSinThetaAxis, recip);

    return matrix;
}

static const RwMatrix *MatrixQueryRotate(const RwMatrix *matrix, RwV3d *unitAxis, RwReal *angle, RwV3d *center)
{
    RwReal nTwoCosTheta, nTwoSinTheta;
    RwV3d vTwoSinThetaAxis;
    RwReal nRadians;
    RwMatrix mISubMat;
    RwMatrix mISubMatInverse;

    rwMatrixInitialize(&mISubMat, rwMATRIXTYPENORMAL);
    rwMatrixInitialize(&mISubMatInverse, rwMATRIXTYPENORMAL);

    nTwoCosTheta = matrix->right.x + matrix->up.y + matrix->at.z - ((RwReal)1);
    vTwoSinThetaAxis.x = matrix->up.z - matrix->at.y;
    vTwoSinThetaAxis.y = matrix->at.x - matrix->right.z;
    vTwoSinThetaAxis.z = matrix->right.y - matrix->up.x;
    nTwoSinTheta = RwV3dLength(&vTwoSinThetaAxis);

    if (nTwoSinTheta > ((RwReal)0))
    {
        const RwReal recipLength = ((RwReal)1) / nTwoSinTheta;

        unitAxis->x = recipLength * vTwoSinThetaAxis.x;
        unitAxis->y = recipLength * vTwoSinThetaAxis.y;
        unitAxis->z = recipLength * vTwoSinThetaAxis.z;
    }
    else
    {
        unitAxis->x = ((RwReal)0);
        unitAxis->y = ((RwReal)0);
        unitAxis->z = ((RwReal)0);
    }

    nRadians = (RwReal)atan2(nTwoSinTheta, nTwoCosTheta);
    *angle = nRadians / (rwPI / ((RwReal)180));

    /* PC tests the sine first, where Android tests the cosine first */
    if ((nTwoSinTheta <= 0.01f) && (nTwoCosTheta <= ((RwReal)0)))
    {
        MatrixQueryRotateDegenerateUnitAxis(matrix, unitAxis);
    }

    RwMatrixSetIdentityMacro(&mISubMat);
    RwV3dSub(&mISubMat.right, &mISubMat.right, &matrix->right);
    RwV3dSub(&mISubMat.up, &mISubMat.up, &matrix->up);
    RwV3dSub(&mISubMat.at, &mISubMat.at, &matrix->at);
    /* PC reads mISubMatInverse's flags back and clears rwMATRIXINTERNALIDENTITY from them (and eax, 0xfffdffff), then
     * stores that in both, where Android sets both to rwMATRIXTYPENORMAL */
    rwMatrixSetFlags(&mISubMat, rwMatrixGetFlags(&mISubMatInverse) & ~rwMATRIXINTERNALIDENTITY);
    rwMatrixSetFlags(&mISubMatInverse, rwMatrixGetFlags(&mISubMat));

    MatrixInvertGeneric(&mISubMatInverse, &mISubMat);

    *center = mISubMatInverse.pos;
    RwV3dIncrementScaledMacro(center, &mISubMatInverse.right, matrix->pos.x);
    RwV3dIncrementScaledMacro(center, &mISubMatInverse.up, matrix->pos.y);
    RwV3dIncrementScaledMacro(center, &mISubMatInverse.at, matrix->pos.z);

    return matrix;
}

MATH_ABI const RwMatrix *RwMatrixQueryRotate(const RwMatrix *matrix, RwV3d *unitAxis, RwReal *angle, RwV3d *center)
{
    MatrixQueryRotate(matrix, unitAxis, angle, center);

    return matrix;
}
