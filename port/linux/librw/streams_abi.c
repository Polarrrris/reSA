#include "streams_abi.h"
#include "RenderWare/src/plcore/babinary.h"
#include <stdio.h>
#include <string.h>

/* These are PC-layout streams, never native librw stream objects. */
static LibrwStreamsHost services;
static void streamError(RwInt32 code)
{
    if (services.error) services.error(code);
}
STREAMS_ABI void LibrwBindStreams(const LibrwStreamsHost *host)
{
    services = host ? *host : (LibrwStreamsHost){0};
}

#define RwFopen(_name, _mode) (services.files->rwfopen(_name, _mode))
#define RwFclose(_fptr) (services.files->rwfclose(_fptr))
#define RwFread(_addr, _size, _count, _fptr) (services.files->rwfread(_addr, _size, _count, _fptr))
#define RwFwrite(_addr, _size, _count, _fptr) (services.files->rwfwrite(_addr, _size, _count, _fptr))
#define RwFeof(_fptr) (services.files->rwfeof(_fptr))
#define RwFseek(_fptr, _offset, _origin) (services.files->rwfseek(_fptr, _offset, _origin))
#define RwFtell(_fptr) (services.files->rwftell(_fptr))

static RwStream *StreamFileInitialize(RwStream *stream, const void *pData)
{
    void *file = (void *)pData;

    /* the file functions take a non-const pointer */


    /* RwFtell fails on a handle that isn't an open file */
    if (RwFtell(file) == -1)
    {
        return NULL;
    }

    stream->Type.file.fpFile = file;

    return stream;
}

/* The result NULL at its declaration and set only once the file is open, and StreamMemoryInitialize's set in each case
   and returned once (Android starts it at stream and sets NULL in the default case): RwStreamOpen, which inlines both,
   keeps it in esi and clears it at the start of each case as the original does only this way */
static RwStream *StreamFileNameInitialize(RwStream *stream, RwStreamAccessType accessType, const void *pData)
{
    RwStream *result = NULL;
    void *fp;
    const RwChar *cpFile = (const RwChar *)pData;

    switch (accessType)
    {
    case rwSTREAMREAD:
        fp = RwFopen(cpFile, "rb");
        break;
    case rwSTREAMWRITE:
        fp = RwFopen(cpFile, "wb");
        break;
    case rwSTREAMAPPEND:
        fp = RwFopen(cpFile, "ab");
        break;
    default:
        streamError(E_RW_INVSTREAMACCESSTYPE);
        fp = NULL;
        break;
    }

    if (fp)
    {
        stream->Type.file.fpFile = fp;
        result = stream;
    }
    else
    {
        /* PC's says which file it couldn't open, where Android's returns NULL without a word */
        streamError(E_RW_BADOPEN);
    }

    return result;
}

static RwStream *StreamMemoryInitialize(RwStream *stream, RwStreamAccessType accessType, const void *pData)
{
    const RwMemory *mepMem = (const RwMemory *)pData;
    RwStream *result = NULL;

    switch (accessType)
    {
    case rwSTREAMREAD:
        stream->Type.memory.position = 0;
        stream->Type.memory.nSize = mepMem->length;
        stream->Type.memory.memBlock = mepMem->start;
        result = stream;
        break;
    case rwSTREAMWRITE:
        /* the block is allocated on the first write */
        stream->Type.memory.position = 0;
        stream->Type.memory.nSize = 0;
        stream->Type.memory.memBlock = NULL;
        result = stream;
        break;
    case rwSTREAMAPPEND:
        stream->Type.memory.position = mepMem->length;
        stream->Type.memory.nSize = mepMem->length;
        stream->Type.memory.memBlock = mepMem->start;
        result = stream;
        break;
    default:
        streamError(E_RW_INVSTREAMACCESSTYPE);
        break;
    }

    return result;
}

static RwStream *StreamCustomInitialize(RwStream *stream, const void *pData)
{
    memcpy(&stream->Type.custom, pData, sizeof(RwStreamCustom));

    return stream;
}

