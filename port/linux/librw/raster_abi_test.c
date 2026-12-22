#include "raster_abi.h"
#include "txd_abi.h"
#include "display_abi.h"
#include "engine_abi.h"
#include "registry.h"
#include <assert.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* The raster-only fixture rejects all standards. The display fixture installs reader standards. */
static int targets, textures, plugins, uploadCount, restoreCount;
static int badTarget, badPlugin, denyMemory, badUpload, badRead;
static int targetToken, standaloneToken[2], colorToken;
static RwRaster *bound;
static RwRGBA lastPixel;
static RwInt32 lastLevel, lastWidth, lastHeight;

static PortTarget *createTarget(RwInt32 w, RwInt32 h, PortTexture **color)
{
    assert(w == 8 && h == 4);
    if (badTarget == 1) return NULL;
    ++targets;
    if (!badTarget) *color = (PortTexture *)&colorToken;
    return (PortTarget *)&targetToken;
}
static void deleteTarget(PortTarget *target)
{
    assert(target == (PortTarget *)&targetToken && targets == 1);
    --targets;
}
static void deleteTexture(PortTexture *texture)
{
    int slot = texture == (PortTexture *)&standaloneToken[0] ? 0 : 1;
    assert(texture == (PortTexture *)&standaloneToken[slot] && standaloneToken[slot] && textures > 0);
    standaloneToken[slot] = 0;
    --textures;
}
static PortTexture *upload(PortTexture *old, RwInt32 w, RwInt32 h, RwBool mips, RwUInt8 level, const RwRGBA *pixels)
{
    if (badUpload) return NULL;
    ++uploadCount;
    lastLevel = level;
    lastWidth = w;
    lastHeight = h;
    lastPixel = pixels[0];
    /* A borrowed render-target color is replaced, never freed here. */
    if (old && old != (PortTexture *)&colorToken) {
        int slot = old == (PortTexture *)&standaloneToken[0] ? 0 : 1;
        assert(old == (PortTexture *)&standaloneToken[slot] && standaloneToken[slot]);
        return old;
    }
    int slot = standaloneToken[0] ? 1 : 0;
    assert(!standaloneToken[slot]);
    standaloneToken[slot] = 1;
    ++textures;
    return (PortTexture *)&standaloneToken[slot];
}
static RwBool readRow(RwInt32 y, RwInt32 width, RwUInt8 *pixels)
{
    if (badRead) return FALSE;
    for (int i = 0; i < width; ++i) ((RwRGBA *)pixels)[i] = (RwRGBA){1, 2, 3, y};
    return TRUE;
}
static void restore(RwInt32 w, RwInt32 h) { assert(w == 4 && h == 2); ++restoreCount; }
static int failLevel = -1, nativeCalls, failCall;
static LibrwNativeFormat lastFormat;
static PortTexture *uploadNative(PortTexture *old, const LibrwNativeMip *mip)
{
    assert(mip->pixels && mip->bytes >= 4 && mip->level < mip->levels);
    assert((old != NULL) == (mip->level != 0));
    ++nativeCalls;
    lastFormat = mip->format;
    if ((int)mip->level == failLevel || nativeCalls == failCall) return NULL;
    RwRGBA pixel;
    memcpy(&pixel, mip->pixels, sizeof(pixel));
    return upload(old, mip->width, mip->height, mip->levels > 1, mip->level, &pixel);
}

static RwTexture *readRecord(RwUInt32 *words, unsigned size, RwBool plugins)
{
    /* Use an unaligned STRUCT and verify the borrowed bytes remain intact. */
    RwUInt8 buf[257];
    assert(size <= sizeof(buf) - 1);
    words[0] = rwID_STRUCT;
    words[1] = size - rwCHUNKHEADERSIZE;
    words[2] = 0x1803ffff;
    memcpy(buf + 1, words, size);
    RwStream stream = {.type = rwSTREAMMEMORY, .accessType = rwSTREAMREAD};
    stream.Type.memory.memBlock = buf + 1;
    stream.Type.memory.nSize = size;
    RwTexture *t = LibrwReadNativeTexture(&stream, size, plugins);
    assert(stream.Type.memory.position == size && !memcmp(buf + 1, words, size));
    if (!t) assert(!textures);
    return t;
}

