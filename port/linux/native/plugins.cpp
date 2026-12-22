// Plugin registration: every RwPluginRegistry is a rw::PluginList, so the game's plugins sit in librw's own lists and
// librw constructs, copies, reads and destroys their data with the object.
#include "native.h"
#include "../librw/registry.h"
#include <cstddef>
#include <cstring>

static_assert(sizeof(RwPluginRegistry) == sizeof(rw::PluginList) && sizeof(RwPluginRegEntry) == sizeof(rw::Plugin) &&
              offsetof(RwPluginRegistry, entries) == offsetof(rw::PluginList, plugins) &&
              offsetof(RwPluginRegEntry, constructCB) == offsetof(rw::Plugin, constructor) &&
              offsetof(RwPluginRegEntry, readCB) == offsetof(rw::Plugin, read) &&
              offsetof(RwPluginRegEntry, alwaysCB) == offsetof(rw::Plugin, alwaysCallback) &&
              offsetof(RwPluginRegEntry, inRegistry) == offsetof(rw::Plugin, inParentList), "rw::Plugin");

template<class PC> static void size(rw::PluginList &list)
{
    if (list.plugins.isEmpty()) list.size = list.defaultSize = sizeof(PC);
}
void native::sizeObjects()
{
    size<RwGlobals>(rw::Engine::s_plglist);
    size<RwFrame>(rw::Frame::s_plglist);
    size<RwRaster>(rw::Raster::s_plglist);
    size<RwTexture>(rw::Texture::s_plglist);
    size<RwTexDictionary>(rw::TexDictionary::s_plglist);
    size<RwCamera>(rw::Camera::s_plglist);
    size<RpMaterial>(rw::Material::s_plglist);
    size<RpGeometry>(rw::Geometry::s_plglist);
    size<RpAtomic>(rw::Atomic::s_plglist);
    size<RpClump>(rw::Clump::s_plglist);
    size<RpLight>(rw::Light::s_plglist);
    size<RpWorld>(rw::World::s_plglist);
}

NATIVE RwPluginRegEntry *LibrwFirstEntry(const RwPluginRegistry *reg)
{
    const RwLLLink *first = reg->entries.link.next; // NULL in a list no plugin was added to yet.
    return first && first != &reg->entries.link ? rwLLLinkGetData(first, RwPluginRegEntry, inRegistry) : NULL;
}
NATIVE RwPluginRegEntry *LibrwNextEntry(const RwPluginRegEntry *entry)
{
    const RwLLLink *next = entry->inRegistry.next;
    return next != &entry->parentRegistry->entries.link ? rwLLLinkGetData(next, RwPluginRegEntry, inRegistry) : NULL;
}
NATIVE RwPluginRegEntry *LibrwRegistryFind(const RwPluginRegistry *reg, RwUInt32 id)
{
    for (RwPluginRegEntry *e = LibrwFirstEntry(reg); e; e = LibrwNextEntry(e))
        if (e->pluginID == id) return e;
    return NULL;
}

NATIVE RwInt32 _rwPluginRegistryAddPlugin(RwPluginRegistry *reg, RwInt32 bytes, RwUInt32 id,
                                          RwPluginObjectConstructor construct, RwPluginObjectDestructor destruct,
                                          RwPluginObjectCopy copy)
{
    const RwPluginRegEntry *existing = LibrwRegistryFind(reg, id);
    if (rw::Engine::state != rw::Engine::Initialized || bytes < 0 || existing) {
        native::error(E_RW_PLUGININIT);
        return existing ? existing->offset : -1;
    }
    if (!reg->entries.link.next) rwLinkListInitialize(&reg->entries);
    return lib(reg)->registerPlugin(bytes, id, construct, destruct, reinterpret_cast<rw::CopyConstructor>(copy));
}
NATIVE RwInt32 _rwPluginRegistryAddPluginStream(RwPluginRegistry *reg, RwUInt32 id, RwPluginDataChunkReadCallBack read,
                                                RwPluginDataChunkWriteCallBack write,
                                                RwPluginDataChunkGetSizeCallBack size)
{
    RwPluginRegEntry *e = LibrwRegistryFind(reg, id);
    if (!e) return -1;
    e->readCB = read;
    e->writeCB = write;
    e->getSizeCB = size;
    return e->offset;
}
NATIVE RwInt32 _rwPluginRegistryAddPlgnStrmlwysCB(RwPluginRegistry *reg, RwUInt32 id, RwPluginDataChunkAlwaysCallBack cb)
{
    RwPluginRegEntry *e = LibrwRegistryFind(reg, id);
    if (e) e->alwaysCB = cb;
    return e ? e->offset : -1;
}
NATIVE RwInt32 _rwPluginRegistryAddPlgnStrmRightsCB(RwPluginRegistry *reg, RwUInt32 id, RwPluginDataChunkRightsCallBack cb)
{
    RwPluginRegEntry *e = LibrwRegistryFind(reg, id);
    if (e) e->rightsCB = cb;
    return e ? e->offset : -1;
}

