#include "baframe.h"
#ifdef GTASA_LIBRW_SCENE
#include "host_objects.h"
static LibrwObjectStore *frameStore;
#endif

/* The numbers left in this file: the free list's block size and the static plugins' size rounded up to 4 bytes (#4452) */

/* The file's RCS id, which the exe holds with these bytes */
static const char rcsid[] = "@@(#)$Id: //RenderWare/RW36Active/rwsdk/src/baframe.c#1 $";

/* The SDK's own baframe.obj (rwcore.lib) has the game's bytes for every function here. config/functions.csv lists
 * RwFrameSetFreeListCreateParams to _rwFrameInit (7efed0-7f040f) under baim3d.cpp (#360), but they're this file's, in
 * this order, in the SDK's object as in Android. The rest of the file is #361's */

#define RWFRAMEGLOBAL(var) (RWPLUGINOFFSET(rwFrameGlobals, RwEngineInstance, frameModule.globalsOffset)->var)

/* Android's (sizeof(RwFrame) is the original's 0xa4): the first of the file's .data (8e2270) */
#ifdef GTASA_LIBRW_OBJECT_ABI
#include "registry.h"
#define frameTKList (*LibrwRwFrameRegistry())
#else
RwPluginRegistry frameTKList = {sizeof(RwFrame), sizeof(RwFrame), 0, 0, NULL, NULL};
#endif

static RwInt32 _rwFrameFreeListBlockSize = 50; /* a free list's default block size */
static RwInt32 _rwFrameFreeListPreallocBlocks = 1;

static RwModuleInfo frameModule;

void RwFrameSetFreeListCreateParams(RwInt32 blockSize, RwInt32 numBlocksToPrealloc)
{
    _rwFrameFreeListBlockSize = blockSize;
    _rwFrameFreeListPreallocBlocks = numBlocksToPrealloc;
}

#ifdef GTASA_LIBRW_OBJECT_ABI
#include "graph_abi.h"
void _rwFrameListBindHost(void);
void _rwFrameListUnbindHost(void);
static RwFrame *rwFrameAllocate(void);
static void rwFrameRelease(RwFrame *frame);
#endif

void *_rwFrameOpen(void *instance, RwInt32 offset, RwInt32 size)
{
    static RwFreeList frameFreeList;

    frameModule.globalsOffset = offset;

#ifdef GTASA_LIBRW_SCENE
    if (PortLibrwObjectsEnabled())
    {
        frameStore = LibrwObjectsOpen(LIBRW_FRAME, frameTKList.sizeOfStruct);
        if (!frameStore)
            return NULL;
        RWFRAMEGLOBAL(frames) = NULL;
    }
    else
#endif
    {
        RWFRAMEGLOBAL(frames) =
            RwFreeListCreateAndPreallocateSpace(frameTKList.sizeOfStruct, _rwFrameFreeListBlockSize, sizeof(RwUInt32),
                                                _rwFrameFreeListPreallocBlocks, &frameFreeList,
                                                rwMEMHINTDUR_GLOBAL | rwID_FRAMELIST);
        if (!RWFRAMEGLOBAL(frames))
            return NULL;
    }

    rwLinkListInitialize(&RWSRCGLOBAL(dirtyFrameList));

#ifdef GTASA_LIBRW_OBJECT_ABI
    const LibrwFrameHost host = {&frameTKList, frameStore, rwFrameAllocate, rwFrameRelease,
                                 &RWSRCGLOBAL(dirtyFrameList)};
    LibrwBindFrames(&host);
    _rwFrameListBindHost();
#endif
    frameModule.numInstances++;

    return instance;
}

void *_rwFrameClose(void *instance, RwInt32 offset, RwInt32 size)
{
#ifdef GTASA_LIBRW_SCENE
    if (frameStore)
    {
        /* As with RwFreeListDestroy, any remaining frame storage is raw at this stage. */
        LibrwObjectsClose(frameStore, NULL);
        frameStore = NULL;
    }
#endif
    if (RWFRAMEGLOBAL(frames))
    {
        RwFreeListDestroy(RWFRAMEGLOBAL(frames));
        RWFRAMEGLOBAL(frames) = NULL;
    }

#ifdef GTASA_LIBRW_OBJECT_ABI
    _rwFrameListUnbindHost();
    LibrwBindFrames(NULL);
#endif
    frameModule.numInstances--;

    return instance;
}

