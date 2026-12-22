#include "textures_abi.h"
#include "registry.h"
#include <string.h>

#include "engine_abi.h"
#include "host_objects.h"
#include <limits.h>

static struct {
    RwPluginRegistry *textures, *dictionaries;
    LibrwObjectStore *textureStore, *dictionaryStore;
    RwFreeList *texturePool, *dictionaryPool;
    RwLinkList dictionaryList, pooled;
    RwTexDictionary *current, *initial;
    RwTextureCallBackFind textureFindFunc;
    RwTextureCallBackRead textureReadFunc;
    RwTextureCallBackMipmapGeneration mipmapGenerationFunc;
    RwTextureCallBackMipmapName mipmapNameFunc;
    RwBool mipmapping, autoMipmapping, closing;
} textures;

static RwInt32 textureBlock = 128, texturePrealloc = 1, dictBlock = 5, dictPrealloc = 1;

TEXTURES_ABI void RwTextureSetFreeListCreateParams(RwInt32 count, RwInt32 blocks)
{
    textureBlock = count;
    texturePrealloc = blocks;
}

TEXTURES_ABI void RwTexDictionarySetFreeListCreateParams(RwInt32 count, RwInt32 blocks)
{
    dictBlock = count;
    dictPrealloc = blocks;
}

TEXTURES_ABI RwInt32 RwTextureGetPluginOffset(RwUInt32 id)
{
    return _rwPluginRegistryGetPluginOffset(LibrwRwTextureRegistry(), id);
}

TEXTURES_ABI RwBool RwTextureValidatePlugins(const RwTexture *texture) { return texture != NULL; }
TEXTURES_ABI RwBool RwTexDictionaryValidatePlugins(const RwTexDictionary *dict) { return dict != NULL; }

static void dropDictionary(void *object, void *unused) { RwTexDictionaryDestroy(object); }
static void dropTexture(void *object, void *unused)
{
    /* At engine stop all owners have stopped. Invoke the final destructor once. */
    RwTexture *texture = object;
    texture->refCount = 1;
    RwTextureDestroy(texture);
}

static void *closeTextures(void *instance, RwInt32 offset, RwInt32 size)
{
    textures.closing = TRUE;
    if (textures.initial) RwTexDictionaryDestroy(textures.initial);
    if (textures.dictionaryStore) LibrwObjectsClose(textures.dictionaryStore, dropDictionary);
    else if (textures.dictionaryPool) {
        while (!rwLinkListEmpty(&textures.dictionaryList)) {
            RwLLLink *link = rwLinkListGetFirstLLLink(&textures.dictionaryList);
            RwTexDictionaryDestroy(rwLLLinkGetData(link, RwTexDictionary, lInInstance));
        }
        RwFreeListDestroy(textures.dictionaryPool);
    }
    textures.dictionaries = NULL;
    if (textures.textureStore) LibrwObjectsClose(textures.textureStore, dropTexture);
    else if (textures.texturePool) {
        while (!rwLinkListEmpty(&textures.pooled)) {
            RwLLLink *link = rwLinkListGetFirstLLLink(&textures.pooled);
            dropTexture(link + 1, NULL);
        }
        RwFreeListDestroy(textures.texturePool);
    }
    memset(&textures, 0, sizeof(textures));
    return instance;
}

