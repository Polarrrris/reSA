#include "object_abi.h"
#include "materials_abi.h"
#include "registry.h"
#include <stddef.h>
#include <limits.h>
#include "engine_abi.h"

/* Export the game ABI directly from the CPU reader. Only the payload layout
 * is shared with the host; these are never native rw::Material instances. */
#define GAME_ABI __attribute__((visibility("default")))
/* Free-list enumeration cannot see direct allocations in NOFREELISTS mode.
 * Track both non-store modes identically and re-read the head after callbacks. */
void *LibrwPayloadOpen(LibrwPayloadPool *p, void *instance, RwInt32 offset, RwInt32 size,
                       LibrwObjectKind kind, RwInt32 bytes, RwInt32 block, RwInt32 prealloc, RwUInt32 id)
{
    if (!instance || offset < 0 || size != sizeof(RwFreeList *) || p->store || p->pool ||
        bytes <= 0 || bytes > INT_MAX - (int)sizeof(RwLLLink)) return NULL;
    if (LibrwUseObjectStores()) {
        p->store = LibrwObjectsOpen(kind, bytes);
        if (!p->store) return NULL;
    } else {
        p->pool = RwFreeListCreateAndPreallocateSpace(bytes + sizeof(RwLLLink), block, sizeof(void *),
                                                      prealloc, NULL, rwMEMHINTDUR_GLOBAL | id);
        if (!p->pool) return NULL;
        rwLinkListInitialize(&p->live);
    }
    *RWPLUGINOFFSET(RwFreeList *, instance, offset) = p->pool;
    return instance;
}

void *LibrwPayloadNew(LibrwPayloadPool *p, RwUInt32 id)
{
    if (p->closing) return NULL;
    if (p->store) return LibrwObjectNew(p->store);
    if (!p->pool) return NULL;
    RwLLLink *link = RwFreeListAlloc(p->pool, rwMEMHINTDUR_EVENT | id);
    if (!link) return NULL;
    rwLinkListAddLLLink(&p->live, link);
    return link + 1;
}

void LibrwPayloadFree(LibrwPayloadPool *p, void *object)
{
    if (p->store) LibrwObjectFree(p->store, object);
    else {
        RwLLLink *link = (RwLLLink *)object - 1;
        rwLinkListRemoveLLLink(link);
        RwFreeListFree(p->pool, link);
    }
}

void *LibrwPayloadClose(LibrwPayloadPool *p, void *instance, RwInt32 offset, LibrwObjectCleanup cleanup)
{
    p->closing = TRUE;
    if (p->store) LibrwObjectsClose(p->store, cleanup);
    else if (p->pool) {
        while (!rwLinkListEmpty(&p->live)) {
            void *object = rwLinkListGetFirstLLLink(&p->live) + 1;
            if (cleanup) cleanup(object, NULL);
            else LibrwPayloadFree(p, object);
        }
        RwFreeListDestroy(p->pool);
    }
    *RWPLUGINOFFSET(RwFreeList *, instance, offset) = NULL;
    *p = (LibrwPayloadPool){0};
    return instance;
}

static LibrwPayloadPool materials;
static RwInt32 blockSize = 256, preallocate = 1;
GAME_ABI void RpMaterialSetFreeListCreateParams(RwInt32 block, RwInt32 count)
{
    blockSize = block;
    preallocate = count;
}

GAME_ABI void *_rpMaterialOpen(void *instance, RwInt32 offset, RwInt32 size)
{
    return LibrwPayloadOpen(&materials, instance, offset, size, LIBRW_MATERIAL,
                            LibrwMaterialRegistry()->sizeOfStruct, blockSize, preallocate, rwID_MATERIAL);
}

GAME_ABI void *_rpMaterialClose(void *instance, RwInt32 offset, RwInt32 size)
{
    /* Owners drop references before MatFX closes. Never invoke material
     * plugin destructors after the plugin modules have been torn down. */
    return LibrwPayloadClose(&materials, instance, offset, NULL);
}

GAME_ABI RpMaterial *RpMaterialSetTexture(RpMaterial *material, RwTexture *texture)
{
    /* Acquire first, including when the material holds the last reference. */
    if (texture) ++texture->refCount;
    if (material->texture) RwTextureDestroy(material->texture);
    material->texture = texture;
    return material;
}

GAME_ABI RpMaterial *RpMaterialCreate(void)
{
    RpMaterial *m = LibrwPayloadNew(&materials, rwID_MATERIAL);
    if (!m) return NULL;
    *m = (RpMaterial){.color = {255, 255, 255, 255}, .surfaceProps = *LibrwMaterialDefaultSurface(), .refCount = 1};
    if (!LibrwRegistryInit(LibrwMaterialRegistry(), m)) {
        /* Init already unwound the constructed prefix. Do not run it twice. */
        RpMaterialSetTexture(m, NULL);
        LibrwPayloadFree(&materials, m);
        return NULL;
    }
    return m;
}

GAME_ABI RpMaterial *RpMaterialClone(RpMaterial *source)
{
    RpMaterial *copy = RpMaterialCreate();
    if (!copy) return NULL;
    RpMaterialSetTexture(copy, source->texture);
    copy->color = source->color;
    copy->pipeline = source->pipeline;
    copy->surfaceProps = source->surfaceProps;
    LibrwRegistryCopy(LibrwMaterialRegistry(), copy, source);
    return copy;
}

GAME_ABI RwBool RpMaterialDestroy(RpMaterial *material)
{
    if (material->refCount == 1) {
        LibrwRegistryDestroy(LibrwMaterialRegistry(), material);
        RpMaterialSetTexture(material, NULL);
        LibrwPayloadFree(&materials, material);
    } else {
        --material->refCount;
    }
    return TRUE;
}

/* The host embeds one intrusive link in each atomic. Keep head insertion
 * and the sentinel ABI: game callbacks can detach or destroy their argument. */
GAME_ABI RpClump *RpClumpAddAtomic(RpClump *clump, RpAtomic *atomic)
{
    rwLinkListAddLLLink(&clump->atomicList, &atomic->inClumpLink);
    atomic->clump = clump;
    return clump;
}

GAME_ABI RpClump *RpClumpRemoveAtomic(RpClump *clump, RpAtomic *atomic)
{
    rwLinkListRemoveLLLink(&atomic->inClumpLink);
    atomic->clump = NULL;
    return clump;
}

GAME_ABI RpClump *RpClumpForAllAtomics(RpClump *clump, RpAtomicCallBack visit, void *data)
{
    RwLLLink *end = &clump->atomicList.link;
    for (RwLLLink *link = end->next; link != end;) {
        RpAtomic *atomic = rwLLLinkGetData(link, RpAtomic, inClumpLink);
        link = link->next;
        if (!visit(atomic, data)) break;
    }
    return clump;
}

GAME_ABI RwInt32 RpClumpGetNumAtomics(RpClump *clump)
{
    const RwLLLink *end = &clump->atomicList.link;
    RwInt32 count = 0;
    for (const RwLLLink *link = end->next; link != end; link = link->next) ++count;
    return count;
}
