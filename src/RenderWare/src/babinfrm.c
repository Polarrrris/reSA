#ifdef GTASA_LIBRW_OBJECT_ABI
#include <rwcore.h>
#include "baframe.h"
#include "framelist_abi.h"
#include "registry.h"
#define frameTKList (*LibrwRwFrameRegistry())

/* Registration precedes module open and must not depend on bound services. */
RwInt32 RwFrameSetStreamAlwaysCallBack(RwUInt32 id, RwPluginDataChunkAlwaysCallBack cb)
{
    return _rwPluginRegistryAddPlgnStrmlwysCB(&frameTKList, id, cb);
}

static void *frameListAllocate(size_t bytes, RwUInt32 hint) { return RwMalloc(bytes, hint); }
static void frameListRelease(void *memory) { RwFree(memory); }
static RwUInt32 frameListRead(RwStream *stream, void *dst, RwUInt32 bytes)
{
    return RwStreamRead(stream, dst, bytes);
}
static RwUInt32 frameListReadFrame(RwStream *stream, void *dst, RwUInt32 bytes)
{
#ifdef GTASA_LIBRW_SCENE
    extern int PortLibrwFrame(RwStream *, void *, RwUInt32);
    RwUInt32 words[14];
    int imported;
    if (bytes != sizeof(words)) return 0;
    imported = PortLibrwFrame(stream, words, bytes);
    if (imported < 0) return 0;
    if (imported > 0)
    {
        /* Imported records are native words; the ABI decoder expects LE bytes. */
        unsigned char *out = dst;
        unsigned i, j;
        for (i = 0; i < 14; ++i)
            for (j = 0; j < 4; ++j)
                out[4*i+j] = (unsigned char)(words[i] >> (8*j));
        return bytes;
    }
#endif
    return RwStreamRead(stream, dst, bytes);
}
static RwBool frameListWrite(RwStream *stream, const void *src, RwUInt32 bytes)
{
    return RwStreamWrite(stream, src, bytes) != NULL;
}
static RwBool frameListWriteHeader(RwStream *stream, RwUInt32 type, RwUInt32 bytes)
{
    return RwStreamWriteChunkHeader(stream, type, bytes) != NULL;
}
static void frameListDestroy(RwFrame *frame) { RwFrameDestroyHierarchy(frame); }
static RwBool frameListLink(RwFrame *parent, RwFrame *child, RwBool update)
{
    return (update ? RwFrameAddChild(parent, child) : RwFrameAddChildNoUpdate(parent, child)) != NULL;
}
static RwBool frameListReadPlugins(RwStream *stream, RwFrame *frame)
{
    return _rwPluginRegistryReadDataChunks(&frameTKList, stream, frame) != NULL;
}
static RwBool frameListWritePlugins(RwStream *stream, const RwFrame *frame)
{
    return _rwPluginRegistryWriteDataChunks(&frameTKList, stream, frame) != NULL;
}
static RwUInt32 frameListPluginSize(const RwFrame *frame)
{
    return _rwPluginRegistryGetSize(&frameTKList, frame);
}

/* Call after frame services are bound; unbind only after all lists are freed. */
void _rwFrameListBindHost(void)
{
    const LibrwFrameListHost host = {
        .allocate = frameListAllocate, .release = frameListRelease,
        .findChunk = RwStreamFindChunk, .read = frameListRead,
        .readFrame = frameListReadFrame, .write = frameListWrite,
        .writeHeader = frameListWriteHeader, .create = RwFrameCreate,
        .destroyHierarchy = frameListDestroy, .link = frameListLink,
        .readPlugins = frameListReadPlugins, .writePlugins = frameListWritePlugins,
        .pluginSize = frameListPluginSize
    };
    LibrwBindFrameLists(&host);
}
void _rwFrameListUnbindHost(void) { LibrwBindFrameLists(NULL); }
#else
#include <rwcore.h>

#include "baframe.h"
#include "plcore/baerr.h"

/* The file's RCS id, which the exe holds with these bytes */
static const char rcsid[] = "@@(#)$Id: //RenderWare/RW36Active/rwsdk/src/babinfrm.c#1 $";

