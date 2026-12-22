// Renderer end of the reader's Im2D device. The reader installs line and triangle dispatch.
#include "display_abi.h"
#include "RWMBR/SDK/gl2toes2/emuinternal.h"
#ifdef GTASA_WITH_RWVK
#include "borrowed.h"
#include "../platform/platform.h"
#endif
#include <cstddef>

namespace {
static_assert(sizeof(RwIm2DVertex) == 28 && offsetof(RwIm2DVertex, emissiveColor) == 16 &&
              offsetof(RwIm2DVertex, u) == 20 && sizeof(RwImVertexIndex) == 2, "PC Im2D layout");
static_assert(rwPRIMTYPELINELIST == 1 && rwPRIMTYPEPOLYLINE == 2 && rwPRIMTYPETRILIST == 3 &&
              rwPRIMTYPETRISTRIP == 4 && rwPRIMTYPETRIFAN == 5, "Im2D topology order");

struct ScreenSpace {
    explicit ScreenSpace(const RwRaster *target)
    {
        emu_glMatrixMode(GL_PROJECTION);
        emu_glPushMatrix();
        emu_glLoadIdentity();
        // Map PC depth [0,1] just inside the clip planes (#4931).
        const double inside = 1.0 - 1.0 / 1048576.0;
        emu_glScaled(1, 1, 2 * inside);
        emu_glTranslated(0, 0, -0.5);
        if (target) {
            // Use the camera view, not its parent. Stay 1/128 pixel off the
            // half-pixel tie on flipped targets (#4744, #4735).
            const double bias = 0.5 - 1.0 / 128.0;
            const double y = target->cType == rwRASTERTYPECAMERATEXTURE ? 2.0 : -2.0;
            emu_glScaled(2.0 / target->width, y / target->height, 1);
            emu_glTranslated(bias - 0.5 * target->width, bias - 0.5 * target->height, 0);
        }
        emu_glMatrixMode(EMU_MATRIXMODE_VIEW);
        emu_glPushMatrix();
        emu_glLoadIdentity();
        emu_glMatrixMode(GL_MODELVIEW);
        emu_glPushMatrix();
        emu_glLoadIdentity();
    }
    ~ScreenSpace()
    {
        emu_glMatrixMode(GL_PROJECTION);
        emu_glPopMatrix();
        emu_glMatrixMode(EMU_MATRIXMODE_VIEW);
        emu_glPopMatrix();
        emu_glMatrixMode(GL_MODELVIEW);
        emu_glPopMatrix();
    }
};

RwBool Submit(RwPrimitiveType type, RwIm2DVertex *vertices, RwInt32 count, RwImVertexIndex *indices, RwInt32 n)
{
    if (!RwEngineInstance || !renderQueue || type < rwPRIMTYPELINELIST || type > rwPRIMTYPETRIFAN ||
        !vertices || count <= 0 || n < 0 || (n && !indices)) return FALSE;
    // Each snapshot must fit after a flush, including command and alignment overhead.
    const ptrdiff_t bytes = renderQueue->queueEnd - renderQueue->queueStart;
    if (bytes < 64 || size_t(count) > size_t(bytes - 64) / sizeof(*vertices) ||
        size_t(n) > size_t(bytes - 64) / sizeof(*indices)) return FALSE;
    for (int i = 0; i < n; ++i)
        if (indices[i] >= count) return FALSE;

    const RwCamera *camera = RwCameraGetCurrentCamera();
    const RwRaster *target = camera ? RwCameraGetRaster(camera) : NULL;
    if (camera && (!target || target->width <= 0 || target->height <= 0)) return FALSE;
#ifdef GTASA_WITH_RWVK
    // Backend selection can change across opens. The borrowed shader takes PC bytes directly.
    if (LibrwVulkanRequested() && !strcmp(PortRenderSelected(), "vulkan")) {
        ScreenSpace scope(target);
        emu_QueueIm2D(type, vertices, count, indices, n);
        return TRUE;
    }
#endif
    RwIm2DVertex *packed = LibrwPackIm2D(type, vertices, count);
    if (!packed) return FALSE;
    static const GLenum modes[] = {GL_LINES, GL_LINE_STRIP, GL_TRIANGLES, GL_TRIANGLE_STRIP, GL_TRIANGLE_FAN};
    ScreenSpace scope(target);
    emu_ArraysReset();
    if (n) emu_ArraysIndices(indices, GL_UNSIGNED_SHORT, n);
    emu_ArraysVertex(packed, count * sizeof(*packed), count, sizeof(*packed));
    emu_ArraysVertexAttrib(0, 3, GL_FLOAT, GL_FALSE, 0);
    emu_ArraysVertexAttrib(3, 4, GL_UNSIGNED_BYTE, GL_TRUE, offsetof(RwIm2DVertex, emissiveColor));
    emu_ArraysVertexAttrib(1, 2, GL_FLOAT, GL_FALSE, offsetof(RwIm2DVertex, u));
    emu_ArraysDrawCurrent(modes[type - rwPRIMTYPELINELIST]);
    return TRUE;
}

RwBool Primitive(RwPrimitiveType type, RwIm2DVertex *vertices, RwInt32 count)
{
    return Submit(type, vertices, count, NULL, 0);
}

RwBool Indexed(RwPrimitiveType type, RwIm2DVertex *vertices, RwInt32 count, RwImVertexIndex *indices, RwInt32 n)
{
    return n > 0 && Submit(type, vertices, count, indices, n);
}
} // namespace

void PortInitIm2D(RwDevice *device)
{
    device->fpIm2DRenderPrimitive = Primitive;
    device->fpIm2DRenderIndexedPrimitive = Indexed;
}
