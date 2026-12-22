#ifndef GTASA_LIBRW_OBJECT_ABI
#include <rwcore.h>

/* The file's RCS id, which the exe holds with these bytes */
static const char rcsid[] = "@@(#)$Id: //RenderWare/RW36Active/rwsdk/src/basync.c#1 $";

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

/* (rwline, 2026-11-14) Matches. libGTASA's line table (the same SDK code built as C++, with DWARF) settled it:
   the first link's load and its compare sit on one row at the column of a macro inside an `if (` (two lines above the
   locals' declarations), the object loop's body is one level deeper than the `while` that holds it, and the callback's
   load and call share one column (a macro: rwObjectHasFrameSync). With the list tested by rwLinkListEmpty round the
   loop, VC6 gives rwcore.lib's basync.obj byte for byte (frame in ebp, the end in edi): the extra test is the weight
   the notes below were missing. The Android rows were reproduced exactly by compiling this form with Android's own
   clang (r15c). */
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

/* inlined into _rwFrameSyncDirty, with no address of its own */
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

RwBool _rwFrameSyncDirty(void)
{
    RwLLLink *lpFrameCur, *lpFrameEnd;

    lpFrameCur = rwLinkListGetFirstLLLink(&RWSRCGLOBAL(dirtyFrameList));
    lpFrameEnd = rwLinkListGetTerminator(&RWSRCGLOBAL(dirtyFrameList));
    while (lpFrameCur != lpFrameEnd)
    {
        RwFrame *rootFrame = rwLLLinkGetData(lpFrameCur, RwFrame, inDirtyListLink);

        FrameSyncHierarchy(rootFrame);

        lpFrameCur = rwLLLinkGetNext(lpFrameCur);
    }

    rwLinkListInitialize(&RWSRCGLOBAL(dirtyFrameList));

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

void _rwFrameSyncHierarchyLTM(RwFrame *frame)
{
    RwInt32 oldFlags = rwObjectGetPrivateFlags(frame);

    if (oldFlags & rwFRAMEPRIVATESUBTREESYNCLTM)
    {
        RwMatrixCopy(&frame->ltm, &frame->modelling);
    }

    FrameSyncHierarchyLTMRecurse(frame->child, oldFlags);

    rwObjectSetPrivateFlags(frame, oldFlags & ~(rwFRAMEPRIVATEHIERARCHYSYNCLTM | rwFRAMEPRIVATESUBTREESYNCLTM));
}

#endif /* !GTASA_LIBRW_OBJECT_ABI */