void nativeTextureTests(void)
{
    RwUInt32 words[64] = {0}, *p = words + 3;
    assert(!textures);
    p[0] = rwID_PCD3D9;
    p[1] = 0x2302;
    memcpy(&p[2], "test", 5);
    memcpy(&p[10], "mask", 5);
    p[18] = rwRASTERFORMATMIPMAP | rwRASTERFORMAT8888;
    p[19] = 0x35545844;
    p[20] = 4 | (4u << 16);
    p[21] = 0x09040310;
    for (int i = 0; i < 3; ++i) {
        p[22 + i*5] = 16;
        p[23 + i*5] = i + 1;
    }
    nativeCalls = 0;
    for (unsigned n = 12; n < 160; ++n) assert(!readRecord(words, n, FALSE));
    assert(!readRecord(words, 161, FALSE) && !nativeCalls);
    for (failLevel = 0; failLevel < 3; ++failLevel) {
        nativeCalls = 0;
        assert(!readRecord(words, 160, FALSE) && nativeCalls == failLevel + 1);
    }
    failLevel = -1;
    assert(!readRecord(words, 160, TRUE)); /* Missing plugin extension after upload. */
    RwTexture *t = readRecord(words, 160, FALSE);
    assert(t && textures == 1 && !strcmp(t->name, "test") && !strcmp(t->mask, "mask"));
    assert(t->filterAddressing == p[1] && lastLevel == 2 && lastWidth == 1 && lastHeight == 1);
    assert(lastPixel.red == 3 && lastFormat == LIBRW_DXT5 && !t->raster->cpPixels);
    assert(RwTextureDestroy(t) && !textures);

    /* A 5x5 DXT5 level needs four complete blocks, not 25 bytes. */
    p[20] = 5 | (5u << 16);
    p[21] = 0x09040110;
    p[22] = 25;
    nativeCalls = 0;
    assert(!readRecord(words, 129, FALSE) && !nativeCalls);
    p[22] = 64;
    assert(!readRecord(words, 167, FALSE) && !nativeCalls);
    t = readRecord(words, 168, FALSE);
    assert(t && nativeCalls == 1 && lastWidth == 5 && lastHeight == 5 && lastFormat == LIBRW_DXT5);
    assert(RwTextureDestroy(t) && !textures);
    p[20] = 4 | (4u << 16);
    p[18] = rwRASTERFORMATMIPMAP | rwRASTERFORMAT565;
    p[19] = 0x31545844;
    p[21] = 0x08040310;
    p[22] = 8;
    p[25] = p[26] = 0; /* Omitted sub-block levels reuse the last block only in world mode. */
    const char *world = getenv("GTASA_LIBRW_WORLD");
    if (world && !strcmp(world, "1")) {
        failLevel = 1;
        assert(!readRecord(words, 120, FALSE));
        failLevel = -1;
        t = readRecord(words, 120, FALSE);
        assert(t && lastFormat == LIBRW_DXT1 && lastLevel == 2 && lastPixel.red == 1);
        assert(RwTextureDestroy(t) && !textures);
    } else assert(!readRecord(words, 120, FALSE));
    p[25] = p[28] = 8;
    t = readRecord(words, 136, FALSE);
    assert(t && lastFormat == LIBRW_DXT1 && lastLevel == 2 && RwTextureDestroy(t) && !textures);

    p[18] = rwRASTERFORMATMIPMAP | rwRASTERFORMAT8888;
    p[19] = 21;
    p[20] = 2 | (1u << 16);
    p[21] = 0x01040220;
    p[22] = 8;
    p[23] = 0xff112233;
    p[25] = 4;
    p[26] = 0x80445566;
    t = readRecord(words, 120, FALSE);
    assert(t && lastFormat == LIBRW_RGBA8 && lastPixel.red == 0x44 && lastPixel.blue == 0x66);
    assert(lastPixel.alpha == 0x80 && !memcmp(t->raster->cpPixels, p + 23, 8));
    assert(RwTextureDestroy(t) && !textures);

    p[0] = rwID_PCD3D8;
    p[18] = rwRASTERFORMAT565;
    p[19] = 0;
    p[21] = 0x00040210;
    p[22] = 4;
    p[23] = 0xfffff800;
    p[24] = 2;
    p[25] = 0x07e0;
    assert(!readRecord(words, 113, FALSE));
    badUpload = 1;
    assert(!readRecord(words, 114, FALSE));
    badUpload = 0;
    t = readRecord(words, 114, FALSE);
    assert(t && (RwRasterGetFormat(t->raster) & rwRASTERFORMATAUTOMIPMAP));
    assert(lastLevel == 1 && lastPixel.green == 252 && !memcmp(t->raster->cpPixels, p + 23, 4));
    assert(RwTextureDestroy(t) && !textures);
    p[21] |= 1u << 24;
    assert(!readRecord(words, 114, FALSE));

    p[18] = rwRASTERFORMATLUM8;
    p[21] = 0x00040108;
    p[22] = 2;
    p[23] = 0x8877;
    t = readRecord(words, 106, FALSE);
    assert(t && lastPixel.red == 0x77 && lastPixel.green == 0x77 && lastPixel.blue == 0x77);
    assert(RwTextureDestroy(t) && !textures);

    p[0] = rwID_XBOX;
    p[18] = rwRASTERFORMAT565;
    p[20] = 4 | (4u << 16);
    p[21] = 0x0c040110;
    p[22] = 8;
    assert(!readRecord(words, 111, FALSE));
    p[22] = 7;
    assert(!readRecord(words, 111, FALSE));
    p[22] = 8;
    for (int alpha = 0; alpha <= 1; ++alpha) {
        p[19] = alpha;
        t = readRecord(words, 112, FALSE);
        assert(t && lastFormat == (alpha ? LIBRW_DXT1A : LIBRW_DXT1));
        assert(LibrwRasterData(t->raster)->alpha == alpha && RwTextureDestroy(t) && !textures);
    }
    p[21] = 0x0f040110;
    p[22] = 16;
    t = readRecord(words, 120, FALSE);
    assert(t && lastFormat == LIBRW_DXT3 && RwTextureDestroy(t) && !textures);
    p[18] = rwRASTERFORMAT8888 | rwRASTERFORMATMIPMAP;
    t = readRecord(words, 120, FALSE);
    assert(t && lastFormat == LIBRW_DXT5 && RwTextureDestroy(t) && !textures);

    const char *ui = getenv("GTASA_TEST_UI_TXD");
    if (ui) {
        int count = -1;
        nativeCalls = 0;
        failCall = 2;
        assert(!LibrwImportUi(ui, &count) && !count && nativeCalls == 2 && !textures);
        failCall = 0;
    }
}

