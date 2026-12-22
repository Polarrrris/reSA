// Device callbacks against a recording queue. The expected matrices come from the emulator
// calls that baintogl.cpp used to make.
#include "device_abi.h"
#include "skin_backend.h"
#include "matfx_backend.h"
#include "mesh_pipe.h"
#include "render_state.h"
#include "raster_state.h"
#include "vulkan/queue.h"
#include "vulkan/texture.h"
#include "RWMBR/SDK/gl2toes2/emuinternal.h"
#include "RWMBR/SDK/rq/RQMatrix.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

extern "C" RwBool PortBindLibrwDevice();
extern "C" void PortLibrwTextureAniso(RwRaster *, int);
void emu_glOrtho(GLdouble, GLdouble, GLdouble, GLdouble, GLdouble, GLdouble);

static LibrwDevice device;
static RwBool bindDisplay = TRUE, bindSkin = TRUE, bindMatFX = TRUE;
static std::string trace;
static RwBool depthWrite;
static unsigned stencil, clearFlags;
static float clearColor[4];
static int area[4];

RwBool PortBindDisplay(const LibrwDevice *plan) { device = *plan; return bindDisplay; }
extern "C" {
RwBool LibrwBindSkinBackend(LibrwSkinConfigureNode f) { assert(f == PortConfigureSkinNode); return bindSkin; }
RwBool LibrwBindMatFXBackend(LibrwMatFXConfigure f) { assert(f == LibrwMatFXConfigureNode); return bindMatFX; }
RwBool PortConfigureSkinNode(RxPipelineNode *) { return TRUE; }
RwBool LibrwMatFXConfigureNode(RxPipelineNode *, RwBool) { return TRUE; }
}
static RxNodeDefinition nodes[2];
RxNodeDefinition *PortAtomicNode() { return &nodes[0]; }
RxNodeDefinition *PortSectorNode() { return &nodes[1]; }
RwBool PortSetRenderState(RwRenderState, void *) { assert(false); return FALSE; }
RwBool PortGetRenderState(RwRenderState state, void *value)
{
    assert(state == rwRENDERSTATEZWRITEENABLE);
    *static_cast<RwBool *>(value) = depthWrite;
    return TRUE;
}
RwUInt32 RwOpenGLGetStencilClear() { return stencil; }

void PortSend(RwvkOp op, const void *record, uint32_t)
{
    assert(op == RWVK_STATE);
    const RwvkStateChange &c = *static_cast<const RwvkStateChange *>(record);
    if (c.key == RWVK_WINDING) trace += c.a ? "cw " : "ccw ";
    else if (c.key == RWVK_DEPTH_WRITE) trace += c.a ? "z1 " : "z0 ";
    else assert(false);
}
void PortReadPixels(int32_t x, int32_t y, int32_t w, int32_t h, void *pixels)
{
    assert(!x && y == 7 && w == 3 && h == 1 && pixels);
    trace += "read ";
}
// The producer's view, kept as the emulator's three matrices.
static float sent[3][16];
void PortSetView(const float projection[16], const float view[16])
{
    memcpy(sent[0], projection, sizeof(sent[0]));
    memcpy(sent[1], view, sizeof(sent[1]));
    memcpy(sent[2], RQMatrix::Identity.arr, sizeof(sent[2])); // It resets the world's.
}
bool LibrwQueueState(RQCommand command, unsigned a, unsigned, unsigned)
{
    if (command == rqSetWindingOrder) trace += a == WO_CW ? "cw " : "ccw ";
    else if (command == rqEnableDepthWrite) trace += a ? "z1 " : "z0 ";
    else assert(false);
    return true;
}

// Sizes only have to tell levels and formats apart here.
uint32_t PortTextureBytes(PortFormat f, uint32_t w, uint32_t h) { return w * h * (f == PORT_RGBA8 ? 4 : 1); }
static int live;
static uint32_t levels; // Of the last texture made.
PortTexture *PortCreateTexture(PortFormat f, uint32_t w, uint32_t h, bool mips)
{
    PortTexture *t = new PortTexture();
    t->format = f; t->width = w; t->height = h; t->mips = mips;
    ++live;
    levels = 0;
    return t;
}
void PortDeleteTexture(PortTexture *t) { --live; delete t; }
void PortUploadMip(PortTexture *, uint32_t level, const void *pixels) { assert(pixels); levels |= 1u << level; }
void PortSetWrap(PortTexture *t, bool u, bool v) { t->repeatU = u; t->repeatV = v; }
void PortSetFilter(PortTexture *t, PortFilter filter) { t->filter = filter; }
void PortSetAniso(PortTexture *t, PortAniso aniso) { t->aniso = aniso; }

