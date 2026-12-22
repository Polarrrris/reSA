// Matrices, vectors and quaternions: librw's own.
#include "native.h"
#include <rtquat.h>
#include <cmath>
#include <cstddef>

static_assert(sizeof(RtQuat) == sizeof(rw::Quat) && offsetof(RtQuat, real) == offsetof(rw::Quat, w), "rw::Quat");
static rw::Quat *lib(RtQuat *q) { return reinterpret_cast<rw::Quat *>(q); }
static rw::CombineOp lib(RwOpCombineType op) { return static_cast<rw::CombineOp>(op); }
static_assert(int(rwCOMBINEREPLACE) == int(rw::COMBINEREPLACE) && int(rwCOMBINEPRECONCAT) == int(rw::COMBINEPRECONCAT) &&
              int(rwCOMBINEPOSTCONCAT) == int(rw::COMBINEPOSTCONCAT), "rw::CombineOp");

NATIVE RwMatrix *RwMatrixCreate(void) { return game(rw::Matrix::create()); }
NATIVE RwBool RwMatrixDestroy(RwMatrix *m)
{
    lib(m)->destroy();
    return TRUE;
}
NATIVE RwMatrix *RwMatrixUpdate(RwMatrix *m)
{
    lib(m)->update();
    return m;
}
NATIVE RwMatrix *RwMatrixOptimize(RwMatrix *m, const RwMatrixTolerance *tolerance)
{
    lib(m)->optimize(reinterpret_cast<rw::Matrix::Tolerance *>(const_cast<RwMatrixTolerance *>(tolerance)));
    return m;
}
// The game passes the same matrix in and out, which librw doesn't allow.
NATIVE RwMatrix *RwMatrixMultiply(RwMatrix *out, const RwMatrix *a, const RwMatrix *b)
{
    if (out != a && out != b) return game(rw::Matrix::mult(lib(out), lib(a), lib(b)));
    rw::Matrix result;
    rw::Matrix::mult(&result, lib(a), lib(b));
    *lib(out) = result;
    return out;
}
NATIVE RwMatrix *RwMatrixInvert(RwMatrix *out, const RwMatrix *m)
{
    const rw::Matrix source = *lib(m);
    return game(rw::Matrix::invert(lib(out), &source));
}
NATIVE RwMatrix *RwMatrixTransform(RwMatrix *m, const RwMatrix *t, RwOpCombineType op)
{
    return game(lib(m)->transform(lib(t), lib(op)));
}
NATIVE RwMatrix *RwMatrixTranslate(RwMatrix *m, const RwV3d *v, RwOpCombineType op)
{
    return game(lib(m)->translate(lib(v), lib(op)));
}
NATIVE RwMatrix *RwMatrixScale(RwMatrix *m, const RwV3d *v, RwOpCombineType op)
{
    return game(lib(m)->scale(lib(v), lib(op)));
}
NATIVE RwMatrix *RwMatrixRotate(RwMatrix *m, const RwV3d *axis, RwReal angle, RwOpCombineType op)
{
    return game(lib(m)->rotate(lib(axis), angle, lib(op)));
}
NATIVE RwMatrix *RwMatrixOrthoNormalize(RwMatrix *dst, const RwMatrix *src)
{
    // The axis whose neighbours are nearest to square is rebuilt from them.
    const rw::Matrix &m = *lib(src);
    rw::V3d axis[3] = {m.right, m.up, m.at};
    float error[3];
    int pick = 0;
    for (rw::V3d &v : axis) RwV3dNormalize(game(&v), game(&v));
    for (int i = 0; i < 3; ++i) {
        error[i] = fabsf(rw::dot(axis[(i + 1) % 3], axis[(i + 2) % 3]));
        if (error[i] < error[pick]) pick = i;
    }
    const int u = (pick + 1) % 3, v = (pick + 2) % 3;
    axis[pick] = rw::normalize(rw::cross(axis[u], axis[v]));
    axis[v] = rw::normalize(rw::cross(axis[pick], axis[u]));
    rw::Matrix &out = *lib(dst);
    out.pos = m.pos;
    out.right = axis[0];
    out.up = axis[1];
    out.at = axis[2];
    out.flags = rw::Matrix::TYPEORTHONORMAL;
    return dst;
}

NATIVE RwReal RwV3dLength(const RwV3d *v) { return rw::length(*lib(v)); }
NATIVE RwReal RwV3dNormalize(RwV3d *out, const RwV3d *in)
{
    const float length = rw::length(*lib(in));
    if (length <= 0.0f) native::error(E_RW_ZEROLENGTH);
    *lib(out) = rw::scale(*lib(in), length > 0.0f ? 1.0f / length : 0.0f);
    return length;
}
NATIVE RwReal RwV2dLength(const RwV2d *v) { return rw::length(*lib(v)); }
NATIVE RwV3d *RwV3dTransformPoint(RwV3d *out, const RwV3d *in, const RwMatrix *m)
{
    rw::V3d::transformPoints(lib(out), lib(in), 1, lib(m));
    return out;
}
NATIVE RwV3d *RwV3dTransformVector(RwV3d *out, const RwV3d *in, const RwMatrix *m)
{
    rw::V3d::transformVectors(lib(out), lib(in), 1, lib(m));
    return out;
}
NATIVE RwV3d *RwV3dTransformPoints(RwV3d *out, const RwV3d *in, RwInt32 count, const RwMatrix *m)
{
    rw::V3d::transformPoints(lib(out), lib(in), count, lib(m));
    return out;
}
NATIVE RwV3d *RwV3dTransformVectors(RwV3d *out, const RwV3d *in, RwInt32 count, const RwMatrix *m)
{
    rw::V3d::transformVectors(lib(out), lib(in), count, lib(m));
    return out;
}

NATIVE RwBool RtQuatConvertFromMatrix(RtQuat *const out, const RwMatrix *const m)
{
    *lib(out) = const_cast<rw::Matrix *>(lib(m))->getRotation();
    return TRUE;
}
NATIVE RtQuat *RtQuatRotate(RtQuat *q, const RwV3d *axis, RwReal angle, RwOpCombineType op)
{
    lib(q)->rotate(lib(axis), angle * (rwPI / 180.0f), lib(op));
    return q;
}
NATIVE RwV3d *RtQuatTransformVectors(RwV3d *out, const RwV3d *in, const RwInt32 count, const RtQuat *q)
{
    rw::Matrix m;
    rw::Matrix::makeRotation(&m, *lib(const_cast<RtQuat *>(q)));
    rw::V3d::transformVectors(lib(out), lib(in), count, &m);
    return out;
}

// The C modules' square roots.
NATIVE RwReal _rwSqrt(RwReal x) { return sqrtf(x); }
NATIVE RwReal _rwInvSqrt(RwReal x) { return x > 0.0f ? 1.0f / sqrtf(x) : 0.0f; }
extern "C" RwReal ReaderRoot(float x) { return sqrtf(x); }
extern "C" RwReal ReaderInverseRoot(float x) { return _rwInvSqrt(x); }
NATIVE RwReal _rwV3dNormalize(RwV3d *out, const RwV3d *in)
{
    const float inverse = _rwInvSqrt(rw::dot(*lib(in), *lib(in)));
    *lib(out) = rw::scale(*lib(in), inverse);
    return inverse;
}