LibrwRasterBackend testRasterBackend(void)
{
    return (LibrwRasterBackend){16, createTarget, deleteTarget, deleteTexture, upload, readRow, restore, uploadNative};
}
static RwBool get(RwRenderState state, void *out)
{
    assert(state == rwRENDERSTATETEXTURERASTER);
    *(RwRaster **)out = bound;
    return TRUE;
}
static RwBool set(RwRenderState state, void *value)
{
    assert(state == rwRENDERSTATETEXTURERASTER && !value);
    bound = NULL;
    return TRUE;
}
static RwBool forbidden(void *out, void *in, RwInt32 n) { abort(); }
static RwBool systemRequest(RwInt32 op, void *out, void *in, RwInt32 n)
{
    if (op == rwDEVICESYSTEMREGISTER) *(RwDevice *)out = *_rwDeviceGetHandle();
    if (op == rwDEVICESYSTEMSTANDARDS)
        for (int i = 0; i < n; ++i) ((RwStandardFunc *)out)[i] = forbidden;
    return TRUE;
}
static void *openFile(const char *name, const char *mode) { return NULL; }
static RwBool gammaSet(RwReal gamma) { return TRUE; }
static void *allocate(size_t bytes, RwUInt32 hint) { return denyMemory ? NULL : malloc(bytes); }
static void *init(void *p, RwInt32 offset, RwInt32 size)
{
    assert(offset == sizeof(RwRaster) && size == sizeof(int));
    *(int *)((char *)p + offset) = 42;
    ++plugins;
    return p;
}
static void *term(void *p, RwInt32 offset, RwInt32 size)
{
    assert(*(int *)((char *)p + offset) == 42 && plugins > 0);
    if (LibrwRasterData(p)->rt) assert(targets == 1);
    --plugins;
    return p;
}
static void *check(void *p, RwInt32 offset, RwInt32 size) { return badPlugin ? NULL : p; }