/* how near orthonormal a streamed frame's matrix has to be to lose its identity flag */
#define rwFRAMESTREAMORTHONORMALTOLERANCE ((RwReal)0.01)  /* real name unknown */

/* rwFrameList and the functions' declarations come from rwcore.h. RwMemRealToFloat32, RwMemLittleEndian32,
 * RwMemNative32 and RwMemFloat32ToReal are empty macros on PC, so they leave nothing in the code. The SDK's
 * babinfrm.obj (rwcore.lib) has RwFrameListSetAutoUpdate (filed under p2define.cpp in config/functions.csv) and the
 * _rwFrameListDirtyListUpdate flag that Android doesn't have */

typedef struct _rwStreamFrame rwStreamFrame;

struct _rwStreamFrame
{
    RwV3d right;
    RwV3d up;
    RwV3d at;
    RwV3d pos;
    RwInt32 parentIndex;
    RwUInt32 data;
};

typedef struct _rwStreamFrameList rwStreamFrameList;

struct _rwStreamFrameList
{
    RwInt32 numFrames;
};

static RwBool _rwFrameListDirtyListUpdate = TRUE;

void RwFrameListSetAutoUpdate(RwBool flag)
{
    _rwFrameListDirtyListUpdate = flag;
}

RwInt32 RwFrameRegisterPluginStream(RwUInt32 pluginID, RwPluginDataChunkReadCallBack readCB,
                                    RwPluginDataChunkWriteCallBack writeCB, RwPluginDataChunkGetSizeCallBack getSizeCB)
{
    RwInt32 plug;

    plug = _rwPluginRegistryAddPluginStream(&frameTKList, pluginID, readCB, writeCB, getSizeCB);

    return plug;
}

RwInt32 RwFrameSetStreamAlwaysCallBack(RwUInt32 pluginID, RwPluginDataChunkAlwaysCallBack alwaysCB)
{
    RwInt32 plug;

    plug = _rwPluginRegistryAddPlgnStrmlwysCB(&frameTKList, pluginID, alwaysCB);

    return plug;
}

/* Android's rwFrameListMakeBreadthFirst; the SDK's object and the asm call it breadthFirst */
static RwBool breadthFirst(RwFrame ***frameListPos, RwFrame *frame)
{
    if (frame)
    {
        **frameListPos = frame;
        (*frameListPos)++;

        breadthFirst(frameListPos, frame->next);

        breadthFirst(frameListPos, frame->child);
    }

    return TRUE;
}

rwFrameList *_rwFrameListInitialize(rwFrameList *frameList, RwFrame *frame)
{
    RwInt32 numFrames;
    RwFrame **fppFrames;
    RwFrame **fppCur;

    numFrames = RwFrameCount(frame);

    fppFrames = (RwFrame **)RwMalloc(sizeof(RwFrame *) * numFrames, rwMEMHINTDUR_GLOBAL | rwID_FRAMELIST);
    if (!fppFrames)
    {
        RWERRORCORE((E_RW_NOMEM, sizeof(RwFrame *) * numFrames));
        return NULL;
    }

    /* PC's lists the root and then its children's hierarchy, without the root's siblings that Android's
     * rwFrameListMakeBreadthFirst(&fppCur, frame) would take. cl inlines this one level of breadthFirst itself */
    fppCur = fppFrames;
    if (frame)
    {
        *fppCur = frame;
        fppCur++;

        breadthFirst(&fppCur, frame->child);
    }

    frameList->frames = fppFrames;
    frameList->numFrames = numFrames;

    return frameList;
}

RwBool _rwFrameListFindFrame(const rwFrameList *frameList, const RwFrame *frame, RwInt32 *npIndex)
{
    RwInt32 i;

    for (i = 0; i < frameList->numFrames; i++)
    {
        if (frameList->frames[i] == frame)
        {
            *npIndex = i;
            return TRUE;
        }
    }

    return FALSE;
}

