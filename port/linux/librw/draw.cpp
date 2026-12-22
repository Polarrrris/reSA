#include "draw.h"
#include "RWMBR/SDK/driver/mbr/barstate.h"
#include "RWMBR/SDK/gl2toes2/emuinternal.h"
#include <cstring>

// Keep the existing renderer's state and queue ordering. Neither the device
// nor its deferred commands retain the reader's input buffers.
static int beginDraw(LibrwTopology topology, int alpha, const float *matrix)
{
    static const GLenum modes[] = {GL_LINES, GL_LINE_STRIP, GL_TRIANGLES, GL_TRIANGLE_STRIP, GL_TRIANGLE_FAN};
    if (static_cast<unsigned>(topology) >= sizeof(modes)/sizeof(modes[0])) return 0;
    _rwOpenGLSetRenderState(rwRENDERSTATEVERTEXALPHAENABLE, reinterpret_cast<void *>(alpha ? 1 : 0));
    emu_glMatrixMode(GL_MODELVIEW);
    if (matrix) {
        float copy[16];
        std::memcpy(copy, matrix, sizeof(copy));
        emu_glPushAndLoadMatrix(copy);
    }
    emu_glBegin(modes[topology]);
    return 1;
}
static void vertices(const LibrwDrawVertex *span, unsigned count, int textured)
{
    for (unsigned i = 0; i < count; ++i) {
        emu_glColor4ubv(span[i].rgba);
        if (textured) emu_glTexCoord2fv(span[i].uv);
        emu_glVertex3fv(span[i].xyz);
    }
}
static void endDraw(int popMatrix)
{
    emu_glEnd();
    if (popMatrix) emu_glPopMatrix();
}
extern "C" const LibrwDrawSink *PortImmediateSink(void)
{
    static const LibrwDrawSink sink = {beginDraw, vertices, endDraw};
    return &sink;
}
