#include "graph_abi.h"
#include "registry.h"
#include "engine_abi.h"
#include "framelist_abi.h"
#include <limits.h>
#include "RenderWare/src/baframe.h"
#include <stddef.h>

static LibrwFrameHost frames;
enum { hierarchy = rwFRAMEPRIVATEHIERARCHYSYNCLTM | rwFRAMEPRIVATEHIERARCHYSYNCOBJ,
       subtree = rwFRAMEPRIVATESUBTREESYNCLTM | rwFRAMEPRIVATESUBTREESYNCOBJ };

void LibrwBindFrames(const LibrwFrameHost *host)
{
    frames = host ? *host : (LibrwFrameHost){0};
}

static RwInt32 frameCount = 50, frameBlocks = 1;
static RwFreeList *framePool;
static RwLinkList pooledFrames;
static LibrwFrameImport importFrame;
static RwBool closing;

GRAPH_ABI void RwFrameSetFreeListCreateParams(RwInt32 count, RwInt32 blocks)
{
    frameCount = count;
    frameBlocks = blocks;
}

/* Keep list links outside plugin-expanded frame bytes. In direct malloc
 * mode the pool does not track outstanding payloads for us. */
static RwFrame *newPooledFrame(void)
{
    RwLLLink *link = RwFreeListAlloc(framePool, rwMEMHINTDUR_EVENT | rwID_FRAMELIST);
    if (!link) return NULL;
    rwLinkListAddLLLink(&pooledFrames, link);
    return (RwFrame *)(link + 1);
}
static void freePooledFrame(RwFrame *frame)
{
    RwLLLink *link = (RwLLLink *)frame - 1;
    rwLinkListRemoveLLLink(link);
    RwFreeListFree(framePool, link);
}
static void *openFrames(void *instance, RwInt32 offset, RwInt32 size)
{
    RwPluginRegistry *plugins = LibrwRwFrameRegistry();
    RwInt32 bytes = plugins->sizeOfStruct;
    if (bytes < (RwInt32)sizeof(RwFrame) || bytes > INT_MAX - (RwInt32)sizeof(RwLLLink)) return NULL;
    LibrwObjectStore *store = NULL;
    if (LibrwUseObjectStores()) {
        store = LibrwObjectsOpen(LIBRW_FRAME, bytes);
        if (!store) return NULL;
    } else {
        framePool = RwFreeListCreateAndPreallocateSpace(bytes + sizeof(RwLLLink), frameCount, sizeof(void *),
                                                      frameBlocks, NULL, rwMEMHINTDUR_GLOBAL | rwID_FRAMELIST);
        if (!framePool) return NULL;
        rwLinkListInitialize(&pooledFrames);
    }
    rwLinkListInitialize(&RWSRCGLOBAL(dirtyFrameList));
    frames = (LibrwFrameHost){plugins, store, newPooledFrame, freePooledFrame, &RWSRCGLOBAL(dirtyFrameList)};
    LibrwFrameListsOpen(importFrame);
    return instance;
}
static void destroyFrame(void *frame, void *unused) { RwFrameDestroy(frame); }
static void *closeFrames(void *instance, RwInt32 offset, RwInt32 size)
{
    closing = TRUE;
    if (frames.store) LibrwObjectsClose(frames.store, destroyFrame);
    else {
        while (!rwLinkListEmpty(&pooledFrames)) {
            RwLLLink *head = rwLinkListGetFirstLLLink(&pooledFrames);
            RwFrameDestroy((RwFrame *)(head + 1));
        }
        RwFreeListDestroy(framePool);
        framePool = NULL;
    }
    LibrwFrameListsClose();
    LibrwBindFrames(NULL);
    closing = FALSE;
    return instance;
}
RwBool LibrwRegisterFrames(LibrwFrameImport import)
{
    if (RwEngineRegisterPlugin(0, rwID_FRAMEMODULE, openFrames, closeFrames) < 0) return FALSE;
    importFrame = import;
    return TRUE;
}