static void *openTextures(void *instance, RwInt32 offset, RwInt32 size)
{
    textures.textures = LibrwRwTextureRegistry();
    textures.dictionaries = LibrwRwTexDictionaryRegistry();
    RwInt32 t = textures.textures->sizeOfStruct, d = textures.dictionaries->sizeOfStruct;
    rwLinkListInitialize(&textures.dictionaryList);
    rwLinkListInitialize(&textures.pooled);
    if (t < (RwInt32)sizeof(RwTexture) || d < (RwInt32)sizeof(RwTexDictionary) ||
        t > INT_MAX - (RwInt32)sizeof(RwLLLink)) goto fail;
    if (LibrwUseObjectStores()) {
        textures.textureStore = LibrwObjectsOpen(LIBRW_TEXTURE, t);
        if (!textures.textureStore) goto fail;
        textures.dictionaryStore = LibrwObjectsOpen(LIBRW_TEXDICTIONARY, d);
        if (!textures.dictionaryStore) goto fail;
    } else {
        textures.texturePool = RwFreeListCreateAndPreallocateSpace(t + sizeof(RwLLLink), textureBlock,
            sizeof(void *), texturePrealloc, NULL, rwMEMHINTDUR_GLOBAL | rwID_TEXTURE);
        if (!textures.texturePool) goto fail;
        textures.dictionaryPool = RwFreeListCreateAndPreallocateSpace(d, dictBlock, sizeof(void *),
            dictPrealloc, NULL, rwMEMHINTDUR_GLOBAL | rwID_TEXDICTIONARY);
        if (!textures.dictionaryPool) goto fail;
    }
    textures.textureFindFunc = LibrwTextureFind;
    textures.textureReadFunc = LibrwReadTextureImages;
    textures.mipmapGenerationFunc = LibrwBuildMipmaps;
    textures.mipmapNameFunc = LibrwMipName;
    textures.initial = RwTexDictionaryCreate();
    if (!textures.initial) goto fail;
    textures.current = textures.initial;
    return instance;
fail:
    closeTextures(instance, offset, size);
    return NULL;
}

RwBool LibrwRegisterTextures(void)
{
    return RwEngineRegisterPlugin(0, rwID_TEXTUREMODULE, openTextures, closeTextures) >= 0;
}

static void releaseDictionary(RwTexDictionary *dict)
{
    if (textures.dictionaryStore) LibrwObjectFree(textures.dictionaryStore, dict);
    else RwFreeListFree(textures.dictionaryPool, dict);
}

/* Dictionary membership is optional. Track even standalone pooled textures. */
static RwTexture *allocateTexture(void)
{
    if (textures.textureStore) return LibrwObjectNew(textures.textureStore);
    RwLLLink *link = RwFreeListAlloc(textures.texturePool, rwMEMHINTDUR_EVENT | rwID_TEXTURE);
    if (!link) return NULL;
    rwLinkListAddLLLink(&textures.pooled, link);
    return (RwTexture *)(link + 1);
}

static void releaseTexture(RwTexture *texture)
{
    if (textures.textureStore) LibrwObjectFree(textures.textureStore, texture);
    else {
        RwLLLink *link = (RwLLLink *)texture - 1;
        rwLinkListRemoveLLLink(link);
        RwFreeListFree(textures.texturePool, link);
    }
}

TEXTURES_ABI RwTexture *RwTextureSetRaster(RwTexture *texture, RwRaster *raster)
{
    /* Assignment transfers no reference and does not destroy the old raster. */
    texture->raster = raster;
    return texture;
}

static void drainDictionary(RwTexDictionary *dict)
{
    if (textures.current == dict)
    {
        textures.current = NULL;
    }

    /* A material can keep a texture alive after its dictionary disappears. */
    while (!rwLinkListEmpty(&dict->texturesInDict)) {
        RwLLLink *link = rwLinkListGetFirstLLLink(&dict->texturesInDict);
        RwTexture *texture = rwLLLinkGetData(link, RwTexture, lInDictionary);
        RwTexDictionaryRemoveTexture(texture);
        RwTextureDestroy(texture);
    }
}