PortTarget *PortCreateTarget(uint32_t w, uint32_t h) { assert(w == 8 && h == 8); return new PortTarget(); }
void PortDeleteTarget(PortTarget *t) { delete t; }
PortTarget *PortSelectedTarget() { return NULL; }
void PortSelectTarget(PortTarget *t, bool force) { assert(!t && !force); trace += "select "; }
void PortSetViewport(int32_t x, int32_t y, uint32_t w, uint32_t h)
{
    assert(!x && !y && ((w == 64 && h == 32) || (w == 640 && h == 448)));
    trace += "view ";
}
void PortClear(uint32_t flags, const float *color, float depth, int32_t value, const PortRect *clip)
{
    assert(depth == 1.0f && value == int(stencil));
    clearFlags = flags;
    memcpy(clearColor, color, sizeof(clearColor));
    if (clip) memcpy(area, clip, sizeof(area));
    trace += clip ? "rect " : "clear ";
}
static LibrwRasterState rasterState;
extern "C" LibrwRasterState *LibrwRasterData(const RwRaster *raster) { assert(raster); return &rasterState; }

struct Matrices {
    float m[3][16];
    Matrices()
    {
        RQMatrix *current[] = {GetCurrentProjectionMatrix(), GetCurrentViewMatrix(), GetCurrentObjectMatrix()};
        for (int i = 0; i < 3; ++i) {
            assert(current[i]->dirty);
            memcpy(m[i], current[i]->arr, sizeof(m[i]));
        }
    }
    void check(const float other[3][16]) const
    {
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 16; ++j) assert(fabsf(m[i][j] - other[i][j]) < 1e-5f);
    }
};
static void spoil()
{
    RQMatrix *current[] = {GetCurrentProjectionMatrix(), GetCurrentViewMatrix(), GetCurrentObjectMatrix()};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 16; ++j) current[i]->arr[j] = float(i * 16 + j + 1);
        current[i]->dirty = false;
    }
}

static void views()
{
    LibrwView view;
    for (int i = 0; i < 16; ++i) {
        view.projection[i] = 0.37f * i - 2.1f;
        view.view[i] = 1.3f - 0.21f * i;
    }
    view.eye[0] = 2495.3f; view.eye[1] = -1687.1f; view.eye[2] = 13.5f;
    view.shiftX = 1.0f / 1280; view.shiftY = -1.0f / 800;
    for (int inverted = 0; inverted < 2; ++inverted) {
        view.inverted = inverted;
        spoil();
        emu_glMatrixMode(GL_PROJECTION);
        emu_glLoadIdentity();
        if (inverted) emu_glScalef(1.0f, -1.0f, 1.0f);
        emu_glTranslatef(view.shiftX, view.shiftY, 0.0f);
        emu_glMultMatrixf(view.projection);
        emu_glMatrixMode(EMU_MATRIXMODE_VIEW);
        emu_glLoadIdentity();
        emu_glMultMatrixf(view.view);
        emu_glMatrixMode(GL_MODELVIEW);
        emu_glLoadIdentity();
        const Matrices expected;
        spoil();
        trace.clear();
        device.camera.view(&view);
        expected.check(sent);
        assert(trace == (inverted ? "cw " : ""));
    }
    trace.clear();
    device.camera.resetWinding();
    assert(trace == "ccw ");

    spoil();
    emu_glMatrixMode(GL_PROJECTION);
    emu_glLoadIdentity();
    emu_glOrtho(0.0, 640, 0.0, 448, -1.0, 1.0);
    emu_glMatrixMode(EMU_MATRIXMODE_VIEW);
    emu_glLoadIdentity();
    emu_glMatrixMode(GL_MODELVIEW);
    emu_glLoadIdentity();
    const Matrices expected;
    spoil();
    trace.clear();
    device.raster.restoreViewport(640, 448);
    expected.check(sent);
    assert(trace == "view ");
}

static void clears()
{
    const RwRGBA color = {255, 51, 0, 102};
    const RwRect clip = {5, 6, 7, 8};
    stencil = 3;
    for (int mask = 0; mask < 8; ++mask)
        for (int write = 0; write < 2; ++write)
            for (int part = 0; part < 2; ++part) {
                const int bits = ((mask & 1) ? rwCAMERACLEARIMAGE : 0) | ((mask & 2) ? rwCAMERACLEARZ : 0) |
                                 ((mask & 4) ? rwCAMERACLEARSTENCIL : 0);
                const bool guard = (mask & 2) && !write;
                std::string expected;
                if (mask) expected = std::string(guard ? "z1 " : "") + (part ? "rect " : "clear ") + (guard ? "z0 " : "");
                depthWrite = write;
                trace.clear();
                // Only a colour clear reads the colour.
                device.camera.clear((mask & 1) ? &color : NULL, bits, part ? &clip : NULL);
                assert(trace == expected);
                if (!mask) continue;
                assert(clearFlags == unsigned(((mask & 1) ? PORT_CLEAR_COLOR : 0) | ((mask & 2) ? PORT_CLEAR_DEPTH : 0) |
                                              ((mask & 6) ? PORT_CLEAR_STENCIL : 0)));
                if (mask & 1) assert(clearColor[0] == 1.0f && clearColor[1] == 51 * (1.0f / 255) && !clearColor[2]);
                if (part) assert(area[0] == 5 && area[1] == 6 && area[2] == 7 && area[3] == 8);
            }
}

