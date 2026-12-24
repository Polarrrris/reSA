// Device callbacks against a recording queue. The expected matrices come from the emulator
// calls that baintogl.cpp used to make.
#include "device_abi.h"
#include "mesh_pipe.h"
#include "render_state.h"
#include "raster_state.h"
#include "vkrenderer.h"
#include "RWMBR/SDK/gl2toes2/emuinternal.h"
#include "RWMBR/SDK/rq/RQMatrix.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

void PortBindLibrwDevice(rwFnFopen);
extern "C" void PortLibrwTextureAniso(RwRaster *, int);
void emu_glOrtho(GLdouble, GLdouble, GLdouble, GLdouble, GLdouble, GLdouble);

static LibrwDevice device;
static rwFnFopen opener;
static std::string trace;
static RwBool depthWrite;
static unsigned stencil, clearFlags;
static float clearColor[4];
static int area[4];

void PortBindDisplay(LibrwDevice &d) { d.display.show = reinterpret_cast<RwStandardFunc>(1); }
extern "C" void LibrwBindDevice(const LibrwDevice *d, rwFnFopen open) { device = *d; opener = open; }
static RxPipeline pipes[3];
RxPipeline *PortDefaultPipe() { return &pipes[0]; }
RxPipeline *PortSkinPipe() { return &pipes[1]; }
RxPipeline *PortMatFXPipe() { return &pipes[2]; }
// Im3D's draw.
static const void *world;
static RwBool alpha;
static RwvkMeshLayout layout3D;
void PortSetWorld(const RwMatrix *m) { world = m; trace += m ? "world " : "no world "; }
void PortSetInput(RwvkMeshLayout &layout, RwvkMeshInput input, VkFormat format, size_t offset)
{
    layout.mask |= 1u << input;
    layout.inputs[input].format = uint16_t(format);
    layout.inputs[input].offset = uint16_t(offset);
}
void PortDrawVertices(uint32_t type, const void *v, uint32_t count, const uint16_t *, uint32_t indices, const RwvkMeshLayout &layout)
{
    assert(type == rwPRIMTYPETRILIST && v && count == 5 && indices == 6);
    layout3D = layout;
    trace += "draw ";
}
RwBool PortSetRenderState(RwRenderState state, void *value)
{
    assert(state == rwRENDERSTATEVERTEXALPHAENABLE);
    alpha = value != NULL;
    return TRUE;
}
RwBool PortGetRenderState(RwRenderState state, void *value)
{
    assert(state == rwRENDERSTATEZWRITEENABLE);
    *static_cast<RwBool *>(value) = depthWrite;
    return TRUE;
}
RwUInt32 RwOpenGLGetStencilClear() { return stencil; }

void rwvkSend(RwvkOp op, const void *record, uint32_t)
{
    assert(op == RWVK_STATE);
    const RwvkStateChange &c = *static_cast<const RwvkStateChange *>(record);
    if (c.key == RWVK_WINDING) trace += c.a ? "cw " : "ccw ";
    else if (c.key == RWVK_DEPTH_WRITE) trace += c.a ? "z1 " : "z0 ";
    else assert(false);
}
void rwvkReadTarget(int32_t x, int32_t y, int32_t w, int32_t h, void *pixels)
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

// Sizes only have to tell levels and formats apart here.
uint32_t rwvkTextureBytes(RwvkTextureFormat f, uint32_t w, uint32_t h) { return w * h * (f == RWVK_RGBA8 ? 4 : 1); }
static int live;
static uint32_t levels; // Of the last texture made.
RwvkTexture *rwvkCreateTexture(RwvkTextureFormat f, uint32_t w, uint32_t h, bool mips)
{
    RwvkTexture *t = new RwvkTexture();
    t->format = f; t->width = w; t->height = h; t->mips = mips;
    ++live;
    levels = 0;
    return t;
}
void rwvkDeleteTexture(RwvkTexture *t) { --live; delete t; }
void rwvkUploadMip(RwvkTexture *, uint32_t level, const void *pixels) { assert(pixels); levels |= 1u << level; }
void rwvkSetWrap(RwvkTexture *t, bool u, bool v) { t->repeatU = u; t->repeatV = v; }
void rwvkSetFilter(RwvkTexture *t, RwvkTextureFilter filter) { t->filter = filter; }
void rwvkSetAniso(RwvkTexture *t, RwvkTextureAniso aniso) { t->aniso = aniso; }

