#include "textures_abi.h"
#include "RenderWare/world/bamateri.h"
#include "txd_abi.h"
#include "engine_abi.h"
#include "images_abi.h"
#include "raster_abi.h"
#include "RenderWare/src/plcore/bastream.h"
#include <rpworld.h>
#include <assert.h>
#include <limits.h>
#include <string.h>

void textureUploadFailure(int fail);
void nativeTextureTests(void);
static int textures, dictionaries, reject, texReads, dictReads;
static void *initTexture(void *obj, RwInt32 off, RwInt32 size)
{
    RwTexture *t = obj;
    assert(off == sizeof(*t) && size == 4 && t->refCount == 1);
    *(int *)((char *)obj + off) = 123;
    ++textures;
    return obj;
}
static void *termTexture(void *obj, RwInt32 off, RwInt32 size)
{
    assert(textures && ((RwTexture *)obj)->refCount == 1 && *(int *)((char *)obj + off) == 123);
    --textures;
    return obj;
}
static void *checkTexture(void *obj, RwInt32 off, RwInt32 size)
{
    if (reject != 1) return obj;
    RwTexDictionaryAddTexture(RwTexDictionaryGetCurrent(), obj);
    return NULL;
}
static void *initDict(void *obj, RwInt32 off, RwInt32 size) { ++dictionaries; return obj; }
static void *termDict(void *obj, RwInt32 off, RwInt32 size) { assert(dictionaries); --dictionaries; return obj; }
static void *checkDict(void *obj, RwInt32 off, RwInt32 size)
{
    if (reject != 2) return obj;
    assert(RwTexDictionaryAddTexture(obj, RwTextureCreate(NULL)));
    return NULL;
}
static RwBool alwaysTexture(void *obj, RwInt32 off, RwInt32 size) { ++texReads; return reject != 3; }
static RwBool alwaysDict(void *obj, RwInt32 off, RwInt32 size) { ++dictReads; return reject != 4; }
static RwInt32 chunkSize(const void *obj, RwInt32 off, RwInt32 size) { return 4; }
static RwStream *writeChunk(RwStream *s, RwInt32 n, const void *obj, RwInt32 off, RwInt32 size)
{
    return reject == 5 ? NULL : RwStreamWrite(s, (const char *)obj + off, n);
}
static RwStream *readChunk(RwStream *s, RwInt32 n, void *obj, RwInt32 off, RwInt32 size)
{
    int value;
    return n == 4 && RwStreamRead(s, &value, 4) == 4 && value == 123 && reject != 6 ? s : NULL;
}
static void *noFile(const char *name, const char *mode) { return NULL; }
static RwBool attach(void)
{
    return RwEngineRegisterPlugin(sizeof(rwStreamGlobals), rwID_STREAMMODULE,
                                  _rwStreamModuleOpen, _rwStreamModuleClose) >= 0 &&
           LibrwRegisterImages() && LibrwRegisterRasters() && LibrwRegisterTextures() &&
           RwEngineRegisterPlugin(sizeof(rpMaterialGlobals), rwID_MATERIALMODULE, _rpMaterialOpen, _rpMaterialClose) >= 0;
}

static void lifetime(void)
{
    RwTexDictionary *base = RwTexDictionaryGetCurrent();
    assert(base && dictionaries == 1 && !textures);
    reject = 1;
    assert(!RwTextureCreate(NULL) && !textures && rwLinkListEmpty(&base->texturesInDict));
    reject = 2;
    assert(!RwTexDictionaryCreate() && !textures && dictionaries == 1);
    reject = 0;
    RwTexDictionary *other = RwTexDictionaryCreate();
    RwTexture *t = RwTextureCreate(NULL);
    assert(t && other && RwTextureSetName(t, "Abc") && RwTexDictionaryAddTexture(base, t));
    assert(RwTextureRead("aBC", NULL) == t && t->refCount == 2);
    assert(RwTextureDestroy(t) && RwTexDictionaryAddTexture(other, t));
    assert(!LibrwTextureFind("abc") && !RwTexDictionarySetCurrent(NULL) && LibrwTextureFind("ABC") == t);
    assert(RwTexDictionarySetCurrent(other) == other && t->refCount == 1);
    RpMaterial material = {0};
    assert(RpMaterialSetTexture(&material, t) && RpMaterialSetTexture(&material, t) && t->refCount == 2);
    assert(RwTexDictionaryDestroy(other) && !RwTexDictionaryGetCurrent() && t->refCount == 1 && !t->dict);
    assert(RpMaterialSetTexture(&material, NULL) && !textures && RwTexDictionarySetCurrent(base));
}