STREAMS_ABI RwStream *_rwStreamInitialize(RwStream *stream, RwBool rwOwned, RwStreamType type, RwStreamAccessType accessType,
                              const void *pData)
{
    /* Android's text sets it to NULL in the default case instead, which doesn't match under VC6. libGTASA's line
       table has this form: the cases' calls are on lines 403, 407, 411 and 415 and the default's RWERROR on 419
       (`case:`, the call, `break;` and a blank line each), the function's closing brace on 424, so the default has
       only the error and its break, with the switch's brace and a blank line before the return. The DWARF also gives
       each helper its own result local (rwnull) */
    RwStream *result = NULL;

    if (!stream)
    {
        return NULL;
    }

    stream->type = type;
    stream->accessType = accessType;
    stream->rwOwned = rwOwned;

    switch (type)
    {
    case rwSTREAMFILE:
        result = StreamFileInitialize(stream, pData);
        break;
    case rwSTREAMFILENAME:
        result = StreamFileNameInitialize(stream, accessType, pData);
        break;
    case rwSTREAMMEMORY:
        result = StreamMemoryInitialize(stream, accessType, pData);
        break;
    case rwSTREAMCUSTOM:
        result = StreamCustomInitialize(stream, pData);
        break;
    default:
        streamError(E_RW_INVSTREAMTYPE);
        break;
    }

    return result;
}

STREAMS_ABI RwUInt32 RwStreamRead(RwStream *stream, void *buffer, RwUInt32 length)
{
    switch (stream->type)
    {
    case rwSTREAMFILE:
    case rwSTREAMFILENAME:
    {
        void *fp = stream->Type.file.fpFile;
        RwUInt32 nBytesRead = (RwUInt32)RwFread(buffer, 1, length, fp);

        if (nBytesRead != length)
        {
            if (RwFeof(fp))
            {
                streamError(E_RW_ENDOFSTREAM);
            }
            else
            {
                streamError(E_RW_READ);
            }
        }

        return nBytesRead;
    }
    case rwSTREAMMEMORY:
    {
        RwStreamMemory *smpMem = &stream->Type.memory;

        /* a short read: only what's left */
        if (smpMem->position > smpMem->nSize) {
            streamError(E_RW_ENDOFSTREAM);
            return 0;
        }
        if (length > (smpMem->nSize - smpMem->position))
        {
            length = smpMem->nSize - smpMem->position;
            streamError(E_RW_ENDOFSTREAM);
        }

        if (length) memcpy(buffer, smpMem->memBlock + smpMem->position, length);
        smpMem->position += length;

        return length;
    }
    case rwSTREAMCUSTOM:
        return stream->Type.custom.sfnread(stream->Type.custom.data, buffer, length);
    default:
        streamError(E_RW_INVSTREAMTYPE);
        return 0;
    }
}

STREAMS_ABI RwStream *RwStreamWrite(RwStream *stream, const void *buffer, RwUInt32 length)
{
    switch (stream->type)
    {
    case rwSTREAMFILE:
    case rwSTREAMFILENAME:
    {
        void *fp = stream->Type.file.fpFile;
        RwUInt32 nBytesWritten = (RwUInt32)RwFwrite(buffer, 1, length, fp);

        if (nBytesWritten != length)
        {
            streamError(E_RW_WRITE);
            return NULL;
        }

        return stream;
    }
    case rwSTREAMMEMORY:
    {
        RwStreamMemory *smpMem = &stream->Type.memory;

        if (smpMem->position > smpMem->nSize || length > (RwUInt32)-1 - smpMem->position) {
            streamError(E_RW_NOMEM);
            return NULL;
        }
        if (!smpMem->memBlock)
        {
            smpMem->memBlock = (RwUInt8 *)services.malloc(rwSTREAMSTACKSIZE, rwID_STREAMMODULE | rwMEMHINTDUR_EVENT);
            if (!smpMem->memBlock)
            {
                streamError(E_RW_NOMEM);
                return NULL;
            }

            smpMem->nSize = rwSTREAMSTACKSIZE;
        }

        /* grow the block by at least rwSTREAMSTACKSIZE */
        if ((smpMem->nSize - smpMem->position) < length)
        {
            RwUInt32 growth = length < rwSTREAMSTACKSIZE ? rwSTREAMSTACKSIZE : length;
            RwUInt32 nAllocSize;
            if (growth > (RwUInt32)-1 - smpMem->nSize) {
                streamError(E_RW_NOMEM);
                return NULL;
            }
            nAllocSize = smpMem->nSize + growth;
            void *pData = services.realloc(smpMem->memBlock, nAllocSize,
                                    rwID_STREAMMODULE | rwMEMHINTDUR_EVENT | rwMEMHINTFLAG_RESIZABLE);

            if (!pData)
            {
                streamError(E_RW_NOMEM);
                return NULL;
            }

            smpMem->memBlock = (RwUInt8 *)pData;
            smpMem->nSize = nAllocSize;
        }

        if (length) memcpy(smpMem->memBlock + smpMem->position, buffer, length);
        smpMem->position += length;

        return stream;
    }
    case rwSTREAMCUSTOM:
        if (!stream->Type.custom.sfnwrite(stream->Type.custom.data, buffer, length))
        {
            return NULL;
        }

        return stream;
    default:
        streamError(E_RW_INVSTREAMTYPE);
        return NULL;
    }
}