RwvkTarget *rwvkCreateTarget(uint32_t w, uint32_t h) { assert(w == 8 && h == 8); return new RwvkTarget(); }
void rwvkDeleteTarget(RwvkTarget *t) { delete t; }
RwvkTarget *rwvkSelectedTarget() { return NULL; }
void rwvkSelectTarget(RwvkTarget *t, bool force) { assert(!t && !force); trace += "select "; }
void rwvkSetViewport(int32_t x, int32_t y, uint32_t w, uint32_t h)
{
    assert(!x && !y && ((w == 64 && h == 32) || (w == 640 && h == 448)));
    trace += "view ";
}
void rwvkClear(uint32_t flags, const float *color, float depth, int32_t value, const RwvkClearRect *clip)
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
                assert(clearFlags == unsigned(((mask & 1) ? RWVK_CLEAR_COLOR : 0) | ((mask & 2) ? RWVK_CLEAR_DEPTH : 0) |
                                              ((mask & 6) ? RWVK_CLEAR_STENCIL : 0)));
                if (mask & 1) assert(clearColor[0] == 1.0f && clearColor[1] == 51 * (1.0f / 255) && !clearColor[2]);
                if (part) assert(area[0] == 5 && area[1] == 6 && area[2] == 7 && area[3] == 8);
            }
}

static void textures()
{
    const RwRGBA pixels[64] = {};
    RwvkTexture *first = device.raster.upload(NULL, 8, 8, TRUE, 0, pixels);
    assert(first && live == 1 && first->repeatU && first->repeatV && first->mips);
    assert(device.raster.upload(first, 8, 8, TRUE, 1, pixels) == first && levels == 3);
    // A changed size hands back a second texture. The reader deletes the first.
    RwvkTexture *second = device.raster.upload(first, 4, 8, FALSE, 0, pixels);
    assert(second != first && live == 2);
    device.raster.deleteTexture(first);
    device.raster.deleteTexture(second);
    // A target's color is never uploaded to.
    RwvkTexture *borrowed = NULL;
    RwvkTarget *target = device.raster.createTarget(8, 8, &borrowed);
    assert(target && borrowed == &target->color);
    borrowed->format = RWVK_TARGET_COLOR;
    borrowed->width = borrowed->height = 8;
    RwvkTexture *own = device.raster.upload(borrowed, 8, 8, FALSE, 0, pixels);
    assert(own != borrowed && live == 1);
    device.raster.deleteTexture(own);
    device.raster.deleteTarget(target);
    assert(!live);

    LibrwNativeMip mip = {LIBRW_DXT5, 8, 8, 0, 2, 64, pixels};
    RwvkTexture *native = device.raster.uploadNative(NULL, &mip);
    assert(native && native->format == RWVK_DXT5 && native->mips && !native->filter);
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
    assert(levels == 3 && native->filter == RWVK_LINEAR_LEVELS);
    mip.format = LibrwNativeFormat(LIBRW_DXT5 + 1);
    assert(!device.raster.uploadNative(native, &mip) && live == 1);

    RwRaster raster = {};
    rasterState.tex = native;
    const struct { int level; RwvkTextureAniso mode; } aniso[] = {{1, RWVK_ANISO_OFF}, {2, RWVK_ANISO_2}, {3, RWVK_ANISO_2}, {4, RWVK_ANISO_4}};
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
    const rwFnFopen open = [](const RwChar *, const RwChar *) -> void * { return NULL; };
    PortBindLibrwDevice(open);
    assert(opener == open && device.driver.gammaCorrection == 1.0f && device.driver.zBufferFar == 1.0f &&
           device.driver.fpRenderStateSet == PortSetRenderState && device.driver.fpRenderStateGet == PortGetRenderState);
    assert(device.raster.zDepth == 16 && device.atomic == pipes && device.skin == pipes + 1 && device.matFX == pipes + 2 &&
           device.display.show);
    RwIm3DVertex vertices[5];
    RwMatrix matrix;
    device.draw3D(rwPRIMTYPETRILIST, vertices, 5, NULL, 6, &matrix, rwIM3D_VERTEXUV);
    assert(trace == "world draw no world " && alpha && layout3D.stride == 36 && layout3D.mask == (1u << RWVK_IN_POSITION |
           1u << RWVK_IN_COLOR | 1u << RWVK_IN_TEXCOORD0) && layout3D.inputs[RWVK_IN_COLOR].format == VK_FORMAT_B8G8R8A8_UNORM);
    device.draw3D(rwPRIMTYPETRILIST, vertices, 5, NULL, 6, NULL, rwIM3D_ALLOPAQUE);
    assert(trace == "world draw no world draw " && !alpha && !(layout3D.mask & 1u << RWVK_IN_TEXCOORD0));
    trace.clear();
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
