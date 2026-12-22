#include "display_internal.h"
#include <limits.h>
#include <stdint.h>

static RwIm2DVertex *scratch;
static size_t capacity;

static RwBool indexValid(RwInt32 i, RwInt32 count)
{
    return i >= 0 && i < count && i <= UINT16_MAX;
}

static RwBool line(RwIm2DVertex *v, RwInt32 n, RwInt32 a, RwInt32 b)
{
    if (!v || !indexValid(a, n) || !indexValid(b, n)) return FALSE;
    RwImVertexIndex indices[] = {(RwImVertexIndex)a, (RwImVertexIndex)b};
    return RwIm2DRenderIndexedPrimitive(rwPRIMTYPELINELIST, v, n, indices, 2);
}

static RwBool triangle(RwIm2DVertex *v, RwInt32 n, RwInt32 a, RwInt32 b, RwInt32 c)
{
    if (!v || !indexValid(a, n) || !indexValid(b, n) || !indexValid(c, n)) return FALSE;
    RwImVertexIndex indices[] = {(RwImVertexIndex)a, (RwImVertexIndex)b, (RwImVertexIndex)c};
    return RwIm2DRenderIndexedPrimitive(rwPRIMTYPETRILIST, v, n, indices, 3);
}

RwBool LibrwInstallIm2D(RwDevice *device)
{
    if (!device->fpIm2DRenderPrimitive || !device->fpIm2DRenderIndexedPrimitive) return FALSE;
    device->fpIm2DRenderLine = line;
    device->fpIm2DRenderTriangle = triangle;
    return TRUE;
}

void LibrwReleaseIm2D(void)
{
    if (scratch) RwFree(scratch);
    scratch = NULL;
    capacity = 0;
}

RwIm2DVertex *LibrwPackIm2D(RwPrimitiveType type, const RwIm2DVertex *vertices, RwInt32 count)
{
    if (!RwEngineInstance || RWSRCGLOBAL(engineStatus) != rwENGINESTATUSSTARTED || !vertices || count <= 0 ||
        type < rwPRIMTYPELINELIST || type > rwPRIMTYPETRIFAN || (size_t)count > INT_MAX / sizeof(*vertices)) return NULL;
    if ((size_t)count > capacity) {
        /* RWMBR published capacity before realloc and lost its buffer on failure. */
        size_t size = (size_t)count + 256;
        RwIm2DVertex *next = RwMalloc(size * sizeof(*vertices), rwMEMHINTDUR_GLOBAL | rwID_IMMEDIATEMODULE);
        if (!next) return NULL;
        LibrwReleaseIm2D();
        scratch = next;
        capacity = size;
    }
    for (int i = 0; i < count; ++i) {
        RwUInt32 c = vertices[i].emissiveColor;
        scratch[i] = vertices[i];
        /* D3D9 pretransformed vertices use BGRA and survive near/far clipping. */
        scratch[i].emissiveColor = (c & 0xff00ff00u) | ((c & 255) << 16) | ((c >> 16) & 255);
        if (scratch[i].z < 0.0f) scratch[i].z = 0.0f;
        else if (scratch[i].z > 1.0f) scratch[i].z = 1.0f;
    }
    return scratch;
}