/* PC's leaves frames as it is, where Android sets it to NULL */
rwFrameList *_rwFrameListDeinitialize(rwFrameList *frameList)
{
    if (frameList->numFrames)
    {
        RwFree(frameList->frames);
    }

    return frameList;
}

static RwUInt32 FrameListStreamGetSizeActual(const rwFrameList *frameList)
{
    RwUInt32 size;

    size = sizeof(rwStreamFrameList);
    size += frameList->numFrames * sizeof(rwStreamFrame);

    return size;
}

RwUInt32 _rwFrameListStreamGetSize(const rwFrameList *frameList)
{
    RwUInt32 size;
    RwInt32 i;

    size = FrameListStreamGetSizeActual(frameList) + rwCHUNKHEADERSIZE;

    for (i = 0; i < frameList->numFrames; i++)
    {
        RwFrame *frame = frameList->frames[i];

        size += rwCHUNKHEADERSIZE + _rwPluginRegistryGetSize(&frameTKList, frame);
    }

    return size;
}

const rwFrameList *_rwFrameListStreamWrite(const rwFrameList *frameList, RwStream *stream)
{
    rwStreamFrameList fl;
    RwInt32 i;

    if (!RwStreamWriteChunkHeader(stream, rwID_FRAMELIST, _rwFrameListStreamGetSize(frameList)))
    {
        return NULL;
    }

    if (!RwStreamWriteChunkHeader(stream, rwID_STRUCT, FrameListStreamGetSizeActual(frameList)))
    {
        return NULL;
    }

    fl.numFrames = frameList->numFrames;

    RwMemLittleEndian32(&fl, sizeof(fl));

    if (!RwStreamWrite(stream, &fl, sizeof(fl)))
    {
        return NULL;
    }

    for (i = 0; i < frameList->numFrames; i++)
    {
        rwStreamFrame f;
        RwFrame *frame = frameList->frames[i];
        RwFrame *parent;
        RwMatrix *mat;

        mat = &frame->modelling;

        f.right = mat->right;
        f.up = mat->up;
        f.at = mat->at;
        f.pos = mat->pos;

        parent = RwFrameGetParent(frame);
        if (!parent || !_rwFrameListFindFrame(frameList, parent, &f.parentIndex))
        {
            f.parentIndex = -1;
        }

        RwMemRealToFloat32(&f.right, sizeof(f.right));
        RwMemRealToFloat32(&f.up, sizeof(f.up));
        RwMemRealToFloat32(&f.at, sizeof(f.at));
        RwMemRealToFloat32(&f.pos, sizeof(f.pos));
        f.data = rwMatrixGetFlags(mat);
        RwMemLittleEndian32(&f, sizeof(f));

        if (!RwStreamWrite(stream, &f, sizeof(f)))
        {
            return NULL;
        }
    }

    for (i = 0; i < frameList->numFrames; i++)
    {
        RwFrame *frame = frameList->frames[i];

        if (!_rwPluginRegistryWriteDataChunks(&frameTKList, stream, frame))
        {
            return NULL;
        }
    }

    return frameList;
}

#ifdef GTASA_LIBRW_SCENE
/* Children only refer to earlier parents. Inspect them before freeing any
 * roots, including those in a partial list with several independent trees. */
static rwFrameList *discardFrameList(rwFrameList *list, RwInt32 created)
{
    while (created > 0)
    {
        RwFrame *frame = list->frames[--created];
        if (!RwFrameGetParent(frame))
            RwFrameDestroyHierarchy(frame);
    }
    RwFree(list->frames);
    list->frames = NULL;
    list->numFrames = 0;
    return NULL;
}
#endif