#ifndef GTASA_LIBRW_OBJECT_ABI
static void rwSetHierarchyRoot(RwFrame *frame, RwFrame *root)
{
    frame->root = root;

    frame = frame->child;
    while (frame)
    {
        rwSetHierarchyRoot(frame, root);
        frame = frame->next;
    }
}
#endif

#ifdef GTASA_LIBRW_SCENE
static RwFrame *rwFrameAllocate(void)
{
    if (frameStore)
        return (RwFrame *)LibrwObjectNew(frameStore);
    return (RwFrame *)RwFreeListAlloc(RWFRAMEGLOBAL(frames), rwMEMHINTDUR_EVENT | rwID_FRAMELIST);
}

static void rwFrameRelease(RwFrame *frame)
{
    if (frameStore)
        LibrwObjectFree(frameStore, frame);
    else
        RwFreeListFree(RWFRAMEGLOBAL(frames), frame);
}
#else
#define rwFrameAllocate() ((RwFrame *)RwFreeListAlloc(RWFRAMEGLOBAL(frames), rwMEMHINTDUR_EVENT | rwID_FRAMELIST))
#define rwFrameRelease(frame) RwFreeListFree(RWFRAMEGLOBAL(frames), frame)
#endif

#ifndef GTASA_LIBRW_OBJECT_ABI
#ifdef GTASA_LIBRW_SCENE
/* The parent's constructors have either not run or already unwound. */
static void rwFrameDiscardPartialClone(RwFrame *frame)
{
    while (frame->child)
    {
        RwFrame *child = frame->child;
        frame->child = child->next;
        RwFrameDestroyHierarchy(child);
    }
    rwFrameRelease(frame);
}
#endif

static RwFrame *rwFrameCloneRecurse(RwFrame *oldFrame, RwFrame *newRoot)
{
    RwFrame *newFrame;

    newFrame = rwFrameAllocate();
    if (!newFrame)
    {
        return NULL;
    }

    if (!newRoot)
    {
        newRoot = newFrame;
    }

    rwObjectCopy(newFrame, oldFrame);
#ifdef GTASA_LIBRW_SCENE
    /* A partial clone is never linked into the source hierarchy's dirty list. */
    rwObjectSetPrivateFlags(newFrame, rwObjectGetPrivateFlags(newFrame) &
                                         ~(rwFRAMEPRIVATEHIERARCHYSYNCLTM | rwFRAMEPRIVATEHIERARCHYSYNCOBJ));
#endif

    rwLinkListInitialize(&newFrame->objectList);

    newFrame->modelling = oldFrame->modelling;

    newFrame->child = NULL;
    newFrame->next = NULL;

    newFrame->root = newRoot;

    /* the old frame's root points at its clone while the hierarchy is cloned (_rwFramePurgeClone restores it) */
    oldFrame->root = newFrame;

    {
        RwFrame *child;

        child = oldFrame->child;
        while (child)
        {
            RwFrame *newChild = rwFrameCloneRecurse(child, newRoot);

            if (!newChild)
            {
#ifdef GTASA_LIBRW_SCENE
                rwFrameDiscardPartialClone(newFrame);
#else
                RwFrameDestroyHierarchy(newFrame);
#endif
                return NULL;
            }

            newChild->next = newFrame->child;
            newFrame->child = newChild;
            rwObjectSetParent(newChild, newFrame);

            child = child->next;
        }
    }

#ifdef GTASA_LIBRW_SCENE
    if (!_rwPluginRegistryInitObject(&frameTKList, newFrame))
    {
        rwFrameDiscardPartialClone(newFrame);
        return NULL;
    }
#else
    _rwPluginRegistryInitObject(&frameTKList, newFrame);
#endif
    _rwPluginRegistryCopyObject(&frameTKList, newFrame, oldFrame);

    return newFrame;
}