GRAPH_ABI RwInt32 RwFrameGetPluginOffset(RwUInt32 id)
{
    return _rwPluginRegistryGetPluginOffset(LibrwRwFrameRegistry(), id);
}
GRAPH_ABI RwInt32 _rwFrameSetStaticPluginsSize(RwInt32 size)
{
    return size >= 0 && size <= INT_MAX - 3 &&
           _rwPluginRegistrySetStaticPluginsSize(LibrwRwFrameRegistry(), (size + 3) & ~3);
}
GRAPH_ABI RwInt32 RwFrameCount(RwFrame *frame)
{
    RwInt32 count = 1;
    for (RwFrame *child = frame->child; child; child = child->next) count += RwFrameCount(child);
    return count;
}
GRAPH_ABI RwFrame *(RwFrameGetRoot)(const RwFrame *frame) { return frame->root; }
GRAPH_ABI RwBool RwFrameValidatePlugins(const RwFrame *frame) { return frame != NULL; }

static RwFrame *allocateFrame(void)
{
    if (!frames.plugins || closing) return NULL;
    return frames.store ? LibrwObjectNew(frames.store) : frames.allocate();
}

static void releaseFrame(RwFrame *frame)
{
    if (frame->object.privateFlags & rwFRAMEPRIVATESTATIC) return;
    if (frames.store) LibrwObjectFree(frames.store, frame);
    else frames.release(frame);
}

static RwBool initialize(RwFrame *frame)
{
    if (!frames.plugins || closing) return FALSE;
    *frame = (RwFrame){.root = frame};
    rwObjectInitialize(frame, rwFRAME, 0);
    rwLinkListInitialize(&frame->objectList);
    rwMatrixInitializeIdentity(&frame->modelling, rwMATRIXTYPEORTHONORMAL);
    frame->ltm = frame->modelling;
    return LibrwRegistryInit(frames.plugins, frame);
}

GRAPH_ABI void _rwFrameInit(RwFrame *frame) { (void)initialize(frame); }

GRAPH_ABI RwBool RwFrameInit(RwFrame *frame)
{
    if (!initialize(frame)) return FALSE;
    frame->object.privateFlags |= rwFRAMEPRIVATESTATIC;
    return TRUE;
}

GRAPH_ABI RwFrame *RwFrameCreate(void)
{
    RwFrame *frame = allocateFrame();
    if (frame && !initialize(frame)) {
        releaseFrame(frame);
        return NULL;
    }
    return frame;
}

GRAPH_ABI RwBool RwFrameDirty(const RwFrame *frame)
{
    return frame->root->object.privateFlags & hierarchy;
}

GRAPH_ABI RwFrame *RwFrameUpdateObjects(RwFrame *frame)
{
    RwFrame *root = frame->root;
    if (!RwFrameDirty(frame)) rwLinkListAddLLLink(frames.dirty, &root->inDirtyListLink);
    root->object.privateFlags |= hierarchy;
    frame->object.privateFlags |= subtree;
    return frame;
}

GRAPH_ABI RwMatrix *RwFrameGetLTM(RwFrame *frame)
{
    if (frame->root->object.privateFlags & rwFRAMEPRIVATEHIERARCHYSYNCLTM)
        _rwFrameSyncHierarchyLTM(frame->root);
    return &frame->ltm;
}

static void unqueue(RwFrame *frame)
{
    if (frame->object.privateFlags & hierarchy) {
        rwLinkListRemoveLLLink(&frame->inDirtyListLink);
        frame->object.privateFlags &= ~hierarchy;
    }
}

static void rootTree(RwFrame *frame, RwFrame *root)
{
    frame->root = root;
    for (RwFrame *child = frame->child; child; child = child->next) rootTree(child, root);
}

GRAPH_ABI RwFrame *RwFrameRemoveChild(RwFrame *child)
{
    RwFrame *parent = RwFrameGetParent(child);
    if (!parent) return NULL;
    RwFrame **slot = &parent->child;
    while (*slot && *slot != child) slot = &(*slot)->next;
    if (!*slot) return NULL;
    *slot = child->next;
    child->next = NULL;
    child->object.parent = NULL;
    rootTree(child, child);
    return RwFrameUpdateObjects(child);
}

GRAPH_ABI RwFrame *RwFrameAddChildNoUpdate(RwFrame *parent, RwFrame *child)
{
    if (parent->root == child->root) {
        for (RwFrame *p = parent; p; p = RwFrameGetParent(p))
            if (p == child) return NULL;
    }
    if (RwFrameGetParent(child) && !RwFrameRemoveChild(child)) return NULL;
    unqueue(child);
    child->next = parent->child;
    parent->child = child;
    child->object.parent = parent;
    rootTree(child, parent->root);
    return parent;
}

GRAPH_ABI RwFrame *RwFrameAddChild(RwFrame *parent, RwFrame *child)
{
    if (!RwFrameAddChildNoUpdate(parent, child)) return NULL;
    RwFrameUpdateObjects(child);
    return parent;
}