rwFrameList *_rwFrameListStreamRead(RwStream *stream, rwFrameList *frameList)
{
    rwStreamFrameList fl;
    RwInt32 i;
    RwUInt32 size;
    RwUInt32 version;

    if (!RwStreamFindChunk(stream, rwID_STRUCT, &size, &version))
    {
        return NULL;
    }

    if ((version >= rwLIBRARYBASEVERSION) && (version <= rwLIBRARYCURRENTVERSION))
    {
        if (RwStreamRead(stream, &fl, sizeof(fl)) != sizeof(fl))
        {
            return NULL;
        }

        RwMemNative32(&fl, sizeof(fl));

#ifdef GTASA_LIBRW_SCENE
        if (size < sizeof(fl) || fl.numFrames <= 0 || (RwUInt32)fl.numFrames > (size - sizeof(fl)) / sizeof(rwStreamFrame))
            return NULL;
#endif
        frameList->numFrames = fl.numFrames;

        frameList->frames = (RwFrame **)RwMalloc(sizeof(RwFrame *) * fl.numFrames, rwMEMHINTDUR_EVENT | rwID_FRAMELIST);
        if (!frameList->frames)
        {
            RWERRORCORE((E_RW_NOMEM, sizeof(RwFrame *) * fl.numFrames));
            return NULL;
        }

        for (i = 0; i < fl.numFrames; i++)
        {
            rwStreamFrame f;
            RwFrame *frame;
            RwMatrix *mat;

#ifdef GTASA_LIBRW_SCENE
            extern int PortLibrwFrame(RwStream *, void *, RwUInt32);
            int imported = PortLibrwFrame(stream, &f, sizeof(f));
            if (imported < 0 || (!imported && RwStreamRead(stream, &f, sizeof(f)) != sizeof(f)))
#else
            if (RwStreamRead(stream, &f, sizeof(f)) != sizeof(f))
#endif
            {
#ifdef GTASA_LIBRW_SCENE
                return discardFrameList(frameList, i);
#else
                RwFree(frameList->frames);
                return NULL;
#endif
            }

            RwMemNative32(&f, sizeof(f));
#ifdef GTASA_LIBRW_SCENE
            if (f.parentIndex < -1 || f.parentIndex >= i)
                return discardFrameList(frameList, i);
#endif
            RwMemFloat32ToReal(&f.right, sizeof(f.right));
            RwMemFloat32ToReal(&f.up, sizeof(f.up));
            RwMemFloat32ToReal(&f.at, sizeof(f.at));
            RwMemFloat32ToReal(&f.pos, sizeof(f.pos));

            frame = RwFrameCreate();
            if (!frame)
            {
#ifdef GTASA_LIBRW_SCENE
                return discardFrameList(frameList, i);
#else
                RwFree(frameList->frames);
                return NULL;
#endif
            }

            mat = &frame->modelling;
            mat->right = f.right;
            mat->up = f.up;
            mat->at = f.at;
            mat->pos = f.pos;

            if (rwMatrixIsOrthonormalPositive(mat, rwFRAMESTREAMORTHONORMALTOLERANCE))
            {
                rwMatrixSetFlags(mat, rwMatrixGetFlags(mat) & ~rwMATRIXINTERNALIDENTITY);
            }
            else
            {
                rwMatrixSetFlags(mat, rwMatrixGetFlags(mat) & ~(rwMATRIXINTERNALIDENTITY | rwMATRIXTYPEMASK));
            }

            frameList->frames[i] = frame;

            if (f.parentIndex >= 0)
            {
                if (_rwFrameListDirtyListUpdate)
                {
                    RwFrameAddChild(frameList->frames[f.parentIndex], frame);
                }
                else
                {
                    RwFrameAddChildNoUpdate(frameList->frames[f.parentIndex], frame);
                }
            }
        }

        for (i = 0; i < fl.numFrames; i++)
        {
            RwFrame *frame = frameList->frames[i];

            if (!_rwPluginRegistryReadDataChunks(&frameTKList, stream, frame))
            {
#ifdef GTASA_LIBRW_SCENE
                return discardFrameList(frameList, fl.numFrames);
#else
                RwFrameDestroyHierarchy(frameList->frames[0]);
                RwFree(frameList->frames);
                return NULL;
#endif
            }
        }

        return frameList;
    }
    else
    {
        RWERRORCORE((E_RW_BADVERSION));
        return NULL;
    }
}

#endif /* GTASA_LIBRW_OBJECT_ABI */
