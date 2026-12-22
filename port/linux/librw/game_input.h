#pragma once
#include <rwcore.h>
#include "game_records.h"

// The backing memory is valid only during the synchronous import. File and
// custom streams need a private copy, released on every early return.
class LibrwGameInput {
    RwUInt8 *owned;
    LibrwGameInput(const LibrwGameInput &);
    LibrwGameInput &operator=(const LibrwGameInput &);
public:
    LibrwGameRecord record;
    LibrwGameInput() : owned(NULL) {}
    ~LibrwGameInput() { if (owned) RwFree(owned); }
    bool read(RwStream *stream, RwInt32 length, RwUInt32 id, RwInt32 vertices = 0)
    {
        if (!stream || length < 4 || owned) return false;
        const RwUInt32 size = length;
        if (stream->type == rwSTREAMMEMORY) {
            RwStreamMemory &mem = stream->Type.memory;
            if (!mem.memBlock || mem.position > mem.nSize || size > mem.nSize - mem.position ||
                !LibrwDecodeGameRecord(id, mem.memBlock + mem.position, size, vertices, &record)) return false;
            mem.position += size;
            return true;
        }
        if ((id == LIBRW_CAR_ENV && size != 24) || (id == LIBRW_CAR_SPEC && size != 28) ||
            (id == LIBRW_COLLISION && size > 16384) || (id == LIBRW_BREAK && size > 56 + 108 * 65535) ||
            (id == LIBRW_NIGHT && size != 4 && (vertices < 0 || size != 4 + 4ull * vertices))) return false;
        owned = static_cast<RwUInt8 *>(RwMalloc(size, rwMEMHINTDUR_FUNCTION));
        return owned && RwStreamRead(stream, owned, size) == size &&
               LibrwDecodeGameRecord(id, owned, size, vertices, &record);
    }
};
