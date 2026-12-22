// Textures and their dictionaries: rw::Texture and rw::TexDictionary.
#include "native.h"
#include <cstring>

NATIVE RwTexture *RwTextureCreate(RwRaster *raster) { return game(rw::Texture::create(lib(raster))); }
NATIVE RwBool RwTextureDestroy(RwTexture *t)
{
    lib(t)->destroy();
    return TRUE;
}
NATIVE RwTexture *RwTextureSetRaster(RwTexture *t, RwRaster *raster)
{
    t->raster = raster;
    return t;
}
static RwTexture *name(RwTexture *t, RwChar *to, const RwChar *from)
{
    memset(to, 0, rwTEXTUREBASENAMELENGTH);
    strncpy(to, from, rwTEXTUREBASENAMELENGTH - 1);
    return t;
}
NATIVE RwTexture *RwTextureSetName(RwTexture *t, const RwChar *s) { return name(t, t->name, s); }
NATIVE RwTexture *RwTextureSetMaskName(RwTexture *t, const RwChar *s) { return name(t, t->mask, s); }
NATIVE RwTexture *RwTextureRead(const RwChar *name, const RwChar *mask) { return game(rw::Texture::read(name, mask)); }
NATIVE RwTexture *RwTextureStreamRead(RwStream *s) { return game(rw::Texture::streamRead(lib(s))); }
NATIVE RwUInt32 RwTextureStreamGetSize(const RwTexture *t) { return const_cast<rw::Texture *>(lib(t))->streamGetSize(); }
NATIVE const RwTexture *RwTextureStreamWrite(const RwTexture *t, RwStream *s)
{
    return const_cast<rw::Texture *>(lib(t))->streamWrite(lib(s)) ? t : NULL;
}

NATIVE RwBool RwTextureSetFindCallBack(RwTextureCallBackFind cb)
{
    rw::Texture::findCB = reinterpret_cast<rw::Texture *(*)(const char *)>(cb);
    return TRUE;
}
NATIVE RwTextureCallBackFind RwTextureGetFindCallBack(void)
{
    return reinterpret_cast<RwTextureCallBackFind>(rw::Texture::findCB);
}
NATIVE RwBool RwTextureSetReadCallBack(RwTextureCallBackRead cb)
{
    rw::Texture::readCB = reinterpret_cast<rw::Texture *(*)(const char *, const char *)>(cb);
    return TRUE;
}
NATIVE RwBool RwTextureSetMipmapping(RwBool on)
{
    rw::Texture::setMipmapping(on);
    return TRUE;
}
NATIVE RwBool RwTextureSetAutoMipmapping(RwBool on)
{
    rw::Texture::setAutoMipmapping(on);
    return TRUE;
}

NATIVE RwTexDictionary *RwTexDictionaryCreate(void) { return game(rw::TexDictionary::create()); }
NATIVE RwBool RwTexDictionaryDestroy(RwTexDictionary *d)
{
    lib(d)->destroy();
    return TRUE;
}
NATIVE RwTexture *RwTexDictionaryAddTexture(RwTexDictionary *d, RwTexture *t)
{
    lib(d)->addFront(lib(t));
    return t;
}
NATIVE RwTexture *RwTexDictionaryRemoveTexture(RwTexture *t)
{
    if (t->dict) lib(t->dict)->remove(lib(t));
    return t;
}
NATIVE RwTexture *RwTexDictionaryFindNamedTexture(RwTexDictionary *d, const RwChar *name) { return game(lib(d)->find(name)); }
NATIVE const RwTexDictionary *RwTexDictionaryForAllTextures(const RwTexDictionary *d, RwTextureCallBack visit, void *data)
{
    FORLIST(link, const_cast<rw::TexDictionary *>(lib(d))->textures)
        if (!visit(game(rw::Texture::fromDict(link)), data)) break;
    return d;
}
NATIVE RwTexDictionary *RwTexDictionaryGetCurrent(void) { return game(rw::TexDictionary::getCurrent()); }
NATIVE RwTexDictionary *RwTexDictionarySetCurrent(RwTexDictionary *d)
{
    rw::TexDictionary::setCurrent(lib(d));
    return d;
}
