// Rendering commands only. The reader chooses the copy path and owns texture replacement.
#include "display_abi.h"
#include "RWMBR/SDK/driver/mbr/baintogl.h"
#include "RWMBR/SDK/gl2toes2/emuinternal.h"
#include "RWMBR/SDK/rq/RQMatrix.h"
#include "RWMBR/SDK/rq/RQRenderTarget.h"
#include "RWMBR/SDK/rq/RenderQueue.h"
#include "glue/renderer_glue.h"
#include <cstdlib>

#define GL_QUADS 0x0007
#define GL_DEPTH_TEST 0x0B71
#define GL_TEXTURE_2D 0x0DE1

void emu_glColor4f(GLfloat, GLfloat, GLfloat, GLfloat);
void emu_glTexCoord2f(GLfloat, GLfloat);
void emu_glVertex2f(GLfloat, GLfloat);
void PortInitIm2D(RwDevice *);
void _rwOpenGLSetInitialRenderState();
void _rwOpenGLRenderStateClose();
void PortRestoreRasterState(bool blend);

static RwBool Window(RwInt32 op, void *out, void *in, RwInt32 value)
{
    RwBool result = FALSE;
    return PortDeviceSystem(op, out, in, value, &result) && result;
}

static RwBool Open() { return PortRendererOpen(); }

static void Clear(const RwRect *clip, const RwRGBA *color)
{
    // The emulator's glGetFloatv has no GL_COLOR_CLEAR_VALUE query. Send the
    // color with this command instead of overwriting its saved clear color.
    float rgba[4] = {};
    if (color) {
        const float scale = 1.0f / 255.0f;
        rgba[0] = color->red * scale;
        rgba[1] = color->green * scale;
        rgba[2] = color->blue * scale;
        rgba[3] = color->alpha * scale;
    }
    if (!color) RQ_QueueState(rqEnableDepthWrite, 1u);
    RQRenderTarget::ClearRect(color ? CC_Color : CC_Depth, rgba, 1.0f, 0,
                              clip->x, clip->y, clip->w, clip->h);
    if (!color) PortRestoreRasterState(false);
}

static RQTexture *Copy(RQRenderTarget *target, RQTexture *texture, RwInt32 w, RwInt32 h, const RwInt32 rect[8])
{
    if (!PortRendererCanBlit()) return NULL;
    if (target) {
        texture = target->GetTexture();
        if (!texture) return NULL;
    } else if (!texture || texture->GetFormat() != TF_RGBA_8888 || texture->GetWidth() != (unsigned)w ||
               texture->GetHeight() != (unsigned)h) {
        if ((unsigned)w > UINT32_MAX / 4 / (unsigned)h) return NULL;
        void *pixels = calloc((size_t)w * h, 4);
        if (!pixels) return NULL;
        texture = RQTexture::Create(TF_RGBA_8888, w, h, false);
        if (texture) {
            texture->SetWrap(WM_Repeat, WM_Repeat);
            texture->UploadMip(0, pixels);
        }
        free(pixels);
        if (!texture) return NULL;
    }
    RQTexture::CopyFromBackBuffer(texture, rect);
    return texture;
}

static void Quad(RQTexture *texture, const LibrwRasterQuad *q)
{
    // Do not change the active matrix mode, viewport or matrix stack depth.
    RQMatrix *matrices[] = {GetCurrentProjectionMatrix(), GetCurrentViewMatrix(), GetCurrentObjectMatrix()};
    RQMatrix saved[] = {*matrices[0], *matrices[1], *matrices[2]};
    for (RQMatrix *m : matrices) {
        *m = RQMatrix::Identity;
        m->dirty = true;
    }
    unsigned shader = curShaderStateFlags;
    unsigned colors = curEmulatorStateFlags & EMUFLAG_VERTEXCOLORS;
    bool depth = emu_glIsEnabled(GL_DEPTH_TEST);
    RQTexture *old = RQTexture::GetSelected(0);
    emu_glEnable(GL_TEXTURE_2D);
    texture->Select(0);
    RQ_QueueState(rqEnableDepthWrite, 0u);
    emu_glDisable(GL_DEPTH_TEST);
    RQ_QueueState(rqEnableBlend, q->opaque ? 0u : 1u);
    if (!q->opaque) RQ_QueueState(rqBlendFunc, unsigned(RBF_SrcAlpha), unsigned(RBF_InvSrcAlpha));
    emu_glBegin(GL_QUADS);
    emu_glColor4f(1, 1, 1, 1);
    emu_glTexCoord2f(q->u, q->v);
    emu_glVertex2f(q->x, q->y);
    emu_glTexCoord2f(q->u, q->v + q->dv);
    emu_glVertex2f(q->x, q->y + q->height);
    emu_glTexCoord2f(q->u + q->du, q->v + q->dv);
    emu_glVertex2f(q->x + q->width, q->y + q->height);
    emu_glTexCoord2f(q->u + q->du, q->v);
    emu_glVertex2f(q->x + q->width, q->y);
    emu_glEnd();
    if (old && old != texture) old->Select(0);
    if (depth) emu_glEnable(GL_DEPTH_TEST);
    PortRestoreRasterState(true);
    curShaderStateFlags = shader;
    curEmulatorStateFlags = (curEmulatorStateFlags & ~EMUFLAG_VERTEXCOLORS) | colors;
    for (int i = 0; i < 3; ++i) {
        *matrices[i] = saved[i];
        matrices[i]->dirty = true;
    }
}

RwBool PortBindDisplay(const LibrwDevice *device)
{
    const LibrwDisplay display = {Window, PortInitIm2D, Open, PortRendererClose, _rwOpenGLSetInitialRenderState,
                                  _rwOpenGLRenderStateClose, PortShowRaster, Clear, Copy, Quad};
    return LibrwBindDisplay(device, &display);
}
