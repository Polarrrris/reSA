#include "images_abi.h"
#include "engine_abi.h"
#include "RenderWare/src/plcore/bastream.h"
#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static int live, reject, failPath, failPixels;
static void *allocate(size_t bytes, RwUInt32 hint)
{
    if (failPath && (hint & rwMEMHINTFLAG_RESIZABLE) && bytes == 256) return NULL;
    if (failPixels && hint == (rwMEMHINTDUR_EVENT | rwID_IMAGE) && bytes == 24) return NULL;
    return malloc(bytes);
}
static void *resize(void *ptr, size_t n, RwUInt32 hint) { return failPath ? NULL : realloc(ptr, n); }
static void *init(void *obj, RwInt32 offset, RwInt32 size)
{
    assert(size == 4 && offset == sizeof(RwImage));
    *(int *)((char *)obj + offset) = 42;
    ++live;
    return obj;
}
static void *fini(void *obj, RwInt32 offset, RwInt32 size)
{
    assert(live && *(int *)((char *)obj + offset) == 42);
    --live;
    return obj;
}
static void *check(void *obj, RwInt32 offset, RwInt32 size) { return reject ? NULL : obj; }
static RwBool attach(void)
{
    return RwEngineRegisterPlugin(sizeof(rwStreamGlobals), rwID_STREAMMODULE,
                                  _rwStreamModuleOpen, _rwStreamModuleClose) >= 0 && LibrwRegisterImages();
}
static void *noFile(const char *name, const char *mode) { return NULL; }
static RwBool exists(const char *name)
{
    return !strcmp(name, "bad/a.BMP") || !strcmp(name, "ok/a.BMP") ||
           !strcmp(name, "ok/m.bmp") || !strcmp(name, "C:\\m.bmp");
}
static RwImage *decode(const char *name)
{
    if (!strcmp(name, "bad/a.BMP")) {
        assert(RwImageSetPath("ok/"));
        return NULL;
    }
    RwImage *image = RwImageCreate(1, 1, 32);
    assert(image && RwImageAllocatePixels(image));
    *(RwRGBA *)image->cpPixels = (RwRGBA){43, 82, 14, 255};
    return image;
}
static RwImage *encode(RwImage *image, const char *name) { return !strcmp(name, "a.bmp") ? image : NULL; }
static void paths(void)
{
    char longPath[400];
    memset(longPath, 'x', sizeof(longPath));
    strcpy(longPath + 390, "bad/;ok/");
    RWSRCGLOBAL(fileFuncs).rwfexist = exists;
    assert(!*RwImageGetPath() && !RwImageRead("C:\\m.bmp"));
    assert(RwImageRegisterImageFormat("bmp", decode, NULL));
    assert(RwImageRegisterImageFormat("BMP", NULL, encode));
    failPath = 1;
    assert(!RwImageSetPath(longPath) && !*RwImageGetPath());
    failPath = 0;
    assert(RwImageSetPath(longPath) && RwImageSetPath(RwImageGetPath() + 390));
    assert(!strcmp(RwImageGetPath(), "bad/;ok/"));
    assert(!strcmp(RwImageFindFileType("a"), ".BMP"));
    RwImage *image = RwImageReadMaskedImage("a.BMP", "m.bmp");
    assert(image && image->cpPixels[3] == 82 && live == 1);
    assert(RwImageWrite(image, "a.bmp") == image && !RwImageWrite(image, "a.Bmp"));
    assert(!RwImageReadMaskedImage("a.BMP", "none.bmp") && live == 1);
    assert(RwImageDestroy(image) && RwImageDestroy(RwImageRead("C:\\m.bmp")) && !live);
}

static void tables(void)
{
    assert(RwImageGetGamma() == 1 && !RwImageSetGamma(NAN) && !RwImageSetGamma(0));
    RwRGBA src[256], dst[256];
    for (int i = 0; i < 256; ++i) src[i] = (RwRGBA){i, i, i, 255-i};
    const RwReal values[] = {0.45f, 1, 1.8f, 2.2f, 2.4f};
    for (size_t j = 0; j < sizeof(values)/sizeof(*values); ++j) {
        assert(RwImageSetGamma(values[j]));
        for (int inv = 0; inv < 2; ++inv) {
            if (inv) _rwImageGammaUnCorrectArrayOfRGBA(dst, src, 256);
            else _rwImageGammaCorrectArrayOfRGBA(dst, src, 256);
            RwReal power = inv ? values[j] : 1.0f / values[j];
            for (int i = 0; i < 256; ++i) {
                RwReal scaled = (RwReal)pow(i / 255.0f, power) * 255.0f;
                int v = RwInt32FromRealMacro(scaled + 0.5f);
                assert(dst[i].red == v && dst[i].green == v && dst[i].blue == v && dst[i].alpha == 255-i);
            }
        }
    }
}

