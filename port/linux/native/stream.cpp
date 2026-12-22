// RwStream: the game's file, memory and custom streams, each of them a rw::Stream that librw reads as its own.
#include "native.h"
extern "C" {
#include "RenderWare/src/plcore/babinary.h"
}
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <new>

namespace {
struct GameStream : rw::Stream {
    RwStreamType type;
    RwStreamAccessType accessType;
    RwInt32 position;
    RwStreamUnion Type;
    RwBool rwOwned;

    RwStream *self() { return reinterpret_cast<RwStream *>(this); }
    rw::uint32 write8(const void *data, rw::uint32 length) { return RwStreamWrite(self(), data, length) ? length : 0; }
    rw::uint32 read8(void *data, rw::uint32 length) { return RwStreamRead(self(), data, length); }
    void seek(rw::int32 offset, rw::int32 whence);
    rw::uint32 tell();
    bool eof();
};
static_assert(sizeof(GameStream) == sizeof(RwStream) && offsetof(RwStream, type) == sizeof(void *), "RwStream");

RwFileFunctions &files() { return RWSRCGLOBAL(fileFuncs); }
bool isFile(const RwStream *s) { return s->type == rwSTREAMFILE || s->type == rwSTREAMFILENAME; }
RwUInt32 left(const RwStreamMemory &m) { return m.position > m.nSize ? 0 : m.nSize - m.position; }

const RwUInt32 growth = 512, memoryHint = rwID_STREAMMODULE | rwMEMHINTDUR_EVENT;

RwUInt32 pack(RwUInt32 version, RwUInt32 build)
{
    return ((version - 0x30000) & 0x3ff00) << 14 | (version & 0x3f) << 16 | (build & 0xffff);
}
}

void GameStream::seek(rw::int32 offset, rw::int32 whence)
{
    if (isFile(self())) files().rwfseek(Type.file.fpFile, offset, whence);
    else if (type == rwSTREAMMEMORY) {
        RwStreamMemory &m = Type.memory;
        const RwInt64 base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? m.position : m.nSize, to = base + offset;
        m.position = to < 0 ? 0 : to > m.nSize ? m.nSize : RwUInt32(to);
    } else if (whence == SEEK_CUR && offset > 0) RwStreamSkip(self(), offset);
}
rw::uint32 GameStream::tell()
{
    return isFile(self()) ? files().rwftell(Type.file.fpFile) : type == rwSTREAMMEMORY ? Type.memory.position : 0;
}
// As a file's: true once a read went past the end, not when one ended at it. A memory stream is then one past its end.
bool GameStream::eof()
{
    return isFile(self()) ? files().rwfeof(Type.file.fpFile) != 0 : type == rwSTREAMMEMORY && Type.memory.position > Type.memory.nSize;
}

NATIVE RwStream *_rwStreamInitialize(RwStream *stream, RwBool owned, RwStreamType type, RwStreamAccessType access,
                                     const void *data)
{
    if (!stream) return NULL;
    GameStream *s = new (stream) GameStream;
    s->type = type;
    s->accessType = access;
    s->position = 0;
    s->rwOwned = owned;
    memset(&s->Type, 0, sizeof(s->Type));
    const bool known = access == rwSTREAMREAD || access == rwSTREAMWRITE || access == rwSTREAMAPPEND;
    switch (type) {
    case rwSTREAMFILE:
        if (files().rwftell(const_cast<void *>(data)) == -1) return NULL;
        s->Type.file.fpFile = const_cast<void *>(data);
        return stream;
    case rwSTREAMFILENAME:
        if (!known) break;
        s->Type.file.fpFile = files().rwfopen(static_cast<const RwChar *>(data), access == rwSTREAMREAD ? "rb" :
                                              access == rwSTREAMWRITE ? "wb" : "ab");
        if (s->Type.file.fpFile) return stream;
        native::error(E_RW_BADOPEN);
        return NULL;
    case rwSTREAMMEMORY: {
        if (!known) break;
        if (access == rwSTREAMWRITE) return stream; // The first write allocates the block.
        const RwMemory *memory = static_cast<const RwMemory *>(data);
        s->Type.memory.memBlock = memory->start;
        s->Type.memory.nSize = memory->length;
        s->Type.memory.position = access == rwSTREAMAPPEND ? memory->length : 0;
        return stream;
    }
    case rwSTREAMCUSTOM:
        memcpy(&s->Type.custom, data, sizeof(RwStreamCustom));
        return stream;
    default:
        native::error(E_RW_INVSTREAMTYPE);
        return NULL;
    }
    native::error(E_RW_INVSTREAMACCESSTYPE);
    return NULL;
}