TEXTURES_ABI RwTexDictionary *RwTexDictionaryCreate(void)
{
    RwTexDictionary *dict;

    if (!textures.dictionaries || textures.closing) return NULL;
    dict = textures.dictionaryStore ? LibrwObjectNew(textures.dictionaryStore) :
        RwFreeListAlloc(textures.dictionaryPool, rwMEMHINTDUR_EVENT | rwID_TEXDICTIONARY);
    if (!dict)
    {
        return NULL;
    }

    rwObjectInitialize(dict, rwTEXDICTIONARY, 0);
    rwLinkListAddLLLink(&textures.dictionaryList, &dict->lInInstance);
    rwLinkListInitialize(&dict->texturesInDict);
    if (!LibrwRegistryInit(textures.dictionaries, dict)) {
        drainDictionary(dict);
        rwLinkListRemoveLLLink(&dict->lInInstance);
        releaseDictionary(dict);
        return NULL;
    }

    return dict;
}

TEXTURES_ABI RwBool RwTexDictionaryDestroy(RwTexDictionary *dict)
{
    if (!dict || !textures.dictionaries) return FALSE;
    if (textures.initial == dict) textures.initial = NULL;
    drainDictionary(dict);
    LibrwRegistryDestroy(textures.dictionaries, dict);

    rwLinkListRemoveLLLink(&dict->lInInstance);

    releaseDictionary(dict);

    return TRUE;
}

TEXTURES_ABI const RwTexDictionary *RwTexDictionaryForAllTextures(const RwTexDictionary *dict, RwTextureCallBack fpCallBack, void *pData)
{
    const RwLLLink *cur;
    const RwLLLink *end;

    end = rwLinkListGetTerminator(&dict->texturesInDict);
    cur = rwLinkListGetFirstLLLink(&dict->texturesInDict);

    while (cur != end)
    {
        const RwLLLink *next = rwLLLinkGetNext(cur);
        RwTexture *texture = rwLLLinkGetData(cur, RwTexture, lInDictionary);

        if (!fpCallBack(texture, pData))
        {
            break;
        }

        cur = next;
    }

    return dict;
}

TEXTURES_ABI RwBool RwTexDictionaryForAllTexDictionaries(RwTexDictionaryCallBack fpCallBack, void *pData)
{
    RwLLLink *cur;
    RwLLLink *end;

    if (!textures.dictionaries || !fpCallBack) return FALSE;
    end = rwLinkListGetTerminator(&textures.dictionaryList);
    cur = rwLinkListGetFirstLLLink(&textures.dictionaryList);

    while (cur != end)
    {
        RwLLLink *next = rwLLLinkGetNext(cur);
        RwTexDictionary *dict = rwLLLinkGetData(cur, RwTexDictionary, lInInstance);

        if (!fpCallBack(dict, pData))
        {
            break;
        }

        cur = next;
    }

    return TRUE;
}

/* The original also inlines it into TextureDefaultMipmapRead and TextureDefaultRead. It matches in this form, standalone
   and inlined. */
TEXTURES_ABI RwTexture *RwTextureCreate(RwRaster *raster)
{
    RwTexture *texture;

    if (!textures.textures || textures.closing) return NULL;
    texture = allocateTexture();
    if (texture)
    {
        texture->dict = NULL;
        texture->name[0] = '\0';
        texture->mask[0] = '\0';
        texture->raster = raster;
        /* refCount before filterAddressing, as libGTASA's rows have them (refCount's 1 at 1914:27, the pair's store
           at 1916:35), where Android's text swaps them; Android's order matches only the inlined copies */
        texture->refCount = 1;
        texture->filterAddressing = 0;
        RwTextureSetAddressing(texture, rwTEXTUREADDRESSWRAP);
        RwTextureSetFilterMode(texture, rwFILTERNEAREST);
        if (!LibrwRegistryInit(textures.textures, texture)) {
            RwTexDictionaryRemoveTexture(texture);
            releaseTexture(texture);
            return NULL;
        }
    }

    return texture;
}