RwFrame *_rwFrameCloneAndLinkClones(RwFrame *root)
{
    RwFrame *newFrame;

    newFrame = rwFrameCloneRecurse(root, NULL);
#ifdef GTASA_LIBRW_SCENE
    if (!newFrame)
        _rwFramePurgeClone(root);
#endif

    if (newFrame)
    {
        rwObjectSetPrivateFlags(newFrame, rwObjectGetPrivateFlags(newFrame) &
                                              ~(rwFRAMEPRIVATEHIERARCHYSYNCLTM | rwFRAMEPRIVATEHIERARCHYSYNCOBJ));
        RwFrameUpdateObjects(newFrame);
    }

    return newFrame;
}

RwFrame *_rwFramePurgeClone(RwFrame *root)
{
    RwFrame *parent;

    parent = RwFrameGetParent(root);
    if (parent)
    {
        rwSetHierarchyRoot(root, parent->root);
    }
    else
    {
        rwSetHierarchyRoot(root, root);
    }

    return root;
}

RwFrame *RwFrameCloneHierarchy(RwFrame *root)
{
    RwFrame *newFrame;

    newFrame = _rwFrameCloneAndLinkClones(root);

    _rwFramePurgeClone(root);

    return newFrame;
}

RwBool RwFrameDirty(const RwFrame *frame)
{
    RwBool ret;

    ret = rwObjectTestPrivateFlags(RwFrameGetRootMacro(frame),
                                   rwFRAMEPRIVATEHIERARCHYSYNCLTM | rwFRAMEPRIVATEHIERARCHYSYNCOBJ);

    return ret;
}

#ifdef GTASA_LIBRW_SCENE
static RwBool rwFrameInitialize(RwFrame *frame)
#else
void _rwFrameInit(RwFrame *frame)
#endif
{
    rwObjectInitialize(frame, rwFRAME, 0);
    rwLinkListInitialize(&frame->objectList);

    rwMatrixInitializeIdentity(&frame->modelling, rwMATRIXTYPEORTHONORMAL);
    rwMatrixInitializeIdentity(&frame->ltm, rwMATRIXTYPEORTHONORMAL);

    frame->child = NULL;
    frame->next = NULL;

    frame->root = frame;

#ifdef GTASA_LIBRW_SCENE
    return _rwPluginRegistryInitObject(&frameTKList, frame) != NULL;
}

void _rwFrameInit(RwFrame *frame)
{
    (void)rwFrameInitialize(frame);
#else
    _rwPluginRegistryInitObject(&frameTKList, frame);
#endif
}

RwFrame *RwFrameCreate(void)
{
    RwFrame *frame;

    frame = rwFrameAllocate();
    if (!frame)
    {
        return NULL;
    }

#ifdef GTASA_LIBRW_SCENE
    if (!rwFrameInitialize(frame))
    {
        rwFrameRelease(frame);
        return NULL;
    }
#else
    _rwFrameInit(frame);
#endif
    return frame;
}

RwBool RwFrameInit(RwFrame *frame)
{
#ifdef GTASA_LIBRW_SCENE
    if (!rwFrameInitialize(frame))
        return FALSE;
#else
    _rwFrameInit(frame);
#endif
    rwObjectSetPrivateFlags(frame, rwObjectGetPrivateFlags(frame) | rwFRAMEPRIVATESTATIC);

    return TRUE;
}

void _rwFrameInternalDeInit(RwFrame *frame)
{
    RwFrame *child;

    _rwPluginRegistryDeInitObject(&frameTKList, frame);

    if (RwFrameGetParent(frame))
    {
        RwFrameRemoveChild(frame);
    }

    if (rwObjectTestPrivateFlags(frame, rwFRAMEPRIVATEHIERARCHYSYNCLTM | rwFRAMEPRIVATEHIERARCHYSYNCOBJ))
    {
        rwLinkListRemoveLLLink(&frame->inDirtyListLink);
    }

    child = frame->child;
    while (child)
    {
        rwObjectSetParent(child, NULL);
        child = child->next;
    }
}

RwBool RwFrameDestroy(RwFrame *frame)
{
    _rwFrameInternalDeInit(frame);

    rwFrameRelease(frame);

    return TRUE;
}