GRAPH_ABI void _rwObjectHasFrameReleaseFrame(void *object)
{
    RwObjectHasFrame *item = object;
    if (rwObjectGetParent(item)) {
        rwLinkListRemoveLLLink(&item->lFrame);
        rwObjectSetParent(item, NULL);
        rwLLLinkInitialize(&item->lFrame);
    }
}

GRAPH_ABI void _rwObjectHasFrameSetFrame(void *object, RwFrame *frame)
{
    RwObjectHasFrame *item = object;
    _rwObjectHasFrameReleaseFrame(item);
    if (!frame) return;
    rwObjectSetParent(item, frame);
    rwLinkListAddLLLink(&frame->objectList, &item->lFrame);
    RwFrameUpdateObjects(frame);
}

GRAPH_ABI RwFrame *RwFrameForAllObjects(RwFrame *frame, RwObjectCallBack visit, void *data)
{
    RwLLLink *end = &frame->objectList.link;
    for (RwLLLink *link = end->next; link != end;) {
        RwObjectHasFrame *item = rwLLLinkGetData(link, RwObjectHasFrame, lFrame);
        link = link->next;
        if (!visit((RwObject *)item, data)) break;
    }
    return frame;
}

GRAPH_ABI RwFrame *RwFrameForAllChildren(RwFrame *frame, RwFrameCallBack visit, void *data)
{
    for (RwFrame *child = frame->child; child;) {
        RwFrame *next = child->next;
        if (!visit(child, data)) break;
        child = next;
    }
    return frame;
}

/* LightsDestroy can free the frame before the light. Unlink every survivor
 * while the sentinel is still live, without destroying caller-owned objects. */
static void detachObjects(RwFrame *frame)
{
    while (!rwLinkListEmpty(&frame->objectList)) {
        RwLLLink *link = frame->objectList.link.next;
        _rwObjectHasFrameReleaseFrame(rwLLLinkGetData(link, RwObjectHasFrame, lFrame));
    }
}

GRAPH_ABI void _rwFrameInternalDeInit(RwFrame *frame)
{
    LibrwRegistryDestroy(frames.plugins, frame);
    detachObjects(frame);
    if (RwFrameGetParent(frame)) RwFrameRemoveChild(frame);
    unqueue(frame);
    /* A single-frame deletion keeps its children alive as independent roots. */
    while (frame->child) RwFrameRemoveChild(frame->child);
}

GRAPH_ABI RwBool RwFrameDeInit(RwFrame *frame)
{
    _rwFrameInternalDeInit(frame);
    return TRUE;
}

GRAPH_ABI RwBool RwFrameDestroy(RwFrame *frame)
{
    _rwFrameInternalDeInit(frame);
    releaseFrame(frame);
    return TRUE;
}

static void destroyTree(RwFrame *frame, RwBool constructed)
{
    for (RwFrame *child = frame->child; child;) {
        RwFrame *next = child->next;
        destroyTree(child, TRUE);
        child = next;
    }
    if (constructed) LibrwRegistryDestroy(frames.plugins, frame);
    detachObjects(frame);
    unqueue(frame);
    releaseFrame(frame);
}

GRAPH_ABI RwBool RwFrameDestroyHierarchy(RwFrame *frame)
{
    if (frame) {
        if (RwFrameGetParent(frame)) RwFrameRemoveChild(frame);
        destroyTree(frame, TRUE);
    }
    return TRUE;
}

/* The source root fields are the temporary mapping consumed by the HAnim and
 * atomic copiers. Never copy dirty list links or expose a half-built tree. */
static RwFrame *cloneTree(RwFrame *src, RwFrame *root)
{
    RwFrame *dst = allocateFrame();
    if (!dst) return NULL;
    *dst = (RwFrame){.modelling = src->modelling, .root = root ? root : dst};
    rwObjectCopy(dst, src);
    dst->object.privateFlags &= ~(hierarchy | rwFRAMEPRIVATESTATIC);
    rwLinkListInitialize(&dst->objectList);
    src->root = dst;
    for (RwFrame *child = src->child; child; child = child->next) {
        RwFrame *copy = cloneTree(child, dst->root);
        if (!copy) {
            destroyTree(dst, FALSE);
            return NULL;
        }
        copy->next = dst->child;
        dst->child = copy;
        copy->object.parent = dst;
    }
    if (!LibrwRegistryInit(frames.plugins, dst)) {
        destroyTree(dst, FALSE);
        return NULL;
    }
    LibrwRegistryCopy(frames.plugins, dst, src);
    return dst;
}