static void pixels(void)
{
    int flags = rwRASTERTYPETEXTURE | rwRASTERFORMATMIPMAP | rwRASTERFORMATAUTOMIPMAP;
    RwRaster *r = RwRasterCreate(8, 2, 0, flags);
    assert(r && RwRasterGetNumLevels(r) == 4 && r->stride == 32);
    RwUInt8 source[64] = {1};
    denyMemory = 1;
    assert(!LibrwRasterKeepBase(r, source, sizeof(source)) && !r->cpPixels);
    denyMemory = 0;
    assert(!LibrwRasterKeepBase(r, source, sizeof(source) - 1));
    assert(LibrwRasterKeepBase(r, source, sizeof(source)));
    source[0] = 0;
    RwUInt8 *base = RwRasterLock(r, 0, rwRASTERLOCKWRITE);
    assert(base && base[0] == 1 && !LibrwRasterKeepBase(r, source, sizeof(source)));
    assert(base && !RwRasterLock(r, 0, rwRASTERLOCKREAD));
    memset(base, 0, 64);
    base[2] = 128;
    uploadCount = 0;
    assert(RwRasterUnlock(r) && uploadCount == 4 && lastLevel == 3 && lastPixel.red == 8);
    assert(r->cpPixels == base && base[2] == 128);
    assert(!RwRasterLock(r, 255, rwRASTERLOCKWRITE));
    denyMemory = 1;
    assert(!RwRasterLock(r, 1, rwRASTERLOCKWRITE));
    denyMemory = 0;
    assert(r->cpPixels == base && r->width == 8 && r->height == 2 && r->stride == 32);
    for (int i = 0; i < 2; ++i) {
        RwUInt8 *mip = RwRasterLock(r, 2, rwRASTERLOCKWRITE);
        assert(mip && mip != base && r->width == 2 && r->height == 1 && r->stride == 8);
        memset(mip, 5, 8);
        badUpload = i;
        assert(!!RwRasterUnlock(r) == !i);
        assert(lastLevel == 2 && lastWidth == 8 && lastHeight == 2);
        assert(r->cpPixels == base && r->width == 8 && r->height == 2 && r->stride == 32);
    }
    badUpload = 0;
    RwRaster *view = RwRasterCreate(0, 0, 0, rwRASTERTYPETEXTURE);
    RwRect rect = {1, 1, 2, 1};
    assert(view && !RwRasterSubRaster(view, r, &(RwRect){7, 1, 2, 1}));
    assert(RwRasterSubRaster(view, r, &rect) && !RwRasterDestroy(r));
    assert(RwRasterLock(view, 0, rwRASTERLOCKREAD) == base + 36);
    assert(RwRasterDestroy(view) && !(r->privateFlags & rwRASTERPIXELLOCKED));
    assert(RwRasterPushContext(r) && RwRasterPushContext(r));
    assert(RwRasterDestroy(r) && !textures && !RwRasterPopContext());
    RwRaster *camera = RwRasterCreate(2, 2, 0, rwRASTERTYPECAMERA);
    camera->width = 4;
    badRead = 1;
    assert(!RwRasterLock(camera, 0, rwRASTERLOCKREAD) && !camera->cpPixels);
    badRead = 0;
    RwUInt8 *row = RwRasterLock(camera, 0, rwRASTERLOCKREAD);
    assert(row && camera->stride == 16 && row[0] == 3 && row[2] == 1 && row[3] == 1 && !row[19]);
    restoreCount = 0;
    assert(RwRasterUnlock(camera) && !camera->cpPixels && restoreCount == 1 && RwRasterDestroy(camera));
}