RwBool RwFrameDeInit(RwFrame *frame)
{
    _rwFrameInternalDeInit(frame);

    return TRUE;
}

static void rwFrameDestroyRecurse(RwFrame *frame)
{
    if (frame)
    {
        RwFrame *child;

        child = frame->child;
        while (child)
        {
            RwFrame *next = child->next;

            rwFrameDestroyRecurse(child);
            child = next;
        }

        _rwPluginRegistryDeInitObject(&frameTKList, frame);

        if (rwObjectTestPrivateFlags(frame, rwFRAMEPRIVATEHIERARCHYSYNCLTM | rwFRAMEPRIVATEHIERARCHYSYNCOBJ))
        {
            rwLinkListRemoveLLLink(&frame->inDirtyListLink);
        }

        rwFrameRelease(frame);
    }
}

RwBool RwFrameDestroyHierarchy(RwFrame *frame)
{
    rwFrameDestroyRecurse(frame);

    return TRUE;
}

RwFrame *RwFrameUpdateObjects(RwFrame *frame)
{
    RwUInt32 oldFlags;

    oldFlags = rwObjectGetPrivateFlags(RwFrameGetRootMacro(frame));
    if (!(oldFlags & (rwFRAMEPRIVATEHIERARCHYSYNCLTM | rwFRAMEPRIVATEHIERARCHYSYNCOBJ)))
    {
        rwLinkListAddLLLink(&RWSRCGLOBAL(dirtyFrameList), &RwFrameGetRootMacro(frame)->inDirtyListLink);
    }

    rwObjectSetPrivateFlags(RwFrameGetRootMacro(frame),
                            oldFlags | (rwFRAMEPRIVATEHIERARCHYSYNCLTM | rwFRAMEPRIVATEHIERARCHYSYNCOBJ));

    rwObjectSetPrivateFlags(frame, rwObjectGetPrivateFlags(frame) |
                                       (rwFRAMEPRIVATESUBTREESYNCLTM | rwFRAMEPRIVATESUBTREESYNCOBJ));

    return frame;
}

RwMatrix *RwFrameGetLTM(RwFrame *frame)
{
    if (rwObjectTestPrivateFlags(RwFrameGetRootMacro(frame), rwFRAMEPRIVATEHIERARCHYSYNCLTM))
    {
        _rwFrameSyncHierarchyLTM(RwFrameGetRootMacro(frame));
    }

    return &frame->ltm;
}
#endif

RwFrame *(RwFrameGetRoot)(const RwFrame *frame)
{
    return RwFrameGetRootMacro(frame);
}

#ifndef GTASA_LIBRW_OBJECT_ABI
RwFrame *RwFrameAddChildNoUpdate(RwFrame *parent, RwFrame *child)
{
    if (RwFrameGetParent(child))
    {
        RwFrameRemoveChild(child);
    }

    child->next = parent->child;
    parent->child = child;
    rwObjectSetParent(child, parent);

    rwSetHierarchyRoot(child, parent->root);

    return parent;
}

RwFrame *RwFrameAddChild(RwFrame *parent, RwFrame *child)
{
    if (RwFrameGetParent(child))
    {
        RwFrameRemoveChild(child);
    }

    child->next = parent->child;
    parent->child = child;
    rwObjectSetParent(child, parent);

    rwSetHierarchyRoot(child, parent->root);

    if (rwObjectTestPrivateFlags(child, rwFRAMEPRIVATEHIERARCHYSYNCLTM | rwFRAMEPRIVATEHIERARCHYSYNCOBJ))
    {
        rwLinkListRemoveLLLink(&child->inDirtyListLink);
        rwObjectSetPrivateFlags(child, rwObjectGetPrivateFlags(child) & ~(rwFRAMEPRIVATEHIERARCHYSYNCLTM |
                                                                          rwFRAMEPRIVATEHIERARCHYSYNCOBJ));
    }

    RwFrameUpdateObjects(child);

    return parent;
}