GRAPH_ABI RwFrame *_rwFramePurgeClone(RwFrame *src)
{
    RwFrame *parent = RwFrameGetParent(src);
    rootTree(src, parent ? parent->root : src);
    return src;
}

GRAPH_ABI RwFrame *_rwFrameCloneAndLinkClones(RwFrame *src)
{
    if (!src) return NULL;
    RwFrame *copy = cloneTree(src, NULL);
    if (!copy) _rwFramePurgeClone(src);
    else RwFrameUpdateObjects(copy);
    return copy;
}

GRAPH_ABI RwFrame *RwFrameCloneHierarchy(RwFrame *src)
{
    RwFrame *copy = _rwFrameCloneAndLinkClones(src);
    if (copy) _rwFramePurgeClone(src);
    return copy;
}

/* CPU-reader synchronization operates exclusively on PC frame payloads. */
/* Updates a dirty root's descendants: a frame's LTM is rebuilt from its parent's when it or an ancestor is marked
 * (the flags accumulate down the hierarchy), and its objects are synced */
static void FrameSyncHierarchyRecurse(RwFrame *frame, RwInt32 flags)
{
    while (frame)
    {
        RwInt32 accumflags = flags | rwObjectGetPrivateFlags(frame);

        if (accumflags & rwFRAMEPRIVATESUBTREESYNCLTM)
        {
            RwMatrixMultiply(&frame->ltm, &frame->modelling, &RwFrameGetParent(frame)->ltm);
        }

        {
            RwLLLink *current, *end;

            current = rwLinkListGetFirstLLLink(&frame->objectList);
            end = rwLinkListGetTerminator(&frame->objectList);
            while (current != end)
            {
                RwObjectHasFrame *object = rwLLLinkGetData(current, RwObjectHasFrame, lFrame);

                object->sync(object);
                current = rwLLLinkGetNext(current);
            }
        }

        rwObjectSetPrivateFlags(frame, rwObjectGetPrivateFlags(frame) &
                                           ~(rwFRAMEPRIVATESUBTREESYNCLTM | rwFRAMEPRIVATESUBTREESYNCOBJ));

        FrameSyncHierarchyRecurse(frame->child, accumflags);

        frame = frame->next;
    }
}

/* Object-only synchronization leaves all LTM state untouched. */
static void FrameSyncHierarchyRecurseNoLTM(RwFrame *frame)
{
    while (frame)
    {
        if (!rwLinkListEmpty(&frame->objectList))
        {
            RwLLLink *current, *end;

            current = rwLinkListGetFirstLLLink(&frame->objectList);
            end = rwLinkListGetTerminator(&frame->objectList);
            while (current != end)
            {
                RwObjectHasFrame *object;

                object = rwLLLinkGetData(current, RwObjectHasFrame, lFrame);
                rwObjectHasFrameSync(object);
                current = rwLLLinkGetNext(current);
            }
        }

        rwObjectSetPrivateFlags(frame, rwObjectGetPrivateFlags(frame) & ~rwFRAMEPRIVATESUBTREESYNCOBJ);

        FrameSyncHierarchyRecurseNoLTM(frame->child);

        frame = frame->next;
    }
}

/* Synchronize one dirty hierarchy before retiring the dirty list. */
static void FrameSyncHierarchy(RwFrame *frame)
{
    RwInt32 oldFlags = rwObjectGetPrivateFlags(frame);

    if (oldFlags & rwFRAMEPRIVATEHIERARCHYSYNCLTM)
    {
        if (oldFlags & rwFRAMEPRIVATESUBTREESYNCLTM)
        {
            RwMatrixCopy(&frame->ltm, &frame->modelling);
        }

        {
            RwLLLink *current, *end;

            current = rwLinkListGetFirstLLLink(&frame->objectList);
            end = rwLinkListGetTerminator(&frame->objectList);
            while (current != end)
            {
                RwObjectHasFrame *object = rwLLLinkGetData(current, RwObjectHasFrame, lFrame);

                object->sync(object);
                current = rwLLLinkGetNext(current);
            }
        }

        FrameSyncHierarchyRecurse(frame->child, oldFlags & rwFRAMEPRIVATESUBTREESYNCLTM);
    }
    else
    {
        {
            RwLLLink *current, *end;

            current = rwLinkListGetFirstLLLink(&frame->objectList);
            end = rwLinkListGetTerminator(&frame->objectList);
            while (current != end)
            {
                RwObjectHasFrame *object = rwLLLinkGetData(current, RwObjectHasFrame, lFrame);

                object->sync(object);
                current = rwLLLinkGetNext(current);
            }
        }

        FrameSyncHierarchyRecurseNoLTM(frame->child);
    }

    rwObjectSetPrivateFlags(frame, oldFlags & ~(rwFRAMEPRIVATEHIERARCHYSYNCLTM | rwFRAMEPRIVATEHIERARCHYSYNCOBJ |
                                                rwFRAMEPRIVATESUBTREESYNCLTM | rwFRAMEPRIVATESUBTREESYNCOBJ));
}