static void images(void)
{
    RwRGBA colors[2] = {{255, 129, 3, 255}, {1, 2, 4, 127}}, result[2];
    RwImage input = {.width = 2, .height = 1, .stride = 8, .depth = 32, .cpPixels = (RwUInt8 *)colors};
    RwImage output = input;
    output.cpPixels = (RwUInt8 *)result;
    int w, h, d, flags;
    assert(RwImageFindRasterFormat(&input, rwRASTERTYPETEXTURE, &w, &h, &d, &flags));
    assert(w == 2 && h == 1 && d == 32 && (flags & rwRASTERFORMATMASK) == rwRASTERFORMAT8888);
    const int formats[] = {rwRASTERFORMAT8888, rwRASTERFORMAT888, rwRASTERFORMAT1555, rwRASTERFORMAT565,
                           rwRASTERFORMAT555, rwRASTERFORMAT4444, rwRASTERFORMATLUM8};
    const unsigned expected[] = {0xffff8103u, 0xffff8103u, 0xfe00, 0xfc00, 0x7e00, 0xff80, 152};
    for (unsigned i = 0; i < sizeof(formats)/sizeof(*formats); ++i) {
        RwRaster *r = RwRasterCreate(w, h, 0, rwRASTERTYPETEXTURE | formats[i]);
        assert(r && RwRasterSetFromImage(r, &input) && RwImageSetFromRaster(&output, r));
        assert(RwRGBAToPixel(colors, formats[i]) == expected[i]);
        assert(!memcmp(result, &lastPixel, sizeof(lastPixel)));
        if (i == 0) assert(!memcmp(colors, result, sizeof(colors)));
        assert(RwRasterDestroy(r) && !textures);
    }
    int pal = rwRASTERTYPETEXTURE | rwRASTERFORMATPAL4 | rwRASTERFORMAT8888;
    denyMemory = 1;
    assert(!RwRasterCreate(2, 1, 8, pal));
    denyMemory = 0;
    RwRaster *r = RwRasterCreate(2, 1, 8, pal);
    assert(r && (RwRasterGetFormat(r) & rwRASTERFORMATPAL8));
    assert(RwRasterLockPalette(r, rwRASTERLOCKWRITE) == r->palette);
    assert(RwRasterUnlockPalette(r) && !(r->privateFlags & rwRASTERPALETTELOCKED));
    assert(RwRasterSetFromImage(r, &input) && RwImageSetFromRaster(&output, r));
    assert(RwRasterDestroy(r) && !textures);
}

void frameModuleTests(void);
void cameraTests(void);
void imageModuleTests(void);
void streamModuleTests(void);
void textureModuleTests(void);
void textureUploadFailure(int fail) { badUpload = fail; }
LibrwCameraBackend testCameraBackend(void);
/* Exercise the production standard table through the reader with a recording display. */
static int registrations, opens, starts, stops, closes, shows, clears, quads, copies;
static RwBool declineCopy;
static RwInt32 blit[8];
static LibrwRasterQuad quad;
static RwBool windowRequest(RwInt32 op, void *out, void *in, RwInt32 n)
{
    if (op != rwDEVICESYSTEMGETNUMMODES) return FALSE;
    *(RwInt32 *)out = 7;
    return TRUE;
}
static int lines, triangles;
static RwBool primitive(RwPrimitiveType type, RwIm2DVertex *v, RwInt32 n) { return TRUE; }
static RwBool indexed(RwPrimitiveType type, RwIm2DVertex *v, RwInt32 n, RwImVertexIndex *idx, RwInt32 count)
{
    assert(v && n == 3 && idx[0] == 2 && idx[1] == 0);
    if (type == rwPRIMTYPELINELIST) {
        assert(count == 2);
        ++lines;
        return TRUE;
    }
    assert(type == rwPRIMTYPETRILIST && count == 3 && idx[2] == 1);
    ++triangles;
    return FALSE;
}
static void registerDriver(RwDevice *d)
{
    assert(d->fpSystem);
    d->fpIm2DRenderIndexedPrimitive = indexed;
    d->fpIm2DRenderPrimitive = primitive;
    ++registrations;
}
static void displayVertices(void)
{
    RwIm2DVertex v[300] = {{1, 2, -1, 4, 0xaabbccdd, 5, 6}, {.z = 0.5f}, {.z = 2}};
    assert(RwIm2DRenderLine(v, 3, 2, 0) && !RwIm2DRenderTriangle(v, 3, 2, 0, 1));
    assert(!RwIm2DRenderLine(v, 3, -1, 0) && !RwIm2DRenderTriangle(v, 3, 2, 3, 0));
    assert(lines == 1 && triangles == 1);
    RwMemoryFunctions saved = RWSRCGLOBAL(memoryFuncs);
    RWSRCGLOBAL(memoryFuncs).rwmalloc = allocate;
    denyMemory = 1;
    assert(!LibrwPackIm2D(rwPRIMTYPETRILIST, v, 3));
    denyMemory = 0;
    RwIm2DVertex *p = LibrwPackIm2D(rwPRIMTYPETRILIST, v, 3);
    assert(p && p != v && p->emissiveColor == 0xaaddccbb && p[0].z == 0 && p[1].z == 0.5f && p[2].z == 1);
    assert(v[0].z == -1 && v[0].emissiveColor == 0xaabbccdd && p->rhw == 4 && p->u == 5 && p->v == 6);
    denyMemory = 1;
    assert(!LibrwPackIm2D(rwPRIMTYPETRILIST, v, 300) && LibrwPackIm2D(rwPRIMTYPETRILIST, v, 3) == p);
    denyMemory = 0;
    assert(LibrwPackIm2D(rwPRIMTYPETRILIST, v, 300));
    assert(!LibrwPackIm2D(rwPRIMTYPETRILIST, v, INT_MAX) && !LibrwPackIm2D(rwPRIMTYPENAPRIMTYPE, v, 3));
    RWSRCGLOBAL(memoryFuncs) = saved;
}
static RwBool openDisplay(void) { return ++opens != 1; }
static void closeDisplay(void) { ++closes; }
static void startDisplay(void) { ++starts; }
static void stopDisplay(void) { ++stops; }
static RwBool present(void *raster, void *device, RwInt32 flags)
{
    assert(raster && !device && flags == 13);
    ++shows;
    return TRUE;
}
static void clearDisplay(const RwRect *rect, const RwRGBA *color)
{
    if (color) {
        assert(rect->x == 1 && rect->y == 0 && rect->w == 3 && rect->h == 2);
        assert(!memcmp(color, &(RwRGBA){0x34, 0x56, 0x78, 0x12}, sizeof(*color)));
    } else assert(!rect->x && !rect->y && rect->w == 4 && rect->h == 2);
    ++clears;
}
static PortTexture *copyDisplay(PortTarget *target, PortTexture *old, RwInt32 w, RwInt32 h, const RwInt32 rect[8])
{
    assert(w == 8 && h == 4 && target == (PortTarget *)&targetToken && old);
    memcpy(blit, rect, sizeof(blit));
    ++copies;
    return declineCopy ? NULL : (PortTexture *)&colorToken;
}
static void drawQuad(PortTexture *texture, const LibrwRasterQuad *q)
{
    assert(texture);
    quad = *q;
    ++quads;
}