typedef struct Cursor { RwUInt8 *data; RwUInt32 left; } Cursor;
static RwUInt32 readBytes(void *data, void *dst, RwUInt32 n)
{
    Cursor *c = data;
    if (n > c->left) n = c->left;
    memcpy(dst, c->data, n);
    c->left -= n;
    c->data += n;
    return n;
}
static RwBool writeBytes(void *data, const void *src, RwUInt32 n)
{
    Cursor *c = data;
    if (n > c->left) return FALSE;
    c->left -= n;
    return TRUE;
}
static void streams(int depth, int stride)
{
    RwUInt8 pixels[50] = {1,2,3};
    RwRGBA palette[256] = {{0}};
    RwImage src = {.width=3, .height=2, .depth=depth, .stride=stride, .cpPixels=pixels,
                   .palette=depth == 32 ? NULL : palette};
    pixels[stride+2] = 5;
    palette[5].red = 49;
    RwStream *s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMWRITE, NULL);
    RwMemory buffer;
    assert(s && RwImageStreamWrite(&src, s) && RwStreamClose(s, &buffer));
    assert(buffer.length == RwImageStreamGetSize(&src) + rwCHUNKHEADERSIZE);
    Cursor cursor;
    RwStream custom = {.type=rwSTREAMCUSTOM, .Type.custom={.sfnread=readBytes, .sfnwrite=writeBytes, .data=&cursor}};
    for (RwUInt32 n = 0; n < buffer.length; ++n) {
        cursor = (Cursor){buffer.start, n};
        assert(!RwImageStreamWrite(&src, &custom));
        cursor = (Cursor){buffer.start, n};
        assert(!(RwStreamFindChunk(&custom, rwID_IMAGE, NULL, NULL) && RwImageStreamRead(&custom)) && !live);
    }
    s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &buffer);
    assert(s && RwStreamFindChunk(s, rwID_IMAGE, NULL, NULL));
    RwImage *dst = RwImageStreamRead(s);
    assert(dst && dst->cpPixels[dst->stride+2] == 5 && s->Type.memory.position == buffer.length);
    assert(depth == 32 || (dst->palette[5].red == 49 && !dst->cpPixels[3]));
    assert(RwImageGammaCorrect(dst) && (dst->flags & rwIMAGEGAMMACORRECTED));
    assert(RwImageDestroy(dst) && !live);
    RwInt32 *desc = (RwInt32 *)(buffer.start + 2*rwCHUNKHEADERSIZE);
    for (int i = 0; i < 6; ++i) {
        s->Type.memory.position = rwCHUNKHEADERSIZE;
        desc[-2] = i == 1 ? 15 : 16;
        desc[3] = i == 2 ? 1 : i == 3 ? INT_MAX : stride;
        reject = i == 0;
        failPixels = i == 4;
        if (i == 4 && depth != 32) continue;
        if (i == 5) {
            if (depth != 4) continue;
            buffer.start[2*rwCHUNKHEADERSIZE + 16] = 16;
        }
        assert(!RwImageStreamRead(s) && !live);
    }
    assert(RwStreamClose(s, NULL));
    RwFree(buffer.start);
}

void imagesTest(void);
void imageModuleTests(void)
{
    for (int mode = 0; mode < 3; ++mode) {
        LibrwEngineHost host = {noFile, mode == 2, attach, RwImageSetGamma};
        LibrwBindEngine(&host);
        assert(RwEngineInit(NULL, mode == 1 ? rwENGINEINITNOFREELISTS : 0, 0));
        assert(RwImageRegisterPlugin(4, 777, init, fini, NULL) >= 0);
        assert(RwImageRegisterPlugin(0, 778, check, NULL, NULL) >= 0);
        RwEngineOpenParams params = {0};
        assert(RwEngineOpen(&params));
        RWSRCGLOBAL(memoryFuncs).rwmalloc = allocate;
        RWSRCGLOBAL(memoryFuncs).rwrealloc = resize;
        failPath = 1;
        assert(!RwEngineStart() && !RwImageGetPath() && !RwImageCreate(1, 1, 32));
        failPath = 0;
        for (int i = 0; i < 2; ++i) {
            assert(RwEngineStart());
            paths();
            tables();
            streams(4, 3);
            streams(8, 9);
            streams(32, 16);
            if (mode == 2 && i) imagesTest();
            assert(!live && RwImageAllocatePixels(RwImageCreate(2, 2, 8)) && live == 1);
            assert(RwEngineStop() && !live && !RwImageGetPath() && !RwImageCreate(1, 1, 32));
        }
        assert(RwEngineClose() && RwEngineTerm() && RwImageGetPluginOffset(777) == -1);
    }
}
