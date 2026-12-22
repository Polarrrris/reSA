// Frames: rw::Frame.
#include "native.h"
extern "C" {
#include "RenderWare/src/baframe.h"
}
#include <cstddef>

typedef rw::FrameList_ FrameList;
static_assert(sizeof(rwFrameList) == sizeof(FrameList) && offsetof(rwFrameList, frames) == offsetof(FrameList, frames),
              "rw::FrameList_");
static_assert(rwFRAMEPRIVATEHIERARCHYSYNCLTM == rw::Frame::HIERARCHYSYNCLTM &&
              rwFRAMEPRIVATEHIERARCHYSYNCOBJ == rw::Frame::HIERARCHYSYNCOBJ &&
              rwFRAMEPRIVATESUBTREESYNCLTM == rw::Frame::SUBTREESYNCLTM &&
              rwFRAMEPRIVATESUBTREESYNCOBJ == rw::Frame::SUBTREESYNCOBJ, "rw::Frame flags");

NATIVE RwFrame *RwFrameCreate(void) { return game(rw::Frame::create()); }
NATIVE RwBool RwFrameDestroy(RwFrame *f)
{
    lib(f)->destroy();
    return TRUE;
}
NATIVE RwBool RwFrameDestroyHierarchy(RwFrame *f)
{
    if (f) lib(f)->destroyHierarchy();
    return TRUE;
}
NATIVE RwFrame *RwFrameAddChild(RwFrame *parent, RwFrame *child) { return game(lib(parent)->addChild(lib(child))); }
NATIVE RwFrame *RwFrameRemoveChild(RwFrame *child)
{
    return RwFrameGetParent(child) ? game(lib(child)->removeChild()) : NULL;
}
NATIVE RwInt32 RwFrameCount(RwFrame *f) { return lib(f)->count(); }
NATIVE RwFrame *(RwFrameGetRoot)(const RwFrame *f) { return f->root; }
NATIVE RwBool RwFrameDirty(const RwFrame *f) { return lib(f)->dirty(); }
NATIVE RwMatrix *RwFrameGetLTM(RwFrame *f) { return game(lib(f)->getLTM()); }
NATIVE RwFrame *RwFrameUpdateObjects(RwFrame *f)
{
    lib(f)->updateObjects();
    return f;
}
NATIVE RwBool _rwFrameSyncDirty(void)
{
    rw::Frame::syncDirty();
    return TRUE;
}
NATIVE RwFrame *_rwFrameCloneAndLinkClones(RwFrame *f) { return game(lib(f)->cloneAndLink()); }
NATIVE RwFrame *_rwFramePurgeClone(RwFrame *f)
{
    lib(f)->purgeClone();
    return f;
}
NATIVE RwFrame *RwFrameForAllChildren(RwFrame *f, RwFrameCallBack visit, void *data)
{
    lib(f)->forAllChildren(reinterpret_cast<rw::Frame::Callback>(visit), data);
    return f;
}
NATIVE RwFrame *RwFrameForAllObjects(RwFrame *f, RwObjectCallBack visit, void *data)
{
    FORLIST(link, lib(f)->objectList)
        if (!visit(reinterpret_cast<RwObject *>(rw::ObjectWithFrame::fromFrame(link)), data)) break;
    return f;
}

NATIVE RwFrame *RwFrameTranslate(RwFrame *f, const RwV3d *v, RwOpCombineType op)
{
    lib(f)->translate(lib(v), rw::CombineOp(op));
    return f;
}
NATIVE RwFrame *RwFrameScale(RwFrame *f, const RwV3d *v, RwOpCombineType op)
{
    lib(f)->scale(lib(v), rw::CombineOp(op));
    return f;
}
NATIVE RwFrame *RwFrameRotate(RwFrame *f, const RwV3d *axis, RwReal angle, RwOpCombineType op)
{
    lib(f)->rotate(lib(axis), angle, rw::CombineOp(op));
    return f;
}
NATIVE RwFrame *RwFrameTransform(RwFrame *f, const RwMatrix *m, RwOpCombineType op)
{
    lib(f)->transform(lib(m), rw::CombineOp(op));
    return f;
}
NATIVE RwFrame *RwFrameSetIdentity(RwFrame *f)
{
    lib(f)->matrix.setIdentity();
    return RwFrameUpdateObjects(f);
}
NATIVE RwFrame *RwFrameOrthoNormalize(RwFrame *f)
{
    RwMatrixOrthoNormalize(&f->modelling, &f->modelling);
    return RwFrameUpdateObjects(f);
}

NATIVE void _rwObjectHasFrameSetFrame(void *object, RwFrame *f) { static_cast<rw::ObjectWithFrame *>(object)->setFrame(lib(f)); }
NATIVE void _rwObjectHasFrameReleaseFrame(void *object) { static_cast<rw::ObjectWithFrame *>(object)->setFrame(NULL); }

NATIVE rwFrameList *_rwFrameListStreamRead(RwStream *s, rwFrameList *list)
{
    return reinterpret_cast<FrameList *>(list)->streamRead(lib(s)) ? list : NULL;
}
NATIVE rwFrameList *_rwFrameListDeinitialize(rwFrameList *list)
{
    rwFree(list->frames);
    list->frames = NULL;
    list->numFrames = 0;
    return list;
}
NATIVE rwFrameList *_rwFrameListInitialize(rwFrameList *list, RwFrame *root)
{
    list->numFrames = lib(root)->count();
    list->frames = static_cast<RwFrame **>(rwMalloc(list->numFrames * sizeof(RwFrame *), rw::MEMDUR_EVENT | rwID_FRAMELIST));
    if (!list->frames) return NULL;
    list->frames[0] = root;
    if (root->child) rw::makeFrameList(lib(root->child), reinterpret_cast<rw::Frame **>(list->frames + 1));
    return list;
}
NATIVE RwBool _rwFrameListFindFrame(const rwFrameList *list, const RwFrame *f, RwInt32 *index)
{
    *index = rw::findPointer(const_cast<RwFrame *>(f), reinterpret_cast<void **>(list->frames), list->numFrames);
    return *index >= 0;
}
NATIVE RwUInt32 _rwFrameListStreamGetSize(const rwFrameList *list)
{
    return list->numFrames ? FrameList::streamGetSize(lib(list->frames[0])) : 0;
}
NATIVE const rwFrameList *_rwFrameListStreamWrite(const rwFrameList *list, RwStream *s)
{
    reinterpret_cast<FrameList *>(const_cast<rwFrameList *>(list))->streamWrite(lib(s));
    return list;
}