NATIVE const RwPluginRegistry *_rwPluginRegistryReadDataChunks(const RwPluginRegistry *reg, RwStream *s, void *object)
{
    return const_cast<rw::PluginList *>(lib(reg))->streamRead(lib(s), object) ? reg : NULL;
}
NATIVE const RwPluginRegistry *_rwPluginRegistrySkipDataChunks(const RwPluginRegistry *reg, RwStream *s)
{
    RwUInt32 length;
    return RwStreamFindChunk(s, rwID_EXTENSION, &length, NULL) && RwStreamSkip(s, length) ? reg : NULL;
}
NATIVE RwInt32 _rwPluginRegistryGetSize(const RwPluginRegistry *reg, const void *object)
{
    return const_cast<rw::PluginList *>(lib(reg))->streamGetSize(const_cast<void *>(object));
}
NATIVE const RwPluginRegistry *_rwPluginRegistryWriteDataChunks(const RwPluginRegistry *reg, RwStream *s, const void *object)
{
    const_cast<rw::PluginList *>(lib(reg))->streamWrite(lib(s), const_cast<void *>(object));
    return reg;
}

NATIVE const RwPluginRegistry *_rwPluginRegistryInvokeRights(const RwPluginRegistry *reg, RwUInt32 id, void *object,
                                                             RwUInt32 extra)
{
    const RwPluginRegEntry *e = LibrwRegistryFind(reg, id);
    return e && e->rightsCB && e->rightsCB(object, e->offset, e->size, extra) ? reg : NULL;
}
NATIVE RwInt32 _rwPluginRegistryGetPluginOffset(const RwPluginRegistry *reg, RwUInt32 id)
{
    const RwPluginRegEntry *e = LibrwRegistryFind(reg, id);
    return e ? e->offset : -1;
}

// What the C modules still call.
NATIVE RwBool LibrwRegistryInit(const RwPluginRegistry *reg, void *object)
{
    for (RwPluginRegEntry *e = LibrwFirstEntry(reg); e; e = LibrwNextEntry(e)) e->constructCB(object, e->offset, e->size);
    return TRUE;
}
NATIVE void LibrwRegistryDestroy(const RwPluginRegistry *reg, void *object)
{
    if (LibrwFirstEntry(reg)) const_cast<rw::PluginList *>(lib(reg))->destruct(object);
}
NATIVE void LibrwRegistryCopy(const RwPluginRegistry *reg, void *dst, const void *src)
{
    for (RwPluginRegEntry *e = LibrwFirstEntry(reg); e; e = LibrwNextEntry(e)) e->copyCB(dst, src, e->offset, e->size);
}
NATIVE RwBool LibrwRegistryReadMemory(const RwPluginRegistry *reg, RwStream *s, RwUInt32 bytes, void *object)
{
    // The caller has read the extension's header: step back over it for librw.
    if (s->type != rwSTREAMMEMORY || s->Type.memory.position < rwCHUNKHEADERSIZE ||
        bytes > s->Type.memory.nSize - s->Type.memory.position) return FALSE;
    s->Type.memory.position -= rwCHUNKHEADERSIZE;
    return _rwPluginRegistryReadDataChunks(reg, s, object) != NULL;
}
NATIVE RwBool LibrwRegistrySkipMemory(RwStream *s, RwUInt32 bytes) { return RwStreamSkip(s, bytes) != NULL; }

#define REGISTRY(name, theirs) \
    NATIVE RwPluginRegistry *name(void) { return game(&rw::theirs::s_plglist); }
REGISTRY(LibrwRwFrameRegistry, Frame)
REGISTRY(LibrwRwTextureRegistry, Texture)
REGISTRY(LibrwRwTexDictionaryRegistry, TexDictionary)
REGISTRY(LibrwRpGeometryRegistry, Geometry)
REGISTRY(LibrwRpAtomicRegistry, Atomic)
REGISTRY(LibrwRpClumpRegistry, Clump)
REGISTRY(LibrwMaterialRegistry, Material)
REGISTRY(LibrwRwRasterRegistry, Raster)
REGISTRY(LibrwLightRegistry, Light)
REGISTRY(LibrwCameraRegistry, Camera)

NATIVE RwPluginRegEntry *_rpGeometryGetTKListFirstRegEntry(void) { return LibrwFirstEntry(LibrwRpGeometryRegistry()); }

#define PLUGINS(type, registry) \
    NATIVE RwInt32 type##RegisterPlugin(RwInt32 bytes, RwUInt32 id, RwPluginObjectConstructor construct, \
                                        RwPluginObjectDestructor destruct, RwPluginObjectCopy copy) \
    { \
        return _rwPluginRegistryAddPlugin(registry(), bytes, id, construct, destruct, copy); \
    } \
    NATIVE RwInt32 type##GetPluginOffset(RwUInt32 id) \
    { \
        const RwPluginRegEntry *e = LibrwRegistryFind(registry(), id); \
        return e ? e->offset : -1; \
    }
#define STREAMED(type, registry) \
    PLUGINS(type, registry) \
    NATIVE RwInt32 type##RegisterPluginStream(RwUInt32 id, RwPluginDataChunkReadCallBack read, \
                                              RwPluginDataChunkWriteCallBack write, RwPluginDataChunkGetSizeCallBack size) \
    { \
        return _rwPluginRegistryAddPluginStream(registry(), id, read, write, size); \
    }
STREAMED(RwFrame, LibrwRwFrameRegistry)
STREAMED(RwTexture, LibrwRwTextureRegistry)
STREAMED(RwTexDictionary, LibrwRwTexDictionaryRegistry)
STREAMED(RpGeometry, LibrwRpGeometryRegistry)
STREAMED(RpAtomic, LibrwRpAtomicRegistry)
STREAMED(RpClump, LibrwRpClumpRegistry)
STREAMED(RpMaterial, LibrwMaterialRegistry)
STREAMED(RpLight, LibrwLightRegistry)
STREAMED(RwCamera, LibrwCameraRegistry)
PLUGINS(RwRaster, LibrwRwRasterRegistry)