static RwBool exists(const char *file) { return !strcmp(file, "tex.bmp") || !strcmp(file, "texm1.bmp"); }
static RwImage *decode(const char *file)
{
    if (reject == 7 && !strcmp(file, "texm1.bmp")) return NULL;
    RwImage *image = RwImageCreate(2, 2, 32);
    assert(image && RwImageAllocatePixels(image));
    for (int i = 0; i < 4; ++i) ((RwRGBA *)image->cpPixels)[i] = (RwRGBA){3, 7, 9, 33};
    return image;
}
static void mipmaps(void)
{
    RWSRCGLOBAL(fileFuncs).rwfexist = exists;
    assert(RwImageRegisterImageFormat("bmp", decode, NULL));
    char name[256] = "tex", mask[256] = "mask";
    assert(RwTextureGenerateMipmapName(name, mask, 10, 0) && !strcmp(name, "texma") && !strcmp(mask, "maskma"));
    assert(!RwTextureGetMipmapping() && !RwTextureGetAutoMipmapping());
    RwTextureSetMipmapping(TRUE);
    reject = 7;
    assert(!RwTextureRead("tex", NULL) && !textures);
    reject = 0;
    for (int automatic = 0; automatic <= 1; ++automatic) {
        RwTextureSetAutoMipmapping(automatic);
        RwTexture *t = RwTextureRead("tex", NULL);
        assert(t && t->dict && RwRasterGetNumLevels(t->raster) == 2);
        RwImage *borrowed = decode("tex.bmp");
        RwUInt8 saved = t->raster->cFormat;
        textureUploadFailure(1);
        assert(!RwTextureRasterGenerateMipmaps(t->raster, borrowed));
        textureUploadFailure(0);
        assert(t->raster->cFormat == saved && !(t->raster->privateFlags & rwRASTERPIXELLOCKED));
        assert(RwTextureRasterGenerateMipmaps(t->raster, borrowed));
        assert(!(borrowed->flags & rwIMAGEGAMMACORRECTED) && RwImageDestroy(borrowed));
        assert(RwTextureDestroy(t) && !textures);
    }
    RwTextureSetMipmapping(FALSE);
    RwTextureSetAutoMipmapping(FALSE);
}

static RwTexDictionary *load(RwMemory memory)
{
    RwStream *s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &memory);
    assert(s);
    RwTexDictionary *dict = RwStreamFindChunk(s, rwID_TEXDICTIONARY, NULL, NULL) ? RwTexDictionaryStreamRead(s) : NULL;
    if (dict) assert(s->Type.memory.position == memory.length);
    assert(RwStreamClose(s, NULL));
    return dict;
}
static void references(RwTexture *t)
{
    RwMemory data;
    RwStream *s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMWRITE, NULL);
    assert(s && RwTextureStreamWrite(t, s) && RwStreamClose(s, &data));
    assert(data.length == rwCHUNKHEADERSIZE + RwTextureStreamGetSize(t));
    RwTextureSetMipmapping(TRUE);
    RwTextureSetAutoMipmapping(TRUE);
    for (int i = 0; i < 2; ++i) {
        reject = i ? 3 : 0;
        s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &data);
        assert(s && RwStreamFindChunk(s, rwID_TEXTURE, NULL, NULL));
        RwTexture *result = RwTextureStreamRead(s);
        if (i) assert(!result);
        else assert(result == t && t->refCount == 2 && RwTextureDestroy(result));
        assert(RwTextureGetMipmapping() && RwTextureGetAutoMipmapping() && t->refCount == 1);
        assert(RwStreamClose(s, NULL));
    }
    reject = 0;
    RwTextureSetMipmapping(FALSE);
    RwTextureSetAutoMipmapping(FALSE);
    RwFree(data.start);
}