NATIVE RwStream *RwStreamOpen(RwStreamType type, RwStreamAccessType access, const void *data)
{
    RwStream *s = static_cast<RwStream *>(RwMalloc(sizeof(RwStream), memoryHint));
    if (!s) return NULL;
    if (_rwStreamInitialize(s, TRUE, type, access, data)) return s;
    RwFree(s);
    return NULL;
}

NATIVE RwBool RwStreamClose(RwStream *s, void *data)
{
    RwBool ok = TRUE;
    switch (s->type) {
    case rwSTREAMFILE: break;
    case rwSTREAMFILENAME: ok = files().rwfclose(s->Type.file.fpFile) == 0; break;
    case rwSTREAMMEMORY:
        if (data && s->accessType != rwSTREAMREAD) {
            RwMemory *memory = static_cast<RwMemory *>(data);
            memory->start = s->Type.memory.memBlock;
            memory->length = s->Type.memory.position;
        }
        break;
    case rwSTREAMCUSTOM:
        if (s->Type.custom.sfnclose) s->Type.custom.sfnclose(s->Type.custom.data);
        break;
    default: native::error(E_RW_INVSTREAMTYPE); return FALSE;
    }
    if (s->rwOwned) RwFree(s);
    return ok;
}

NATIVE RwUInt32 RwStreamRead(RwStream *s, void *buffer, RwUInt32 length)
{
    if (isFile(s)) {
        void *file = s->Type.file.fpFile;
        const RwUInt32 got = RwUInt32(files().rwfread(buffer, 1, length, file));
        if (got != length) native::error(files().rwfeof(file) ? E_RW_ENDOFSTREAM : E_RW_READ);
        return got;
    }
    if (s->type == rwSTREAMMEMORY) {
        RwStreamMemory &m = s->Type.memory;
        const RwUInt32 got = length < left(m) ? length : left(m);
        if (got) memcpy(buffer, m.memBlock + m.position, got);
        m.position += got;
        if (got == length) return got;
        native::error(E_RW_ENDOFSTREAM);
        m.position = m.nSize + 1;
        return got;
    }
    if (s->type == rwSTREAMCUSTOM) return s->Type.custom.sfnread(s->Type.custom.data, buffer, length);
    native::error(E_RW_INVSTREAMTYPE);
    return 0;
}

NATIVE RwStream *RwStreamWrite(RwStream *s, const void *buffer, RwUInt32 length)
{
    if (isFile(s)) {
        if (files().rwfwrite(buffer, 1, length, s->Type.file.fpFile) == length) return s;
        native::error(E_RW_WRITE);
        return NULL;
    }
    if (s->type == rwSTREAMMEMORY) {
        RwStreamMemory &m = s->Type.memory;
        if (length > left(m) || !m.memBlock) {
            const RwUInt32 more = length < growth ? growth : length;
            void *block = m.position > m.nSize || more > ~0u - m.nSize ? NULL :
                          m.memBlock ? RwRealloc(m.memBlock, m.nSize + more, memoryHint) :
                          RwMalloc(m.nSize + more, memoryHint);
            if (!block) {
                native::error(E_RW_NOMEM);
                return NULL;
            }
            m.memBlock = static_cast<RwUInt8 *>(block);
            m.nSize += more;
        }
        if (length) memcpy(m.memBlock + m.position, buffer, length);
        m.position += length;
        return s;
    }
    if (s->type == rwSTREAMCUSTOM) return s->Type.custom.sfnwrite(s->Type.custom.data, buffer, length) ? s : NULL;
    native::error(E_RW_INVSTREAMTYPE);
    return NULL;
}

NATIVE RwStream *RwStreamSkip(RwStream *s, RwUInt32 offset)
{
    if (!offset) return s;
    if (isFile(s)) {
        void *file = s->Type.file.fpFile;
        if (!files().rwfseek(file, offset, SEEK_CUR)) return s;
        if (files().rwfeof(file)) native::error(E_RW_ENDOFSTREAM);
        return NULL;
    }
    if (s->type == rwSTREAMMEMORY) {
        RwStreamMemory &m = s->Type.memory;
        if (offset <= left(m)) {
            m.position += offset;
            return s;
        }
        m.position = m.nSize;
        native::error(E_RW_ENDOFSTREAM);
        return NULL;
    }
    if (s->type == rwSTREAMCUSTOM) return s->Type.custom.sfnskip(s->Type.custom.data, offset) ? s : NULL;
    native::error(E_RW_INVSTREAMTYPE);
    return NULL;
}