RwFrame *RwFrameRemoveChild(RwFrame *child)
{
    RwFrame *curFrame;

    curFrame = RwFrameGetParent(child)->child;

    if (curFrame == child)
    {
        RwFrameGetParent(child)->child = child->next;
    }
    else
    {
        while (curFrame->next != child)
        {
            curFrame = curFrame->next;
        }

        curFrame->next = child->next;
    }

    rwObjectSetParent(child, NULL);
    child->next = NULL;

    rwSetHierarchyRoot(child, child);

    RwFrameUpdateObjects(child);

    return child;
}

RwFrame *RwFrameForAllChildren(RwFrame *frame, RwFrameCallBack callBack, void *data)
{
    RwFrame *child;

    child = frame->child;
    while (child)
    {
        RwFrame *next = child->next;

        if (!callBack(child, data))
        {
            break;
        }

        child = next;
    }

    return frame;
}
#endif

RwInt32 RwFrameCount(RwFrame *frame)
{
    RwInt32 count = 1;
    RwFrame *child;

    child = frame->child;
    while (child)
    {
        count += RwFrameCount(child);
        child = child->next;
    }

    return count;
}

#ifndef GTASA_LIBRW_OBJECT_ABI
RwFrame *RwFrameTranslate(RwFrame *frame, const RwV3d *v, RwOpCombineType combine)
{
    RwMatrixTranslate(&frame->modelling, v, combine);
    RwFrameUpdateObjects(frame);

    return frame;
}

RwFrame *RwFrameScale(RwFrame *frame, const RwV3d *v, RwOpCombineType combine)
{
    RwMatrixScale(&frame->modelling, v, combine);
    RwFrameUpdateObjects(frame);

    return frame;
}

RwFrame *RwFrameTransform(RwFrame *frame, const RwMatrix *m, RwOpCombineType combine)
{
    RwMatrixTransform(&frame->modelling, m, combine);
    RwFrameUpdateObjects(frame);

    return frame;
}

RwFrame *RwFrameRotate(RwFrame *frame, const RwV3d *axis, RwReal angle, RwOpCombineType combine)
{
    RwMatrixRotate(&frame->modelling, axis, angle, combine);
    RwFrameUpdateObjects(frame);

    return frame;
}

RwFrame *RwFrameSetIdentity(RwFrame *frame)
{
    RwMatrixSetIdentityMacro(&frame->modelling);
    RwFrameUpdateObjects(frame);

    return frame;
}

RwFrame *RwFrameOrthoNormalize(RwFrame *frame)
{
    RwMatrixOrthoNormalize(&frame->modelling, &frame->modelling);
    RwFrameUpdateObjects(frame);

    return frame;
}
#endif

#ifndef GTASA_LIBRW_OBJECT_ABI
RwFrame *RwFrameForAllObjects(RwFrame *frame, RwObjectCallBack callBack, void *data)
{
    RwLLLink *cur, *end, *next;

    end = rwLinkListGetTerminator(&frame->objectList);

    for (cur = rwLinkListGetFirstLLLink(&frame->objectList); cur != end; cur = next)
    {
        RwObjectHasFrame *object = rwLLLinkGetData(cur, RwObjectHasFrame, lFrame);

        next = rwLLLinkGetNext(cur);

        if (!callBack((RwObject *)object, data))
        {
            return frame;
        }
    }

    return frame;
}
#endif

RwInt32 _rwFrameSetStaticPluginsSize(RwInt32 size)
{
    size = (size + 3) & ~3; /* rounded up to 4 bytes */

    return _rwPluginRegistrySetStaticPluginsSize(&frameTKList, size);
}

#ifndef GTASA_LIBRW_OBJECT_ABI
RwInt32 RwFrameRegisterPlugin(RwInt32 size, RwUInt32 pluginID, RwPluginObjectConstructor constructCB,
                              RwPluginObjectDestructor destructCB, RwPluginObjectCopy copyCB)
{
    return _rwPluginRegistryAddPlugin(&frameTKList, size, pluginID, constructCB, destructCB, copyCB);
}
#endif

RwInt32 RwFrameGetPluginOffset(RwUInt32 pluginID)
{
    return _rwPluginRegistryGetPluginOffset(&frameTKList, pluginID);
}

RwBool RwFrameValidatePlugins(const RwFrame *frame)
{
    return TRUE;
}