TEXTURES_ABI RwBool RwTextureDestroy(RwTexture *texture)
{
    if (!texture || texture->refCount <= 0 || (texture->refCount == 1 && !textures.textures)) return FALSE;
    if (--texture->refCount == 0)
    {
        texture->refCount++;
        LibrwRegistryDestroy(textures.textures, texture);

        if (texture->dict)
        {
            rwLinkListRemoveLLLink(&texture->lInDictionary);
        }

        if (texture->raster)
        {
            RwRasterDestroy(texture->raster);
            texture->raster = NULL;
        }

        texture->refCount--;
        releaseTexture(texture);
    }

    return TRUE;
}

static RwTexture *setName(RwTexture *texture, RwChar *dest, const RwChar *src)
{
    if (!src) return NULL;
    size_t n = strnlen(src, rwTEXTUREBASENAMELENGTH);
    if (n == rwTEXTUREBASENAMELENGTH) {
        RwError error = {0, E_RW_STRING_TRUNCATION};
        RwErrorSet(&error);
        --n;
    }
    memmove(dest, src, n);
    memset(dest + n, 0, rwTEXTUREBASENAMELENGTH - n);
    return texture;
}

TEXTURES_ABI RwTexture *RwTextureSetName(RwTexture *texture, const RwChar *name)
{
    return texture ? setName(texture, texture->name, name) : NULL;
}

TEXTURES_ABI RwTexture *RwTextureSetMaskName(RwTexture *texture, const RwChar *name)
{
    return texture ? setName(texture, texture->mask, name) : NULL;
}

TEXTURES_ABI RwTexture *RwTexDictionaryAddTexture(RwTexDictionary *dict, RwTexture *texture)
{
    if (texture->dict)
    {
        rwLinkListRemoveLLLink(&texture->lInDictionary);
    }

    texture->dict = dict;
    rwLinkListAddLLLink(&dict->texturesInDict, &texture->lInDictionary);

    return texture;
}

TEXTURES_ABI RwTexture *RwTexDictionaryRemoveTexture(RwTexture *texture)
{
    if (texture->dict)
    {
        texture->dict = NULL;
        rwLinkListRemoveLLLink(&texture->lInDictionary);
    }

    return texture;
}

/* The last test returns TRUE or FALSE from an if, as the original branches on the compare (cmp cl, dl / je to the found
   return in its inlined copies); Android's return *cpA == *cpB, or a ?:, gives VC6's sete and a test (#1875) */
static RwBool StringCompare(const RwChar *cpA, const RwChar *cpB)
{
    while (*cpA && *cpB)
    {
        RwChar cA = *cpA;
        RwChar cB = *cpB;

        if ((cA >= 'a') && (cA <= 'z'))
        {
            cA = cA - 'a' + 'A';
        }

        if ((cB >= 'a') && (cB <= 'z'))
        {
            cB = cB - 'a' + 'A';
        }

        if (cA != cB)
        {
            return FALSE;
        }

        cpA++;
        cpB++;
    }

    if (*cpA == *cpB)
    {
        return TRUE;
    }

    return FALSE;
}

TEXTURES_ABI RwTexture *RwTexDictionaryFindNamedTexture(RwTexDictionary *dict, const RwChar *name)
{
    RwLLLink *cur, *end;

    cur = rwLinkListGetFirstLLLink(&dict->texturesInDict);
    end = rwLinkListGetTerminator(&dict->texturesInDict);

    while (cur != end)
    {
        /* the texture in a local: the original works it out first (lea eax, [ebx - 8]), returns it and takes the name
           from it (lea ecx, [eax + 10h]), where Android's rwLLLinkGetData(...)->name in the call and again in the
           return gives VC6's lea ecx, [ebx + 8] (#1875) */
        RwTexture *texture = rwLLLinkGetData(cur, RwTexture, lInDictionary);

        /* PC tests the name's address (Android doesn't) */
        if (StringCompare(texture->name, name))
        {
            return texture;
        }

        cur = rwLLLinkGetNext(cur);
    }

    return NULL;
}