static void displayTests(void)
{
    LibrwDisplay backend = {windowRequest, registerDriver, openDisplay, closeDisplay, startDisplay,
                            stopDisplay, present, clearDisplay, copyDisplay, drawQuad};
    LibrwDevice plan = {.raster = testRasterBackend()};
    LibrwEngineHost host = {openFile, FALSE, LibrwRegisterRasters, gammaSet};
    LibrwBindEngine(&host);
    assert(!LibrwBindDisplay(&plan, &(LibrwDisplay){0}));
    assert(LibrwBindDisplay(&plan, &backend));
    backend.open = NULL; /* Binding must copy the record. */
    assert(RwEngineInit(NULL, 0, 0));
    RwEngineOpenParams params = {0};
    assert(!RwEngineOpen(&params) && RwEngineOpen(&params));
    assert(registrations == 2 && opens == 2 && RwEngineGetNumVideoModes() == 7);
    assert(RwEngineGetMaxTextureSize() == 2048);
    RwSystemFunc request = RWSRCGLOBAL(dOpenDevice.fpSystem);
    RwUInt16 id = 0;
    assert(request(rwDEVICESYSTEMGETID, &id, NULL, 0) && id == 2);
    assert(!request(-1, NULL, NULL, 0) && !request(rwDEVICESYSTEMGETMODE, NULL, NULL, 0));
    RwStandardFunc small[2] = {NULL, forbidden};
    assert(request(rwDEVICESYSTEMSTANDARDS, small, NULL, 1) && small[1] == forbidden && !small[0](NULL, NULL, 0));
    assert(!request(rwDEVICESYSTEMSTANDARDS, small, NULL, -1));
    assert(RwEngineStart() && starts == 1);
    displayVertices();
    RwStandardFunc *ops = RWSRCGLOBAL(stdFunc);
    RwStandardFunc render = ops[rwSTANDARDRASTERRENDERFAST];
    RwStandardFunc fill = ops[rwSTANDARDRASTERCLEARRECT];
    assert(!ops[rwSTANDARDRASTERLOCK](NULL, NULL, 0) && !render(NULL, NULL, 0));
    RwRaster *src = RwRasterCreate(4, 2, 0, rwRASTERTYPECAMERA);
    RwRaster *dst = RwRasterCreate(8, 4, 0, rwRASTERTYPECAMERATEXTURE);
    assert(src && dst && RwRasterPushContext(dst));
    int restored = restoreCount;
    src->stride = 4; /* A resized camera still has the old stride until its next lock. */
    assert(RwRasterRenderFast(src, 0, 0) == src && copies == 1 && restoreCount == restored);
    assert(!memcmp(blit, (int[]){0, 0, 4, 2, 0, 2, 4, 0}, sizeof(blit)));
    declineCopy = TRUE;
    assert(render(src, NULL, 0) && textures == 1 && restoreCount == restored + 1);
    assert(!memcmp(&lastPixel, &(RwRGBA){1, 2, 3, 255}, sizeof(lastPixel)));
    declineCopy = FALSE;
    assert(render(src, NULL, 0) && !textures && targets == 1);
    assert(RwRasterPopContext() == dst && RwRasterDestroy(dst) && !targets);

    dst = RwRasterCreate(3, 2, 0, rwRASTERTYPETEXTURE);
    assert(dst && RwRasterPushContext(dst));
    RwUInt8 *to = RwRasterLock(dst, 0, rwRASTERLOCKWRITE);
    badRead = TRUE;
    assert(to && !render(src, NULL, 0) && dst->cpPixels == to && (dst->privateFlags & rwRASTERPIXELLOCKEDWRITE));
    badRead = FALSE;
    RwUInt8 *from = RwRasterLock(src, 0, rwRASTERLOCKREAD);
    assert(from && render(src, NULL, 0));
    assert(src->cpPixels == from && dst->cpPixels == to && !memcmp(to, from, 12) && !memcmp(to + 12, from + 16, 12));
    assert(RwRasterUnlock(src) && RwRasterUnlock(dst));
    badUpload = TRUE;
    assert(!render(src, NULL, 0) && !(src->privateFlags & rwRASTERPIXELLOCKED) && !(dst->privateFlags & rwRASTERPIXELLOCKED));
    badUpload = FALSE;
    assert(!fill(NULL, &(RwRect){INT_MAX, 1, 2, 2}, 0));
    assert(!fill(NULL, &(RwRect){-1, 0, 2, 1}, 0));
    assert(RwRasterClear(0x11223344) && RwRasterPopContext() == dst);
    RwRaster *view = RwRasterSubRaster(RwRasterCreate(0, 0, 0, 0), dst, &(RwRect){1, 0, 2, 2});
    assert(view && RwRasterPushContext(view) && RwRasterClearRect(&(RwRect){0, 1, 2, 1}, 0x55667788));
    assert(RwRasterPopContext() == view);
    const RwUInt32 *words = (const RwUInt32 *)dst->cpPixels;
    assert(words[0] == 0x11223344 && words[3] == words[0] && words[4] == 0x55667788 && words[5] == words[4]);
    assert(RwRasterPushContext(src));
    assert(RwRasterRender(view, 1, 1) == view && quads == 1 && !quad.opaque);
    assert(quad.x == -0.5f && quad.y == 0 && quad.width == 1 && quad.height == -2 && quad.u == 0.25f && quad.du == 0.5f);
    assert(RwRasterRenderScaled(view, &(RwRect){0, 0, 4, 1}) == view && quad.width == 2 && quad.height == -1);
    assert(RwRasterRenderFast(view, 0, 0) == view && quad.opaque && quads == 3);
    assert(RwRasterClearRect(&(RwRect){1, 0, 3, 2}, 0x12345678) && clears == 1);
    assert(RwRasterPopContext() == src && RwRasterShowRaster(src, NULL, 13) == src && shows == 1);
    assert(RwRasterDestroy(view) && RwRasterDestroy(dst) && RwRasterDestroy(src));
    RwRaster *z = RwRasterCreate(4, 2, 0, rwRASTERTYPEZBUFFER);
    assert(z && RwRasterPushContext(z) && RwRasterClear(0) && clears == 2 && RwRasterDestroy(z));
    const int formats[] = {rwRASTERFORMATLUM8, rwRASTERFORMAT565, rwRASTERFORMAT8888};
    for (int i = 0; i < 3; ++i) {
        dst = RwRasterCreate(2, 1, 0, rwRASTERTYPETEXTURE | formats[i]);
        assert(dst && RwRasterPushContext(dst) && RwRasterClear(0x12345678));
        assert(!memcmp(dst->cpPixels, "\x78\x56\x34\x12", 1u << i));
        assert(RwRasterDestroy(dst));
    }
    assert(!textures && !targets && RwEngineStop() && stops == 1);
    assert(RwEngineClose() && closes == 1 && RwEngineTerm());
    assert(!request(rwDEVICESYSTEMGETID, &id, NULL, 0));
    LibrwBindEngine(NULL);
    assert(LibrwBindDevice(NULL));
}