/* The file case keeps its result in a local, returned once: VC6 then saves edi only in that case, as the original
   does (with a return in each branch it pushes edi on entry) */
STREAMS_ABI RwStream *RwStreamSkip(RwStream *stream, RwUInt32 offset)
{
    if (offset == 0)
    {
        return stream;
    }

    switch (stream->type)
    {
    case rwSTREAMFILE:
    case rwSTREAMFILENAME:
    {
        void *fp = stream->Type.file.fpFile;
        RwStream *result;

        if (RwFseek(fp, offset, SEEK_CUR))
        {
            if (RwFeof(fp))
            {
                streamError(E_RW_ENDOFSTREAM);
            }

            result = NULL;
        }
        else
        {
            result = stream;
        }

        return result;
    }
    case rwSTREAMMEMORY:
    {
        RwStreamMemory *smpMem = &stream->Type.memory;

        if (smpMem->position > smpMem->nSize || offset > smpMem->nSize - smpMem->position)
        {
            smpMem->position = smpMem->nSize;
            streamError(E_RW_ENDOFSTREAM);
            return NULL;
        }

        smpMem->position += offset;

        return stream;
    }
    case rwSTREAMCUSTOM:
        if (!stream->Type.custom.sfnskip(stream->Type.custom.data, offset))
        {
            return NULL;
        }

        return stream;
    default:
        streamError(E_RW_INVSTREAMTYPE);
        return NULL;
    }
}

STREAMS_ABI RwBool RwStreamClose(RwStream *stream, void *pData)
{
    RwBool result;

    switch (stream->type)
    {
    case rwSTREAMFILE:
        result = TRUE;
        break;
    case rwSTREAMFILENAME:
        result = (RwFclose(stream->Type.file.fpFile) == 0);
        break;
    case rwSTREAMMEMORY:
    {
        RwMemory *mepMem = (RwMemory *)pData;

        if (stream->accessType != rwSTREAMREAD)
        {
            if (mepMem)
            {
                mepMem->start = stream->Type.memory.memBlock;
                mepMem->length = stream->Type.memory.position;
            }
        }

        result = TRUE;
        break;
    }
    case rwSTREAMCUSTOM:
        if (stream->Type.custom.sfnclose)
        {
            stream->Type.custom.sfnclose(stream->Type.custom.data);
        }

        result = TRUE;
        break;
    default:
        streamError(E_RW_INVSTREAMTYPE);
        return FALSE;
    }

    if (stream->rwOwned)
    {
        services.release(stream);
    }

    return result;
}

STREAMS_ABI RwStream *RwStreamOpen(RwStreamType type, RwStreamAccessType accessType, const void *pData)
{
    RwStream *stream = services.allocate ? services.allocate() : NULL;

    if (!stream) return NULL;

    /* one return, as libGTASA's has it (its epilogue on bastream.cpp 884's return row, and r4, the stream, set to NULL
     * in the failure arm) */
    if (!_rwStreamInitialize(stream, TRUE, type, accessType, pData))
    {
        services.release(stream);
        stream = NULL;
    }

    return stream;
}

#define RWLIBRARYIDPACK(_version, _buildNum) \
    ((((((_version) - 0x30000) & 0x3ff00) << 14) | (((_version) & 0x3f) << 16) | ((_buildNum) & 0xffff)))

/* RWLIBRARYIDPACK's reverse, for _rwStreamReadChunkHeader: whether an id is packed (an older stream's is a plain
   version, 0x300 for 3.0.0, in the bottom half), an older id's version in rwLIBRARYCURRENTVERSION's form, and a packed
   id's version and build */
#define RWLIBRARYIDISPACKED(_libraryID) ((_libraryID) & 0xffff0000)  /* real name unknown */
#define RWLIBRARYIDOLDVERSION(_libraryID) ((_libraryID) << 8)  /* real name unknown */
#define RWLIBRARYIDUNPACKVERSION(_libraryID) \
    (((((_libraryID) >> 14) & 0x3ff00) + 0x30000) | (((_libraryID) >> 16) & 0x3f))  /* real name unknown */
#define RWLIBRARYIDUNPACKBUILDNUM(_libraryID) ((_libraryID) & 0xffff)  /* real name unknown */

