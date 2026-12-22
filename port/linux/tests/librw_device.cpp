// Device callbacks against a recording queue. The expected matrices come from the emulator
// calls that baintogl.cpp used to make.
#include "device_abi.h"
#include "skin_backend.h"
#include "matfx_backend.h"
#include "mesh_pipe.h"
#include "render_state.h"
#include "stream.h"
#include "RWMBR/SDK/gl2toes2/emuinternal.h"
#include "RWMBR/SDK/rq/RQMatrix.h"
#include "RWMBR/SDK/rq/RQRenderTarget.h"
#include "RWMBR/SDK/rq/RQTexture.h"
#include "RWMBR/SDK/rq/RenderQueue.h"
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
bool RQCaps[RQC_MAXCAP];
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

RenderQueue *renderQueue;
// The typed stream takes every state here; the queue's own path must stay unused.
void OS_MutexObtain(OSMutex) { assert(false); }
void OS_MutexRelease(OSMutex) { assert(false); }
void PortRenderQueueWake() { assert(false); }
bool RenderQueue::Process() { assert(false); return false; }
void RenderQueue::Flush() { trace += "| "; }
bool LibrwThreaded() { return true; }
void LibrwQueueCommand(RwvkOp op, const void *value, uint32_t bytes)
{
    const RwvkReadback &r = *static_cast<const RwvkReadback *>(value);
    assert(op == RWVK_READBACK && bytes == sizeof(r) && r.pixels && !r.x && r.y == 7 && r.width == 3 && r.height == 1);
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
unsigned RQTexture::GetTextureSize(unsigned w, unsigned h, RQTextureFormat f) { return w * h * (f == TF_RGBA_8888 ? 4 : 1); }
unsigned RQTexture::GetMipSize(unsigned level) const { return GetTextureSize(width >> level, height >> level, format); }
void RQTexture::SetAniso(RQAnisoMode mode) { anisoMode = mode; }
void RQTexture::SetWrap(RQWrapMode x, RQWrapMode y) { xWrap = x; yWrap = y; }
void RQTexture::SetMipMode(RQMipMode mode) { mipMode = mode; }
struct Texture : RQTexture {
    unsigned levels;
    Texture(RQTextureFormat f, unsigned w, unsigned h, bool mips) : RQTexture(f, w, h, mips), levels(0) {}
    void UploadMip(unsigned level, const void *pixels) { assert(pixels); levels |= 1u << level; }
    void Select(unsigned) {}
    bool wrapped() const { return xWrap == WM_Repeat && yWrap == WM_Repeat; }
    RQMipMode mips() const { return mipMode; }
    RQAnisoMode aniso() const { return anisoMode; }
};
static int live;
static bool failCreate;
RQTexture *RQTexture::Create(RQTextureFormat f, unsigned w, unsigned h, bool mips)
{
    if (failCreate) return NULL;
    ++live;
    return new Texture(f, w, h, mips);
}
void RQTexture::Delete(RQTexture *t) { --live; delete static_cast<Texture *>(t); }

RQRenderTarget *RQRenderTarget::selected;
RQRenderTarget *RQRenderTarget::Create(unsigned, unsigned, RQTargetColorType, RQTargetDepthType) { return NULL; }
void RQRenderTarget::Delete(RQRenderTarget *) {}
void RQRenderTarget::Select(RQRenderTarget *target, bool force) { assert(!force); selected = target; trace += "select "; }
void RQRenderTarget::Viewport(int x, int y, unsigned w, unsigned h) { assert(!x && !y && ((w == 64 && h == 32) || (w == 640 && h == 448))); trace += "view "; }
static void cleared(unsigned flags, const float *color, float depth, int value)
{
    assert(depth == 1.0f && value == int(stencil));
    clearFlags = flags;
    memcpy(clearColor, color, sizeof(clearColor));
}
void RQRenderTarget::Clear(unsigned flags, float *color, float depth, int value)
{
    cleared(flags, color, depth, value);
    trace += "clear ";
}
void RQRenderTarget::ClearRect(unsigned flags, float *color, float depth, int value, int x, int y, int w, int h)
{
    cleared(flags, color, depth, value);
    const int rect[] = {x, y, w, h};
    memcpy(area, rect, sizeof(area));
    trace += "rect ";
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
                assert(clearFlags == unsigned(((mask & 1) ? CC_Color : 0) | ((mask & 2) ? CC_Depth : 0) |
                                              ((mask & 6) ? CC_Stencil : 0)));
                if (mask & 1) assert(clearColor[0] == 1.0f && clearColor[1] == 51 * (1.0f / 255) && !clearColor[2]);
                if (part) assert(area[0] == 5 && area[1] == 6 && area[2] == 7 && area[3] == 8);
            }
}

static void textures()
{
    const RwRGBA pixels[64] = {};
    RQTexture *first = device.raster.upload(NULL, 8, 8, TRUE, 0, pixels);
    assert(first && live == 1 && static_cast<Texture *>(first)->wrapped());
    assert(device.raster.upload(first, 8, 8, TRUE, 1, pixels) == first && static_cast<Texture *>(first)->levels == 3);
    // A changed size hands back a second texture. The reader deletes the first.
    RQTexture *second = device.raster.upload(first, 4, 8, FALSE, 0, pixels);
    assert(second != first && live == 2);
    failCreate = true;
    assert(!device.raster.upload(second, 8, 8, FALSE, 0, pixels) && live == 2);
    failCreate = false;
    device.raster.deleteTexture(first);
    device.raster.deleteTexture(second);
    assert(!live);

    LibrwNativeMip mip = {LIBRW_DXT5, 8, 8, 0, 2, 64, pixels};
    RQTexture *native = device.raster.uploadNative(NULL, &mip);
    assert(native && native->GetFormat() == TF_DXT5 && native->HasMips());
    mip.level = 1; mip.width = mip.height = 4; mip.bytes = 16;
    assert(!device.raster.uploadNative(NULL, &mip));
    mip.format = LIBRW_DXT1;
    assert(!device.raster.uploadNative(native, &mip));
    mip.format = LIBRW_DXT5;
    mip.bytes = 15;
    assert(!device.raster.uploadNative(native, &mip) && static_cast<Texture *>(native)->levels == 1);
    mip.bytes = 16;
    assert(device.raster.uploadNative(native, &mip) == native);
    assert(static_cast<Texture *>(native)->levels == 3 && static_cast<Texture *>(native)->mips() == MM_LinearLinear);
    mip.format = LibrwNativeFormat(LIBRW_DXT5 + 1);
    assert(!device.raster.uploadNative(native, &mip) && live == 1);

    RwRaster raster = {};
    rasterState.tex = native;
    const struct { int level; RQAnisoMode mode; } aniso[] = {{1, AM_Disabled}, {2, AM_Normal}, {3, AM_Normal}, {4, AM_High}};
    PortLibrwTextureAniso(&raster, 1);
    assert(static_cast<Texture *>(native)->aniso() == AM_Normal); // No capability: unchanged.
    RQCaps[RQC_Aniso] = true;
    for (auto &a : aniso) {
        PortLibrwTextureAniso(&raster, a.level);
        assert(static_cast<Texture *>(native)->aniso() == a.mode);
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
    assert(device.raster.readRow(7, 3, row) && trace == "| read | ");
    RQTexture *borrowed = NULL;
    assert(!device.raster.createTarget(8, 8, &borrowed) && !borrowed);
    puts("device views, clears, uploads and rejection passed");
}
