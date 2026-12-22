#include "RenderWare/src/plcore/babinary.h"
#include "registry.h"
#include "game_records.h"
#include <rpworld.h>
#include <limits.h>
#include <string.h>

/* The game wire format is little endian and independent of pointer size.
 * The supported Linux targets are little endian; chunks need not be aligned. */
static RwUInt32 word(const RwUInt8 *p)
{
    RwUInt32 value;
    memcpy(&value, p, sizeof(value));
    return value;
}

static RwBool valid(RwUInt32 id, const RwUInt8 *p, RwUInt32 size, const void *object)
{
    switch (id) {
    case LIBRW_NIGHT:
        return object && LibrwDecodeGameRecord(id, p, size, ((const RpGeometry *)object)->numVertices, NULL);
    case LIBRW_CAR_ENV: case LIBRW_CAR_SPEC: case LIBRW_BREAK: case LIBRW_EFFECTS: case LIBRW_COLLISION:
        return LibrwDecodeGameRecord(id, p, size, 0, NULL);
    default: return TRUE;
    }
}

/* A skip walks the same chunk boundaries without resolving or invoking plugins. */
static RwBool walkMemory(const RwPluginRegistry *reg, RwStream *stream, RwUInt32 bytes, void *object)
{
    if (!stream || stream->type != rwSTREAMMEMORY) return FALSE;
    RwStreamMemory *mem = &stream->Type.memory;
    const RwUInt32 limit = mem->nSize;
    if (mem->position > limit || bytes > limit - mem->position || (bytes && !mem->memBlock)) return FALSE;
    const RwUInt32 end = mem->position + bytes;
    while (mem->position < end) {
        if (end - mem->position < rwCHUNKHEADERSIZE) return FALSE;
        const RwUInt8 *header = mem->memBlock + mem->position;
        const RwUInt32 id = word(header), size = word(header + 4);
        mem->position += rwCHUNKHEADERSIZE;
        if (size > end - mem->position) return FALSE;
        const RwPluginRegEntry *e = reg ? LibrwRegistryFind(reg, id) : NULL;
        if (!e || !e->readCB) {
            mem->position += size;
            continue;
        }
        if (size > INT_MAX || !valid(id, mem->memBlock + mem->position, size, object)) return FALSE;
        /* Keep stream identity for nested imports, but never expose the next
         * plugin through this callback. Restore the outer limit on failure. */
        const RwUInt32 next = mem->position + size;
        mem->nSize = next;
        RwStream *result = e->readCB(stream, (RwInt32)size, object, e->offset, e->size);
        mem->nSize = limit;
        if (!result || mem->position != next) return FALSE;
    }
    if (!reg) return TRUE;
    for (const RwPluginRegEntry *e = reg->firstRegEntry; e; e = e->nextRegEntry)
        if (e->alwaysCB && !e->alwaysCB(object, e->offset, e->size)) return FALSE;
    return TRUE;
}

RwBool LibrwRegistryReadMemory(const RwPluginRegistry *reg, RwStream *stream, RwUInt32 bytes, void *object)
{
    return reg && object && walkMemory(reg, stream, bytes, object);
}

RwBool LibrwRegistrySkipMemory(RwStream *stream, RwUInt32 bytes)
{
    return walkMemory(NULL, stream, bytes, NULL);
}

static RwBool readChunks(const RwPluginRegistry *reg, RwStream *stream, void *object, RwBool skip)
{
    RwUInt32 remaining, version;
    if (!RwStreamFindChunk(stream, rwID_EXTENSION, &remaining, &version)) return FALSE;
    if (!skip && (version < rwLIBRARYBASEVERSION || version > rwLIBRARYCURRENTVERSION)) {
        RwError error = {rwID_COREPLUGIN, E_RW_BADVERSION};
        RwErrorSet(&error);
        return FALSE;
    }
    if (stream->type == rwSTREAMMEMORY)
        return skip ? LibrwRegistrySkipMemory(stream, remaining)
                    : LibrwRegistryReadMemory(reg, stream, remaining, object);
    while (remaining) {
        RwUInt32 id, bytes;
        if (remaining < rwCHUNKHEADERSIZE || !_rwStreamReadChunkHeader(stream, &id, &bytes, NULL, NULL))
            return FALSE;
        remaining -= rwCHUNKHEADERSIZE;
        if (bytes > remaining) return FALSE;
        const RwPluginRegEntry *e = skip ? NULL : LibrwRegistryFind(reg, id);
        if (e && e->readCB) {
            if (bytes > INT_MAX || !e->readCB(stream, (RwInt32)bytes, object, e->offset, e->size)) return FALSE;
        } else if (!RwStreamSkip(stream, bytes)) return FALSE;
        remaining -= bytes;
    }
    if (!skip) {
        for (const RwPluginRegEntry *e = reg->firstRegEntry; e; e = e->nextRegEntry)
            if (e->alwaysCB && !e->alwaysCB(object, e->offset, e->size)) return FALSE;
    }
    return TRUE;
}

__attribute__((visibility("default")))
const RwPluginRegistry *_rwPluginRegistryReadDataChunks(const RwPluginRegistry *reg, RwStream *stream, void *object)
{
    return readChunks(reg, stream, object, FALSE) ? reg : NULL;
}

__attribute__((visibility("default")))
const RwPluginRegistry *_rwPluginRegistrySkipDataChunks(const RwPluginRegistry *reg, RwStream *stream)
{
    return readChunks(reg, stream, NULL, TRUE) ? reg : NULL;
}
