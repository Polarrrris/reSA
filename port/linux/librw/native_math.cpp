#include <rw.h>
#include <cstddef>
#include <cstring>
#include <type_traits>

// Copy values at the DSO boundary. A PC matrix is not a C++ rw::Matrix object,
// even when its row offsets and flags match. In-place transforms are common.
static_assert(std::is_trivially_copyable<rw::Matrix>::value && sizeof(rw::Matrix) == 64 &&
              offsetof(rw::Matrix, right) == 0 && offsetof(rw::Matrix, flags) == 12 &&
              offsetof(rw::Matrix, up) == 16 && offsetof(rw::Matrix, at) == 32 &&
              offsetof(rw::Matrix, pos) == 48 && sizeof(rw::V3d) == 12 &&
              rw::Matrix::TYPEORTHONORMAL == 3 && rw::Matrix::IDENTITY == 0x20000, "Matrix ABI");

extern "C" void ReaderMatrixProduct(void *out, const void *left, const void *right, int identity)
{
    rw::Matrix a, b, result = {};
    std::memcpy(&a, left, sizeof(a));
    std::memcpy(&b, right, sizeof(b));
    if (identity) rw::Matrix::mult(&result, &a, &b);
    else {
        rw::Matrix::mult_(&result, &a, &b);
        result.flags = a.flags & b.flags;
    }
    std::memcpy(out, &result, sizeof(result));
}

extern "C" void ReaderMatrixInverse(void *out, const void *source, int identity)
{
    rw::Matrix m, result = {};
    std::memcpy(&m, source, sizeof(m));
    if (!identity) m.flags &= ~rw::Matrix::IDENTITY;
    rw::Matrix::invert(&result, &m);
    std::memcpy(out, &result, sizeof(result));
}

extern "C" void ReaderTransform(void *out, const void *in, int count, const void *matrix, int points)
{
    rw::Matrix m;
    std::memcpy(&m, matrix, sizeof(m));
    auto *dst = static_cast<unsigned char *>(out);
    auto *src = static_cast<const unsigned char *>(in);
    rw::V3d batch[32];
    while (count > 0) {
        int n = count > 32 ? 32 : count;
        std::memcpy(batch, src, n * sizeof(*batch));
        if (points) rw::V3d::transformPoints(batch, batch, n, &m);
        else rw::V3d::transformVectors(batch, batch, n, &m);
        std::memcpy(dst, batch, n * sizeof(*batch));
        src += n * sizeof(*batch);
        dst += n * sizeof(*batch);
        count -= n;
    }
}