TEXTURES_ABI RwTexDictionary *RwTexDictionarySetCurrent(RwTexDictionary *dict)
{
    textures.current = dict;

    return dict;
}

TEXTURES_ABI RwTexDictionary *RwTexDictionaryGetCurrent(void)
{
    return textures.current;
}


TEXTURES_ABI RwTexture *LibrwTextureFind(const RwChar *name)
{
    RwTexDictionary *dict;
    RwTexture *result;

    if (!textures.dictionaries || !name) return NULL;
    dict = textures.current;
    if (dict)
    {
        result = RwTexDictionaryFindNamedTexture(dict, name);
        return result;
    }
    else
    {
        RwLLLink *end, *cur;

        end = rwLinkListGetTerminator(&textures.dictionaryList);
        cur = rwLinkListGetFirstLLLink(&textures.dictionaryList);

        while (cur != end)
        {
            dict = rwLLLinkGetData(cur, RwTexDictionary, lInInstance);

            result = RwTexDictionaryFindNamedTexture(dict, name);
            if (result)
            {
                return result;
            }

            cur = rwLLLinkGetNext(cur);
        }
    }

    return NULL;
}

TEXTURES_ABI RwBool RwTextureGenerateMipmapName(RwChar *name, RwChar *mask, RwUInt8 level, RwInt32 format)
{
    return textures.mipmapNameFunc && textures.mipmapNameFunc(name, mask, level, format);
}

TEXTURES_ABI RwBool RwTextureRasterGenerateMipmaps(RwRaster *raster, RwImage *image)
{
    return raster && textures.mipmapGenerationFunc && textures.mipmapGenerationFunc(raster, image);
}

TEXTURES_ABI RwBool RwTextureSetFindCallBack(RwTextureCallBackFind fpCallBack)
{
    textures.textureFindFunc = fpCallBack;

    return TRUE;
}

TEXTURES_ABI RwTextureCallBackFind RwTextureGetFindCallBack(void)
{
    return textures.textureFindFunc;
}

TEXTURES_ABI RwBool RwTextureSetReadCallBack(RwTextureCallBackRead fpCallBack)
{
    textures.textureReadFunc = fpCallBack;

    return TRUE;
}

TEXTURES_ABI RwTextureCallBackRead RwTextureGetReadCallBack(void)
{
    return textures.textureReadFunc;
}

TEXTURES_ABI RwBool RwTextureSetMipmapping(RwBool enable)
{
    textures.mipmapping = enable;

    return TRUE;
}

TEXTURES_ABI RwBool RwTextureGetMipmapping(void)
{
    return textures.mipmapping;
}

TEXTURES_ABI RwBool RwTextureSetAutoMipmapping(RwBool enable)
{
    textures.autoMipmapping = enable;

    return TRUE;
}

TEXTURES_ABI RwBool RwTextureGetAutoMipmapping(void)
{
    return textures.autoMipmapping;
}

TEXTURES_ABI RwBool _rwTextureSetAutoMipMapState(RwBool enable)
{
    RwTextureSetMipmapping(enable);
    RwTextureSetAutoMipmapping(enable);

    return TRUE;
}

TEXTURES_ABI RwBool _rwTextureGetAutoMipMapState(void)
{
    return textures.autoMipmapping;
}

TEXTURES_ABI RwTexture *RwTextureRead(const RwChar *name, const RwChar *maskName)
{
    RwTexture *texture;

    if (!name || !textures.textures || textures.closing) return NULL;
    texture = textures.textureFindFunc ? textures.textureFindFunc(name) : NULL;
    if (texture)
    {
        if (texture->refCount <= 0 || texture->refCount == INT_MAX) return NULL;
        texture->refCount++;
    }
    else
    {
        texture = textures.textureReadFunc ? textures.textureReadFunc(name, maskName) : NULL;
        if (!texture)
        {
            RwError error = {0, E_RW_READTEXMASK};
            RwErrorSet(&error);

            return NULL;
        }

        if (textures.current)
        {
            RwTexDictionaryAddTexture(textures.current, texture);
        }
    }

    return texture;
}