static void roundTrip(void)
{
    RwTexDictionary *base = RwTexDictionaryGetCurrent();
    RwTexture *t = RwTextureRead("tex", NULL);
    assert(t && RwTextureSetMaskName(t, "alpha"));
    RwTextureSetFilterMode(t, rwFILTERLINEAR);
    RwTextureSetAddressingU(t, rwTEXTUREADDRESSCLAMP);
    RwUInt32 sampler = t->filterAddressing;
    references(t);
    RpMaterial *mat = RpMaterialCreate();
    RwMemory wire;
    RwStream *writer = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMWRITE, NULL);
    assert(mat && writer && RpMaterialSetTexture(mat, t) && t->refCount == 2);
    assert(RpMaterialStreamWrite(mat, writer) && RwStreamClose(writer, &wire));
    assert(wire.length == rwCHUNKHEADERSIZE + RpMaterialStreamGetSize(mat));
    assert(RpMaterialDestroy(mat) && t->refCount == 1);
    RwStream *reader = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &wire);
    assert(reader && RwStreamFindChunk(reader, rwID_MATERIAL, NULL, NULL));
    mat = RpMaterialStreamRead(reader);
    assert(mat && mat->texture == t && t->refCount == 2 && RwStreamClose(reader, NULL));
    assert(RpMaterialDestroy(mat) && t->refCount == 1);
    RwFree(wire.start);
    RwTexture *other = RwTextureRead("tex.bmp", NULL);
    assert(other && other != t && textures == 2);
    assert(RwTextureSetName(other, "other"));
    RwMemory data;
    RwStream *s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMWRITE, NULL);
    assert(s && RwTexDictionaryStreamWrite(base, s) && RwStreamClose(s, &data));
    assert(data.length == rwCHUNKHEADERSIZE + RwTexDictionaryStreamGetSize(base));
    reject = 5;
    s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMWRITE, NULL);
    RwMemory failed;
    assert(s && !RwTexDictionaryStreamWrite(base, s) && RwStreamClose(s, &failed));
    RwFree(failed.start);
    reject = 0;
    assert(RwTextureDestroy(t) && RwTextureDestroy(other) && !textures);
    for (unsigned n = 0; n < data.length; ++n) {
        RwMemory prefix = data;
        prefix.length = n;
        assert(!load(prefix) && !textures && dictionaries == 1);
    }
    for (int i = 1; i <= 6; ++i) {
        if (i == 5) continue;
        reject = i;
        assert(!load(data) && !textures && dictionaries == 1);
    }
    reject = 0;
    textureUploadFailure(1);
    assert(!load(data) && !textures && dictionaries == 1);
    textureUploadFailure(0);
    /* Oversized dictionary descriptor, native record, STRUCT and pixel span. */
    int offsets[] = {16, 32, 44, 140};
    for (int i = 0; i < 4; ++i) {
        RwUInt32 old;
        memcpy(&old, data.start + offsets[i], 4);
        memset(data.start + offsets[i], 255, 4);
        assert(!load(data) && !textures && dictionaries == 1);
        memcpy(data.start + offsets[i], &old, 4);
    }
    texReads = dictReads = 0;
    RwTexDictionary *dict = load(data);
    assert(dict && RwTexDictionaryGetCurrent() == base && texReads == 2 && dictReads == 1);
    assert(RwTexDictionaryFindNamedTexture(dict, "other"));
    t = RwTexDictionaryFindNamedTexture(dict, "tex");
    assert(t && !strcmp(t->mask, "alpha") && t->filterAddressing == sampler);
    assert(t->raster->cpPixels && !memcmp(t->raster->cpPixels, (RwUInt8[]){9,7,3,33}, 4));
    assert(RwTexDictionaryDestroy(dict) && !textures && dictionaries == 1);
    RwFree(data.start);
}

void textureModuleTests(void)
{
    for (int mode = 0; mode < 3; ++mode) {
        LibrwEngineHost host = {noFile, mode == 2, attach, RwImageSetGamma};
        LibrwBindEngine(&host);
        assert(RwEngineInit(NULL, mode == 1 ? rwENGINEINITNOFREELISTS : 0, 0));
        assert(RwTextureRegisterPlugin(4, 777, initTexture, termTexture, NULL) >= 0);
        assert(RwTextureRegisterPlugin(0, 778, checkTexture, NULL, NULL) >= 0);
        assert(RwTexDictionaryRegisterPlugin(0, 779, initDict, termDict, NULL) >= 0);
        assert(RwTexDictionaryRegisterPlugin(0, 780, checkDict, NULL, NULL) >= 0);
        assert(RwTextureRegisterPluginStream(777, readChunk, writeChunk, chunkSize) >= 0);
        assert(RwTextureSetStreamAlwaysCallBack(777, alwaysTexture) >= 0);
        assert(RwTexDictionarySetStreamAlwaysCallBack(779, alwaysDict) >= 0);
        RwEngineOpenParams params = {0};
        assert(RwEngineOpen(&params));
        reject = 2;
        assert(!RwEngineStart() && !RwTexDictionaryGetCurrent() && !textures && !dictionaries);
        reject = 0;
        for (int i = 0; i < 2; ++i) {
            assert(RwEngineStart());
            lifetime();
            mipmaps();
            nativeTextureTests();
            roundTrip();
            RwTexDictionary *dict = RwTexDictionaryCreate();
            RwTexture *t = RwTextureCreate(NULL);
            assert(dict && t && RwTexDictionaryAddTexture(dict, t));
            RwTextureAddRef(t);
            assert(!RwTexDictionaryStreamGetSize(dict));
            assert(RwEngineStop() && !textures && !dictionaries && !RwTextureCreate(NULL));
        }
        assert(RwEngineClose() && RwEngineTerm() && RwTextureGetPluginOffset(777) == -1);
    }
}