// The supported targets are little endian, as the files are: words need no conversion.
NATIVE RwStream *RwStreamReadInt16(RwStream *s, RwInt16 *p, RwUInt32 n) { return RwStreamRead(s, p, n) == n ? s : NULL; }
NATIVE RwStream *RwStreamReadInt32(RwStream *s, RwInt32 *p, RwUInt32 n) { return RwStreamRead(s, p, n) == n ? s : NULL; }
NATIVE RwStream *RwStreamReadReal(RwStream *s, RwReal *p, RwUInt32 n) { return RwStreamRead(s, p, n) == n ? s : NULL; }
NATIVE RwStream *RwStreamWriteInt16(RwStream *s, const RwInt16 *p, RwUInt32 n) { return RwStreamWrite(s, p, n); }
NATIVE RwStream *RwStreamWriteInt32(RwStream *s, const RwInt32 *p, RwUInt32 n) { return RwStreamWrite(s, p, n); }
NATIVE RwStream *RwStreamWriteReal(RwStream *s, const RwReal *p, RwUInt32 n) { return RwStreamWrite(s, p, n); }

NATIVE RwBool _rwStreamReadChunkHeader(RwStream *s, RwUInt32 *type, RwUInt32 *length, RwUInt32 *version, RwUInt32 *build)
{
    RwUInt32 mark[3];
    if (RwStreamRead(s, mark, sizeof(mark)) != sizeof(mark)) {
        native::error(E_RW_READ);
        return FALSE;
    }
    const RwUInt32 id = mark[2];
    const bool packed = (id & 0xffff0000) != 0; // An older stream's is a plain version.
    if (type) *type = mark[0];
    if (length) *length = mark[1];
    if (version) *version = packed ? ((id >> 14 & 0x3ff00) + 0x30000) | (id >> 16 & 0x3f) : id << 8;
    if (build) *build = packed ? id & 0xffff : 0;
    return TRUE;
}

NATIVE RwStream *_rwStreamWriteVersionedChunkHeader(RwStream *s, RwInt32 type, RwInt32 size, RwUInt32 version,
                                                    RwUInt32 build)
{
    const RwUInt32 mark[3] = {RwUInt32(type), RwUInt32(size), pack(version, build)};
    return RwStreamWrite(s, mark, sizeof(mark));
}

NATIVE RwBool RwStreamFindChunk(RwStream *s, RwUInt32 type, RwUInt32 *length, RwUInt32 *version)
{
    RwUInt32 id, size, v;
    while (_rwStreamReadChunkHeader(s, &id, &size, &v, NULL)) {
        if (id != type) {
            if (!RwStreamSkip(s, size)) return FALSE;
            continue;
        }
        if (v < rwLIBRARYBASEVERSION || v > rwLIBRARYCURRENTVERSION) {
            native::error(E_RW_BADVERSION);
            return FALSE;
        }
        if (length) *length = size;
        if (version) *version = v;
        return TRUE;
    }
    return FALSE;
}

NATIVE RwStream *RwStreamReadChunkHeaderInfo(RwStream *s, RwChunkHeaderInfo *info)
{
    if (!_rwStreamReadChunkHeader(s, &info->type, &info->length, &info->version, &info->buildNum)) return NULL;
    switch (info->type) {
    case rwID_CAMERA: case rwID_TEXTURE: case rwID_MATERIAL: case rwID_MATLIST: case rwID_ATOMICSECT:
    case rwID_PLANESECT: case rwID_WORLD: case rwID_FRAMELIST: case rwID_GEOMETRY: case rwID_CLUMP: case rwID_LIGHT:
    case rwID_ATOMIC: case rwID_GEOMETRYLIST: info->isComplex = TRUE; break;
    default: info->isComplex = FALSE;
    }
    return s;
}

NATIVE RwUInt32 _rwStringStreamGetSize(const RwChar *text)
{
    return RwUInt32((text ? strlen(text) : 0) + 4) & ~3u;
}
NATIVE const RwChar *_rwStringStreamWrite(const RwChar *text, RwStream *s)
{
    if (!text) text = "";
    const RwUInt32 size = _rwStringStreamGetSize(text), n = RwUInt32(strlen(text)), pad = 0;
    return RwStreamWriteChunkHeader(s, rwID_STRING, size) && (!n || RwStreamWrite(s, text, n)) &&
           RwStreamWrite(s, &pad, size - n) ? text : NULL;
}