/* RwStreamWriteReal's buffer for the reals converted to little-endian floats, written a buffer at a time */
#define rwSTREAMREALBUFFERSIZE 256  /* real name unknown */

typedef struct __rwMark _rwMark;

struct __rwMark
{
    RwUInt32 type;
    RwUInt32 length;
    RwUInt32 libraryID;
};

static RwBool ChunkIsComplex(RwChunkHeaderInfo *chunkHeaderInfo);

/* PC fills in a whole RwChunkHeaderInfo here, unlike Android, and calls ChunkIsComplex for it, throwing the answer away */
STREAMS_ABI RwBool _rwStreamReadChunkHeader(RwStream *stream, RwUInt32 *type, RwUInt32 *length, RwUInt32 *version,
                                RwUInt32 *buildNum)
{
    _rwMark mark;
    RwChunkHeaderInfo chunkHeaderInfo;

    if (RwStreamRead(stream, &mark, sizeof(_rwMark)) != sizeof(_rwMark))
    {
        streamError(E_RW_READ);
        return FALSE;
    }

    (void)RwMemNative32(&mark, sizeof(mark));

    chunkHeaderInfo.type = mark.type;
    chunkHeaderInfo.length = mark.length;
    /* older streams store a plain version number (its top half clear) and no build number; newer ones pack both
       (RWLIBRARYIDPACK) */
    if (!RWLIBRARYIDISPACKED(mark.libraryID))
    {
        chunkHeaderInfo.version = RWLIBRARYIDOLDVERSION(mark.libraryID);
        chunkHeaderInfo.buildNum = 0;
    }
    else
    {
        chunkHeaderInfo.version = RWLIBRARYIDUNPACKVERSION(mark.libraryID);
        chunkHeaderInfo.buildNum = RWLIBRARYIDUNPACKBUILDNUM(mark.libraryID);
    }
    chunkHeaderInfo.isComplex = ChunkIsComplex(&chunkHeaderInfo);

    if (type)
    {
        *type = chunkHeaderInfo.type;
    }
    if (length)
    {
        *length = chunkHeaderInfo.length;
    }
    if (buildNum)
    {
        *buildNum = chunkHeaderInfo.buildNum;
    }
    if (version)
    {
        *version = chunkHeaderInfo.version;
    }

    return TRUE;
}

/* The chunk types that hold other chunks: camera, texture, material, material list, atomic sector, plane sector, world,
   frame list, geometry, clump, light, atomic and geometry list. Each case returns on its own, as the original's jump table
   has an entry for every type from rwID_STRUCT to rwID_GEOMETRYLIST; listed together, they give a table of bytes into a
   table of two */
/* auto_inline(off) is only for the drafts that call it: cl inlines it into them, where the original calls it */

static RwBool ChunkIsComplex(RwChunkHeaderInfo *chunkHeaderInfo)
{
    switch (chunkHeaderInfo->type)
    {
    case rwID_STRUCT:
        return FALSE;
    case rwID_STRING:
        return FALSE;
    case rwID_EXTENSION:
        return FALSE;
    case rwID_CAMERA:
        return TRUE;
    case rwID_TEXTURE:
        return TRUE;
    case rwID_MATERIAL:
        return TRUE;
    case rwID_MATLIST:
        return TRUE;
    case rwID_ATOMICSECT:
        return TRUE;
    case rwID_PLANESECT:
        return TRUE;
    case rwID_WORLD:
        return TRUE;
    case rwID_SPLINE:
        return FALSE;
    case rwID_MATRIX:
        return FALSE;
    case rwID_FRAMELIST:
        return TRUE;
    case rwID_GEOMETRY:
        return TRUE;
    case rwID_CLUMP:
        return TRUE;
    case rwID_LIGHT:
        return TRUE;
    case rwID_UNICODESTRING:
        return FALSE;
    case rwID_ATOMIC:
        return TRUE;
    case rwID_TEXTURENATIVE:
        return FALSE;
    case rwID_TEXDICTIONARY:
        return FALSE;
    case rwID_ANIMDATABASE:
        return FALSE;
    case rwID_IMAGE:
        return FALSE;
    case rwID_SKINANIMATION:
        return FALSE;
    case rwID_GEOMETRYLIST:
        return TRUE;
    }

    return FALSE;
}


STREAMS_ABI RwStream *_rwStreamWriteVersionedChunkHeader(RwStream *stream, RwInt32 type, RwInt32 size, RwUInt32 version,
                                             RwUInt32 buildNum)
{
    _rwMark mark;
    RwStream *streamRet;

    mark.type = type;
    mark.length = size;
    mark.libraryID = RWLIBRARYIDPACK(version, buildNum);
    (void)RwMemLittleEndian32(&mark, sizeof(mark));

    streamRet = RwStreamWrite(stream, &mark, sizeof(mark));

    return streamRet;
}