static void textures()
{
    const RwRGBA pixels[64] = {};
    PortTexture *first = device.raster.upload(NULL, 8, 8, TRUE, 0, pixels);
    assert(first && live == 1 && first->repeatU && first->repeatV && first->mips);
    assert(device.raster.upload(first, 8, 8, TRUE, 1, pixels) == first && levels == 3);
    // A changed size hands back a second texture. The reader deletes the first.
    PortTexture *second = device.raster.upload(first, 4, 8, FALSE, 0, pixels);
    assert(second != first && live == 2);
    device.raster.deleteTexture(first);
    device.raster.deleteTexture(second);
    // A target's color is never uploaded to.
    PortTexture *borrowed = NULL;
    PortTarget *target = device.raster.createTarget(8, 8, &borrowed);
    assert(target && borrowed == &target->color);
    borrowed->format = PORT_TARGET_COLOR;
    borrowed->width = borrowed->height = 8;
    PortTexture *own = device.raster.upload(borrowed, 8, 8, FALSE, 0, pixels);
    assert(own != borrowed && live == 1);
    device.raster.deleteTexture(own);
    device.raster.deleteTarget(target);
    assert(!live);

    LibrwNativeMip mip = {LIBRW_DXT5, 8, 8, 0, 2, 64, pixels};
    PortTexture *native = device.raster.uploadNative(NULL, &mip);
    assert(native && native->format == PORT_DXT5 && native->mips && !native->filter);
    mip.level = 1; mip.width = mip.height = 4; mip.bytes = 16;
    assert(!device.raster.uploadNative(NULL, &mip));
    mip.format = LIBRW_DXT1;
    assert(!device.raster.uploadNative(native, &mip));
    mip.format = LIBRW_DXT5;
    mip.bytes = 15;
    assert(!device.raster.uploadNative(native, &mip));
    mip.width = 2; mip.bytes = 8; // Not this texture's level.
    assert(!device.raster.uploadNative(native, &mip) && levels == 1);
    mip.width = 4; mip.bytes = 16;
    assert(device.raster.uploadNative(native, &mip) == native);
    assert(levels == 3 && native->filter == PORT_LINEAR_LEVELS);
    mip.format = LibrwNativeFormat(LIBRW_DXT5 + 1);
    assert(!device.raster.uploadNative(native, &mip) && live == 1);

    RwRaster raster = {};
    rasterState.tex = native;
    const struct { int level; PortAniso mode; } aniso[] = {{1, PORT_ANISO_OFF}, {2, PORT_ANISO_2}, {3, PORT_ANISO_2}, {4, PORT_ANISO_4}};
    for (auto &a : aniso) {
        PortLibrwTextureAniso(&raster, a.level);
        assert(native->aniso == a.mode);
    }
    PortLibrwTextureAniso(NULL, 4);
    rasterState.tex = NULL;
    PortLibrwTextureAniso(&raster, 4);
    device.raster.deleteTexture(native);
    assert(!live);
}

int main()
{
    assert(PortBindLibrwDevice());
    assert(device.driver.gammaCorrection == 1.0f && !device.driver.fpSystem && device.driver.zBufferFar == 1.0f &&
           device.driver.fpRenderStateSet == PortSetRenderState &&
           device.driver.fpRenderStateGet == PortGetRenderState && !device.driver.fpIm2DRenderPrimitive);
    assert(device.raster.zDepth == 16 && device.atomic == &nodes[0] && device.sector == &nodes[1]);
    RwBool *steps[] = {&bindDisplay, &bindSkin, &bindMatFX};
    for (RwBool *step : steps) {
        *step = FALSE;
        assert(!PortBindLibrwDevice());
        *step = TRUE;
    }
    views();
    clears();
    textures();
    trace.clear();
    device.camera.select(NULL, 64, 32);
    device.camera.select(NULL, 0, 0);
    assert(trace == "select view select ");
    RwUInt8 row[12];
    trace.clear();
    assert(device.raster.readRow(7, 3, row) && trace == "read ");
    puts("device views, clears, uploads and rejection passed");
}