TEXTURES_ABI RwBool RwTextureSetMipmapGenerationCallBack(RwTextureCallBackMipmapGeneration callback)
{
    textures.mipmapGenerationFunc = callback;

    return TRUE;
}

TEXTURES_ABI RwTextureCallBackMipmapGeneration RwTextureGetMipmapGenerationCallBack(void)
{
    return textures.mipmapGenerationFunc;
}

TEXTURES_ABI RwBool RwTextureSetMipmapNameCallBack(RwTextureCallBackMipmapName callback)
{
    textures.mipmapNameFunc = callback;

    return TRUE;
}

TEXTURES_ABI RwTextureCallBackMipmapName RwTextureGetMipmapNameCallBack(void)
{
    return textures.mipmapNameFunc;
}

/* Texture names are padded strings. A malformed name must never overwrite
 * the second name, nor consume the next chunk as part of this one. */
static RwBool textureName(RwStream *s, RwChar out[128])
{
    RwChunkHeaderInfo h;
    while (RwStreamReadChunkHeaderInfo(s, &h)) {
        if (h.version < rwLIBRARYBASEVERSION || h.version > rwLIBRARYCURRENTVERSION) return FALSE;
        if (h.type != rwID_STRING && h.type != rwID_UNICODESTRING) {
            if (!RwStreamSkip(s, h.length)) return FALSE;
            continue;
        }
        RwUInt8 data[256];
        unsigned step = h.type == rwID_STRING ? 1 : 2;
        if (h.length > 128 * step || h.length % step || RwStreamRead(s, data, h.length) != h.length)
            return FALSE;
        for (unsigned i = 0; i < h.length; i += step) {
            out[i / step] = (RwChar)data[i];
            if (!data[i] && (step == 1 || !data[i+1])) return TRUE;
        }
        return FALSE;
    }
    return FALSE;
}

TEXTURES_ABI RwTexture *RwTextureStreamRead(RwStream *s)
{
    RwUInt32 bytes, version, word = 0;
    RwChar name[128], mask[128];
    if (!s || !textures.textures || !RwStreamFindChunk(s, rwID_STRUCT, &bytes, &version) ||
        version < rwLIBRARYBASEVERSION || version > rwLIBRARYCURRENTVERSION ||
        (bytes != 2 && bytes != sizeof(word)) || RwStreamRead(s, &word, bytes) != bytes ||
        !textureName(s, name) || !textureName(s, mask)) return NULL;
    if (!(word & rwTEXTUREADDRESSINGVMASK)) word |= (word & rwTEXTUREADDRESSINGUMASK) << 4;
    const unsigned filter = word & rwTEXTUREFILTERMODEMASK;
    const RwBool mip = filter >= rwFILTERMIPNEAREST && filter <= rwFILTERLINEARMIPLINEAR;
    const RwBool oldMip = RwTextureGetMipmapping(), oldAuto = RwTextureGetAutoMipmapping();
    RwTextureSetMipmapping(mip);
    RwTextureSetAutoMipmapping(mip && !((word >> 16) & rwTEXTURESTREAMFLAGSUSERMIPMAPS));
    RwTexture *texture = RwTextureRead(name, mask);
    RwTextureSetMipmapping(oldMip);
    RwTextureSetAutoMipmapping(oldAuto);
    if (!texture) {
        _rwPluginRegistrySkipDataChunks(textures.textures, s);
        return NULL;
    }
    if (texture->refCount == 1)
        texture->filterAddressing = word & (rwTEXTUREFILTERMODEMASK | rwTEXTUREADDRESSINGMASK);
    if (_rwPluginRegistryReadDataChunks(textures.textures, s, texture)) return texture;
    RwTextureDestroy(texture);
    return NULL;
}