STREAMS_ABI RwBool RwStreamFindChunk(RwStream *stream, RwUInt32 type, RwUInt32 *lengthOut, RwUInt32 *versionOut)
{
    RwUInt32 readType;
    RwUInt32 readLength;
    RwUInt32 readVersion;

    /* PC has no test of the other chunk types here, where Android stops at one past rwID_ATOMIC that isn't 0x2b */
    while (_rwStreamReadChunkHeader(stream, &readType, &readLength, &readVersion, NULL))
    {
        if (readType == type)
        {
            if (readVersion < rwLIBRARYBASEVERSION)
            {
                streamError(E_RW_BADVERSION);
                return FALSE;
            }

            /* PC refuses a version newer than its own, where Android clamps it */
            if (readVersion > rwLIBRARYCURRENTVERSION)
            {
                streamError(E_RW_BADVERSION);
                return FALSE;
            }

            if (lengthOut)
            {
                *lengthOut = readLength;
            }
            if (versionOut)
            {
                *versionOut = readVersion;
            }

            return TRUE;
        }

        if (!RwStreamSkip(stream, readLength))
        {
            return FALSE;
        }
    }

    return FALSE;
}

STREAMS_ABI RwStream *RwStreamWriteReal(RwStream *stream, const RwReal *reals, RwUInt32 numBytes)
{
    RwUInt8 convertBuffer[rwSTREAMREALBUFFERSIZE];

    while (numBytes != 0)
    {
        RwUInt32 bytesToWrite = (numBytes >= sizeof(convertBuffer)) ? sizeof(convertBuffer) : numBytes;

        memcpy(convertBuffer, reals, bytesToWrite);
        (void)RwMemRealToFloat32(convertBuffer, bytesToWrite);
        (void)RwMemLittleEndian32(convertBuffer, bytesToWrite);

        if (!RwStreamWrite(stream, convertBuffer, bytesToWrite))
        {
            return NULL;
        }

        numBytes -= bytesToWrite;
        reals = (const RwReal *)(((const RwUInt8 *)reals) + bytesToWrite);
    }

    return stream;
}

STREAMS_ABI RwStream *RwStreamWriteInt32(RwStream *stream, const RwInt32 *ints, RwUInt32 numBytes)
{
    return RwStreamWrite(stream, ints, numBytes);
}

STREAMS_ABI RwStream *RwStreamWriteInt16(RwStream *stream, const RwInt16 *ints, RwUInt32 numBytes)
{
    return RwStreamWrite(stream, ints, numBytes);
}

STREAMS_ABI RwStream *RwStreamReadInt16(RwStream *stream, RwInt16 *ints, RwUInt32 numBytes)
{
    if (RwStreamRead(stream, ints, numBytes) != numBytes)
    {
        streamError(E_RW_READ);
        return NULL;
    }

    (void)RwMemNative16(ints, numBytes);

    return stream;
}

STREAMS_ABI RwStream *RwStreamReadReal(RwStream *stream, RwReal *reals, RwUInt32 numBytes)
{
    if (RwStreamRead(stream, reals, numBytes) != numBytes)
    {
        streamError(E_RW_READ);
        return NULL;
    }

    (void)RwMemNative32(reals, numBytes);
    (void)RwMemFloat32ToReal(reals, numBytes);

    return stream;
}

STREAMS_ABI RwStream *RwStreamReadInt32(RwStream *stream, RwInt32 *ints, RwUInt32 numBytes)
{
    if (RwStreamRead(stream, ints, numBytes) != numBytes)
    {
        streamError(E_RW_READ);
        return NULL;
    }

    (void)RwMemNative32(ints, numBytes);

    return stream;
}

STREAMS_ABI RwStream *RwStreamReadChunkHeaderInfo(RwStream *stream, RwChunkHeaderInfo *chunkHeaderInfo)
{
    RwUInt32 readType, readLength, readVersion, readBuildNum;

    if (!_rwStreamReadChunkHeader(stream, &readType, &readLength, &readVersion, &readBuildNum))
    {
        return NULL;
    }

    chunkHeaderInfo->type = readType;
    chunkHeaderInfo->length = readLength;
    chunkHeaderInfo->version = readVersion;
    chunkHeaderInfo->buildNum = readBuildNum;
    chunkHeaderInfo->isComplex = ChunkIsComplex(chunkHeaderInfo);

    return stream;
}