GRAPH_ABI RwBool _rwFrameSyncDirty(void)
{
    RwLLLink *lpFrameCur, *lpFrameEnd;

    lpFrameCur = rwLinkListGetFirstLLLink(frames.dirty);
    lpFrameEnd = rwLinkListGetTerminator(frames.dirty);
    while (lpFrameCur != lpFrameEnd)
    {
        RwFrame *rootFrame = rwLLLinkGetData(lpFrameCur, RwFrame, inDirtyListLink);

        FrameSyncHierarchy(rootFrame);

        lpFrameCur = rwLLLinkGetNext(lpFrameCur);
    }

    rwLinkListInitialize(frames.dirty);

    return TRUE;
}

static void FrameSyncHierarchyLTMRecurse(RwFrame *frame, RwInt32 flags)
{
    while (frame)
    {
        RwInt32 accumflags = flags | rwObjectGetPrivateFlags(frame);

        if (accumflags & rwFRAMEPRIVATESUBTREESYNCLTM)
        {
            RwMatrixMultiply(&frame->ltm, &frame->modelling, &RwFrameGetParent(frame)->ltm);
            rwObjectSetPrivateFlags(frame, rwObjectGetPrivateFlags(frame) & ~rwFRAMEPRIVATESUBTREESYNCLTM);
        }

        FrameSyncHierarchyLTMRecurse(frame->child, accumflags);

        frame = frame->next;
    }
}

GRAPH_ABI void _rwFrameSyncHierarchyLTM(RwFrame *frame)
{
    RwInt32 oldFlags = rwObjectGetPrivateFlags(frame);

    if (oldFlags & rwFRAMEPRIVATESUBTREESYNCLTM)
    {
        RwMatrixCopy(&frame->ltm, &frame->modelling);
    }

    FrameSyncHierarchyLTMRecurse(frame->child, oldFlags);

    rwObjectSetPrivateFlags(frame, oldFlags & ~(rwFRAMEPRIVATEHIERARCHYSYNCLTM | rwFRAMEPRIVATESUBTREESYNCLTM));
}

GRAPH_ABI RwFrame *RwFrameTranslate(RwFrame *frame, const RwV3d *v, RwOpCombineType combine)
{
    RwMatrixTranslate(&frame->modelling, v, combine);
    RwFrameUpdateObjects(frame);

    return frame;
}

GRAPH_ABI RwFrame *RwFrameScale(RwFrame *frame, const RwV3d *v, RwOpCombineType combine)
{
    RwMatrixScale(&frame->modelling, v, combine);
    RwFrameUpdateObjects(frame);

    return frame;
}

GRAPH_ABI RwFrame *RwFrameTransform(RwFrame *frame, const RwMatrix *m, RwOpCombineType combine)
{
    RwMatrixTransform(&frame->modelling, m, combine);
    RwFrameUpdateObjects(frame);

    return frame;
}

GRAPH_ABI RwFrame *RwFrameRotate(RwFrame *frame, const RwV3d *axis, RwReal angle, RwOpCombineType combine)
{
    RwMatrixRotate(&frame->modelling, axis, angle, combine);
    RwFrameUpdateObjects(frame);

    return frame;
}

GRAPH_ABI RwFrame *RwFrameSetIdentity(RwFrame *frame)
{
    RwMatrixSetIdentityMacro(&frame->modelling);
    RwFrameUpdateObjects(frame);

    return frame;
}

GRAPH_ABI RwFrame *RwFrameOrthoNormalize(RwFrame *frame)
{
    RwMatrixOrthoNormalize(&frame->modelling, &frame->modelling);
    RwFrameUpdateObjects(frame);

    return frame;
}