void rasterTests(void)
{
    LibrwDevice plan = {.driver = {.fpSystem = systemRequest, .fpRenderStateGet = get, .fpRenderStateSet = set}};
    assert(!LibrwBindDevice(&plan));
    plan.raster = testRasterBackend();
    plan.camera = testCameraBackend();
    assert(LibrwBindDevice(&plan));
    for (int mode = 0; mode < 3; ++mode) {
        LibrwEngineHost host = {openFile, mode == 2, LibrwRegisterRasters, gammaSet};
        LibrwBindEngine(&host);
        assert(RwEngineInit(NULL, mode == 1 ? rwENGINEINITNOFREELISTS : 0, 0));
        assert(RwRasterGetPluginOffset(rwID_DEVICEMODULE) == -1);
        assert(RwRasterRegisterPlugin(sizeof(int), 777, init, term, NULL) == sizeof(RwRaster));
        assert(RwRasterRegisterPlugin(0, 778, check, NULL, NULL) > 0);
        RwEngineOpenParams params = {0};
        assert(RwEngineOpen(&params));
        RWSRCGLOBAL(memoryFuncs).rwmalloc = allocate;
        for (int cycle = 0; cycle < 2; ++cycle) {
            assert(RwEngineStart());
            assert(!RwRasterCreate(INT_MAX, 4, 32, rwRASTERTYPETEXTURE));
            for (badTarget = 2; badTarget; --badTarget) {
                assert(!RwRasterCreate(8, 4, 0, rwRASTERTYPECAMERATEXTURE));
                assert(!targets && !plugins);
            }
            badPlugin = 1;
            assert(!RwRasterCreate(8, 4, 0, rwRASTERTYPECAMERATEXTURE) && !targets && !plugins);
            badPlugin = 0;
            pixels();
            images();
            bound = RwRasterCreate(8, 4, 0, rwRASTERTYPECAMERATEXTURE);
            assert(bound && !LibrwRasterData(bound)->alpha);
            RwTexture t = {0};
            assert(RwTextureSetRaster(&t, bound) && t.raster == bound && RwTextureSetRaster(&t, NULL));
            memset(RwRasterLock(bound, 0, rwRASTERLOCKWRITE), 0, 128);
            assert(RwRasterUnlock(bound) && textures == 1 && targets == 1);
            if (cycle) LibrwRasterSetTexture(bound, (PortTexture *)&colorToken);
            assert(textures == !cycle && RwRasterPushContext(bound));
            /* Leave the target, view and both levels of a managed texture live. */
            RwRaster *base = RwRasterCreate(4, 4, 0, rwRASTERTYPETEXTURE | rwRASTERFORMATMIPMAP);
            assert(RwRasterLock(base, 0, rwRASTERLOCKREAD) && RwRasterUnlock(base));
            assert(RwRasterLock(base, 1, rwRASTERLOCKWRITE));
            assert(RwRasterSubRaster(RwRasterCreate(0, 0, 0, 0), bound, &(RwRect){0, 0, 1, 1}));
            assert(RwEngineStop() && !plugins && !targets && !textures && !bound && !RwRasterGetCurrentContext());
            assert(!RwRasterCreate(1, 1, 0, 0));
        }
        assert(RwEngineClose() && RwEngineTerm());
        assert(LibrwRwRasterRegistry()->sizeOfStruct == sizeof(RwRaster));
    }
    frameModuleTests();
    cameraTests();
    imageModuleTests();
    streamModuleTests();
    textureModuleTests();
    displayTests();
    assert(!textures);
    LibrwBindEngine(NULL);
    assert(LibrwBindDevice(NULL));
}
