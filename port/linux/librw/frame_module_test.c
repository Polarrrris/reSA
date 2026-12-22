#include "engine_abi.h"
#include "framelist_abi.h"
#include "registry.h"
#include "RenderWare/src/plcore/bastream.h"
#include <assert.h>
#include <string.h>

static int live, callbacks, rejectChild, recordMode, recordIndex;
static void *initFrame(void *frame, RwInt32 offset, RwInt32 size)
{
    assert(offset == sizeof(RwFrame) && size == sizeof(int));
    *(int *)((char *)frame + offset) = 23;
    ++live;
    return frame;
}
static void *endFrame(void *frame, RwInt32 offset, RwInt32 size)
{
    assert(live && *(int *)((char *)frame + offset) == 23);
    --live;
    return frame;
}
static RwBool always(void *frame, RwInt32 offset, RwInt32 size)
{
    ++callbacks;
    return !rejectChild || !((RwFrame *)frame)->object.parent;
}
static int importRecord(RwStream *stream, void *record, RwUInt32 length)
{
    if (!recordMode) return 0;
    if (++recordIndex == 2 && recordMode < 0) return -1;
    assert(length == 56 && RwStreamRead(stream, record, length) == length);
    float position = 99;
    memcpy((char *)record + 36, &position, sizeof(position));
    return 1;
}
static RwBool attach(void)
{
    return LibrwRegisterFrames(importRecord) &&
           RwEngineRegisterPlugin(sizeof(rwStreamGlobals), rwID_STREAMMODULE, _rwStreamModuleOpen, _rwStreamModuleClose) >= 0;
}
static void *noFile(const char *name, const char *mode) { return NULL; }
static RwBool gammaSet(RwReal gamma) { return TRUE; }

static void roundTrip(void)
{
    RwFrame *root = RwFrameCreate(), *child = RwFrameCreate();
    assert(root && child && RwFrameAddChild(root, child) && RwFrameCount(root) == 2);
    root->modelling.pos.x = 42;
    rwFrameList list;
    assert(_rwFrameListInitialize(&list, root) && list.numFrames == 2);
    RwMemory memory;
    RwStream *stream = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMWRITE, NULL);
    assert(stream && _rwFrameListStreamWrite(&list, stream) && RwStreamClose(stream, &memory));
    assert(memory.length == rwCHUNKHEADERSIZE + _rwFrameListStreamGetSize(&list));
    assert(_rwFrameListDeinitialize(&list));
    for (int pass = 0; pass < 5; ++pass) {
        recordMode = pass == 1 ? 1 : pass == 2 ? -1 : 0;
        callbacks = recordIndex = 0;
        rejectChild = pass == 3;
        RwMemory data = memory;
        if (pass == 4) --data.length;
        stream = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &data);
        assert(stream && RwStreamFindChunk(stream, rwID_FRAMELIST, NULL, NULL));
        if (pass < 2) {
            assert(_rwFrameListStreamRead(stream, &list) && list.numFrames == 2 && callbacks == 2);
            assert(list.frames[0]->modelling.pos.x == (pass ? 99 : 42));
            assert(list.frames[1]->root == list.frames[0] && RwFrameDestroyHierarchy(list.frames[0]));
            assert(_rwFrameListDeinitialize(&list));
        } else {
            assert(!_rwFrameListStreamRead(stream, &list) && !list.frames && !list.numFrames);
        }
        assert(RwStreamClose(stream, NULL) && live == 2);
    }
    RwFree(memory.start);
    /* The dirty, linked originals intentionally outlive the stream module. */
    assert(RwFrameDirty(root));
}

void frameModuleTests(void)
{
    for (int mode = 0; mode < 3; ++mode) {
        LibrwEngineHost host = {noFile, mode == 2, attach, gammaSet};
        LibrwBindEngine(&host);
        assert(RwEngineInit(NULL, mode == 1 ? rwENGINEINITNOFREELISTS : 0, 0));
        assert(RwFrameRegisterPlugin(sizeof(int), 777, initFrame, endFrame, NULL) == sizeof(RwFrame));
        assert(RwFrameGetPluginOffset(777) == sizeof(RwFrame));
        assert(RwFrameSetStreamAlwaysCallBack(777, always) >= 0);
        RwEngineOpenParams params = {0};
        assert(RwEngineOpen(&params));
        for (int i = 0; i < 2; ++i) {
            assert(RwEngineStart() && rwLinkListEmpty(&RWSRCGLOBAL(dirtyFrameList)));
            roundTrip();
            assert(RwEngineStop() && !live && !RwFrameCreate());
            assert(rwLinkListEmpty(&RWSRCGLOBAL(dirtyFrameList)));
        }
        assert(RwEngineClose() && RwEngineTerm() && RwFrameGetPluginOffset(777) == -1);
    }
}
