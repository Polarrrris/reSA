#include "RenderWare/src/plcore/babinary.h"
#include "RenderWare/src/plcore/batkreg.h"
#include "registry.h"
#include "game_records.h"
#include <rpworld.h>
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* This test supplies an in-memory stream and the host allocator, never files. */
static RwGlobals globals;
static unsigned instances, allocations;
static int allocationFailure, callbackFailure, events[64], eventCount, alwaysCount;
static void *allocate(size_t bytes, RwUInt32 hint)
{
    (void)hint;
    if (allocationFailure)
        return NULL;
    void *p = malloc(bytes);
    if (p)
        ++allocations;
    return p;
}
static void release(void *p)
{
    if (p) {
        --allocations;
        free(p);
    }
}
RwUInt32 _rwGetNumEngineInstances(void) { return instances; }
RwInt32 _rwerror(RwInt32 code, ...) { return code; }
RwError *RwErrorSet(RwError *code) { return code; }

typedef struct TestStream {
    RwStream base;
    unsigned char bytes[1024];
    unsigned pos, end;
    int failWrite;
} TestStream;
static RwStream *stream(TestStream *s) { return (RwStream *)s; }
RwUInt32 RwStreamRead(RwStream *opaque, void *buffer, RwUInt32 bytes)
{
    if (opaque->type == rwSTREAMMEMORY) {
        RwStreamMemory *mem = &opaque->Type.memory;
        assert(mem->position <= mem->nSize);
        if (bytes > mem->nSize - mem->position) bytes = mem->nSize - mem->position;
        memcpy(buffer, mem->memBlock + mem->position, bytes);
        mem->position += bytes;
        return bytes;
    }
    TestStream *s = (TestStream *)opaque;
    if (bytes > s->end - s->pos)
        return 0;
    memcpy(buffer, s->bytes + s->pos, bytes);
    s->pos += bytes;
    return bytes;
}
RwStream *RwStreamWrite(RwStream *opaque, const void *buffer, RwUInt32 bytes)
{
    TestStream *s = (TestStream *)opaque;
    if (s->failWrite || bytes > sizeof(s->bytes) - s->pos)
        return NULL;
    memcpy(s->bytes + s->pos, buffer, bytes);
    s->pos += bytes;
    s->end = s->pos;
    return opaque;
}
RwStream *RwStreamSkip(RwStream *opaque, RwUInt32 bytes)
{
    if (opaque->type == rwSTREAMMEMORY) {
        RwStreamMemory *mem = &opaque->Type.memory;
        if (bytes > mem->nSize - mem->position) return NULL;
        mem->position += bytes;
        return opaque;
    }
    TestStream *s = (TestStream *)opaque;
    if (bytes > s->end - s->pos)
        return NULL;
    s->pos += bytes;
    return opaque;
}
RwBool _rwStreamReadChunkHeader(RwStream *s, RwUInt32 *type, RwUInt32 *length, RwUInt32 *version, RwUInt32 *build)
{
    RwUInt32 h[3];
    (void)build;
    if (RwStreamRead(s, h, sizeof(h)) != sizeof(h))
        return FALSE;
    if (type)
        *type = h[0];
    if (length)
        *length = h[1];
    if (version)
        *version = h[2];
    return TRUE;
}
RwStream *_rwStreamWriteVersionedChunkHeader(RwStream *s, RwInt32 type, RwInt32 length, RwUInt32 version,
                                             RwUInt32 build)
{
    RwUInt32 h[3] = {type, length, version};
    (void)build;
    return RwStreamWrite(s, h, sizeof(h));
}
RwBool RwStreamFindChunk(RwStream *s, RwUInt32 wanted, RwUInt32 *length, RwUInt32 *version)
{
    RwUInt32 type, len, ver;
    while (_rwStreamReadChunkHeader(s, &type, &len, &ver, NULL)) {
        if (type == wanted) {
            if (length)
                *length = len;
            if (version)
                *version = ver;
            return TRUE;
        }
        if (!RwStreamSkip(s, len))
            return FALSE;
    }
    return FALSE;
}
static void *construct(void *object, RwInt32 offset, RwInt32 size)
{
    events[eventCount++] = size;
    if (callbackFailure == size)
        return NULL;
    memset((char *)object + offset, size, size);
    return object;
}
static void *destruct(void *object, RwInt32 offset, RwInt32 size)
{
    (void)offset;
    events[eventCount++] = -size;
    return object;
}
static void *copy(void *dst, const void *src, RwInt32 offset, RwInt32 size)
{
    events[eventCount++] = size + 10;
    memcpy((char *)dst + offset, (const char *)src + offset, size);
    return dst;
}
static RwInt32 chunkSize(const void *obj, RwInt32 offset, RwInt32 size)
{
    (void)obj;
    (void)offset;
    return size;
}
static RwStream *writeChunk(RwStream *s, RwInt32 length, const void *obj, RwInt32 offset, RwInt32 size)
{
    (void)size;
    return callbackFailure ? NULL : RwStreamWrite(s, (const char *)obj + offset, length);
}
static RwStream *readChunk(RwStream *s, RwInt32 length, void *obj, RwInt32 offset, RwInt32 size)
{
    if (callbackFailure || length != size)
        return NULL;
    return RwStreamRead(s, (char *)obj + offset, length) == (unsigned)length ? s : NULL;
}
static RwBool always(void *obj, RwInt32 offset, RwInt32 size)
{
    (void)obj;
    (void)offset;
    (void)size;
    ++alwaysCount;
    return !callbackFailure;
}
static void header(TestStream *s, unsigned type, unsigned length)
{
    assert(RwStreamWriteChunkHeader(stream(s), type, length));
}

static RwBool rights(void *object, RwInt32 offset, RwInt32 bytes, RwUInt32 value)
{
    return object && offset == sizeof(RwFrame) && bytes == 1 && value == 71;
}

static int calls, shortRead;
static RwStream *consume(RwStream *s, RwInt32 length, void *obj, RwInt32 offset, RwInt32 size)
{
    (void)obj; (void)offset; (void)size;
    ++calls;
    assert(s->Type.memory.position + length == s->Type.memory.nSize);
    if (!shortRead) s->Type.memory.position += length;
    return callbackFailure ? NULL : s;
}

static RwStream *nested(RwStream *s, RwInt32 length, void *obj, RwInt32 offset, RwInt32 size)
{
    (void)offset; (void)size;
    RwStreamMemory *mem = &s->Type.memory;
    RwUInt32 end = mem->position + length;
    assert(end == mem->nSize);
    ++calls;
    if (!_rwPluginRegistryReadDataChunks(obj, s, obj)) return NULL;
    unsigned char extra;
    assert(mem->nSize == end && !RwStreamRead(s, &extra, 1));
    return s;
}

static void memoryBridge(void)
{
    RwPluginRegistry table = {0};
    RwPluginRegEntry outer = {0}, inner = {0};
    table.firstRegEntry = &outer;
    table.lastRegEntry = outer.nextRegEntry = &inner;
    outer.pluginID = 7;
    outer.readCB = nested;
    inner.pluginID = 8;
    inner.readCB = consume;
    inner.alwaysCB = always;
    /* Start unaligned, skip an unknown chunk, then read a nested extension.
     * The following empty extension is outside both callback spans. */
    RwUInt32 words[] = {rwID_EXTENSION, 56, rwLIBRARYCURRENTVERSION, 99, 4, 0, 0,
                        7, 28, 0, rwID_EXTENSION, 16, rwLIBRARYCURRENTVERSION, 8, 4, 0, 1,
                        rwID_EXTENSION, 0, rwLIBRARYCURRENTVERSION};
    RwUInt8 bytes[1 + sizeof(words)];
    RwStream s = {0};
    s.type = rwSTREAMMEMORY;
    RwStreamMemory *mem = &s.Type.memory;
    mem->memBlock = bytes;
    mem->nSize = sizeof(bytes);
    memcpy(bytes + 1, words, sizeof(words));
    mem->position = 1;
    calls = alwaysCount = 0;
    assert(_rwPluginRegistryReadDataChunks(&table, &s, &table));
    assert(calls == 2 && alwaysCount == 2 && mem->position == 69 && mem->nSize == sizeof(bytes));
    assert(_rwPluginRegistryReadDataChunks(&table, &s, &table));
    assert(alwaysCount == 3 && mem->position == sizeof(bytes));
    mem->position = 1;
    assert(_rwPluginRegistrySkipDataChunks(&table, &s) && mem->position == 69);
    assert(calls == 2 && alwaysCount == 3);
    /* Inner chunk would reach the next extension. Neither always callback runs. */
    words[14] = 5;
    memcpy(bytes + 1, words, sizeof(words));
    mem->position = 1;
    assert(!_rwPluginRegistryReadDataChunks(&table, &s, &table));
    assert(calls == 3 && alwaysCount == 3 && mem->nSize == sizeof(bytes));
    words[8] = 29;
    memcpy(bytes + 1, words, sizeof(words));
    mem->position = 1;
    assert(!_rwPluginRegistrySkipDataChunks(&table, &s));
    assert(calls == 3 && alwaysCount == 3 && mem->nSize == sizeof(bytes));
    alwaysCount = 0;
}

static void expectRecord(RwUInt32 *data, RwUInt32 id, RwUInt32 length, RwBool accepted)
{
    RwPluginRegistry table = {0};
    RwPluginRegEntry entry = {0};
    table.firstRegEntry = table.lastRegEntry = &entry;
    entry.readCB = consume;
    entry.pluginID = data[0] = 0x0253f200 | id;
    data[1] = length;
    RwStream stream = {0};
    stream.type = rwSTREAMMEMORY;
    stream.Type.memory.memBlock = (RwUInt8 *)data;
    stream.Type.memory.nSize = 12 + length;
    RpGeometry geometry = {0};
    geometry.numVertices = 3;
    calls = 0;
    assert(LibrwRegistryReadMemory(&table, &stream, 12 + length, &geometry) == accepted);
    assert(calls == (accepted ? 1 : 0));
}

static void recordBounds(void)
{
    RwUInt32 data[64] = {0};
    RwUInt32 *payload = data + 3;
    /* One vertex, one triangle and one group. All three indices and the group ID are zero. */
    payload[0] = payload[2] = payload[6] = payload[9] = 1;
    expectRecord(data, 0xfd, 164, TRUE);
    payload[20] = 1;
    expectRecord(data, 0xfd, 164, FALSE);
    payload[20] = 0;
    payload[21] = 1u << 16;
    expectRecord(data, 0xfd, 164, FALSE);
    memset(data, 0, sizeof(data));
    payload[0] = 1;
    expectRecord(data, 0xf9, 12, FALSE); /* Three vertices require three colours. */
    payload[5] = 4;
    expectRecord(data, 0xf8, 28, TRUE);
    payload[5] = UINT_MAX;
    expectRecord(data, 0xf8, 28, FALSE);
    memcpy(payload, "COL3", 4);
    payload[1] = 56;
    expectRecord(data, 0xfa, 64, FALSE);
    payload[1] = 112;
    expectRecord(data, 0xfa, 120, TRUE);
    payload[1] = 113;
    expectRecord(data, 0xfa, 120, FALSE);
}

static void decodedRecords(void)
{
    RwUInt8 bytes[161] = {0};
    RwUInt8 *p = bytes + 1;
    LibrwGameRecord record;
    const float env[6] = {2, -1, 4, 8, 0.75f, 123};
    memcpy(p, env, 24);
    assert(LibrwDecodeGameRecord(LIBRW_CAR_ENV, p, 24, 0, &record));
    assert(record.env.scaleX == 2 && record.env.scaleY == -1 && record.env.translationX == 4 &&
           record.env.translationY == 8 && record.env.shininess == 0.75f);
    memset(p + 4, 'X', 24);
    assert(LibrwDecodeGameRecord(LIBRW_CAR_SPEC, p, 28, 0, &record));
    assert(record.spec.coefficient == 2 && record.spec.name[23] == 'X' && !record.spec.name[24]);
    assert(!LibrwDecodeGameRecord(LIBRW_CAR_SPEC, p, 27, 0, &record));
    assert(record.spec.name[23] == 'X');
    memset(p, 0, 160);
    assert(LibrwDecodeGameRecord(LIBRW_BREAK, p, 4, 0, &record) && !record.fragments.arrays);
    p[0] = 1;
    assert(LibrwDecodeGameRecord(LIBRW_NIGHT, p, 12, 2, &record));
    assert(record.night.bytes == 8 && record.night.rgba == p + 4);
    assert(!LibrwDecodeGameRecord(LIBRW_NIGHT, p, 12, INT_MAX, &record));
    p[0] = 2;
    p[16] = 9;
    p[20] = 1;
    p[24] = 42;
    p[37] = 4;
    assert(LibrwDecodeGameRecord(LIBRW_EFFECTS, p, 45, 0, &record));
    LibrwEffect effect;
    assert(LibrwNextEffect(&record.effects, &effect) && effect.type == 9 && effect.size == 1 && *effect.payload == 42);
    assert(LibrwNextEffect(&record.effects, &effect) && effect.type == 4 && !effect.size);
    assert(!LibrwNextEffect(&record.effects, &effect) && !record.effects.remaining);
    assert(!LibrwDecodeGameRecord(LIBRW_EFFECTS, p, 44, 0, &record));
    memset(p, 0, 160);
    assert(LibrwDecodeGameRecord(LIBRW_COLLISION, p, 60, 0, &record));
    assert(record.collision.model == p && !record.collision.version);
    p[40] = 1;
    assert(!LibrwDecodeGameRecord(LIBRW_COLLISION, p, 60, 0, &record));
    memset(p, 0, 160);
    const char *tags[] = {"COLL", "COL2", "COL3"};
    const unsigned sizes[] = {60, 76, 88};
    for (unsigned i = 0; i < 3; ++i) {
        memcpy(p, tags[i], 4);
        p[4] = 24 + sizes[i];
        assert(LibrwDecodeGameRecord(LIBRW_COLLISION, p, 32 + sizes[i], 0, &record));
        assert(record.collision.model == p + 32 && record.collision.version == i + 1 &&
               record.collision.bytes == sizes[i]);
        --p[4];
        assert(!LibrwDecodeGameRecord(LIBRW_COLLISION, p, 31 + sizes[i], 0, &record));
    }
}

static void memoryPlugins(void)
{
    RwPluginRegistry table = {0};
    RwPluginRegEntry entry = {0};
    table.firstRegEntry = table.lastRegEntry = &entry;
    entry.readCB = consume;
    RwStream s = {0};
    RpGeometry geometry = {0};
    geometry.numVertices = 3;
    RwUInt32 data[64] = {0};
    s.type = rwSTREAMMEMORY;
    s.Type.memory.memBlock = (RwUInt8 *)data;
    s.Type.memory.nSize = sizeof(data);
    const RwUInt32 cases[][3] = {{0xfc, 24, 0}, {0xf6, 28, 0}, {0xf9, 16, 1}, {0xfd, 4, 0},
                                  {0xf8, 24, 1}, {0xfa, 64, 0}};
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        entry.pluginID = data[0] = 0x0253f200 | cases[i][0];
        data[1] = cases[i][1];
        data[3] = cases[i][2];
        calls = 0;
        s.Type.memory.position = 0;
        assert(LibrwRegistryReadMemory(&table, &s, 12 + data[1], &geometry));
        assert(calls == 1 && s.Type.memory.nSize == sizeof(data));
        s.Type.memory.position = 0;
        shortRead = 1;
        assert(!LibrwRegistryReadMemory(&table, &s, 12 + data[1], &geometry));
        shortRead = 0;
        callbackFailure = 1;
        s.Type.memory.position = 0;
        assert(!LibrwRegistryReadMemory(&table, &s, 12 + data[1], &geometry));
        callbackFailure = 0;
        assert(calls == 3 && s.Type.memory.nSize == sizeof(data));
        s.Type.memory.position = 0;
        data[1] = 3;
        assert(!LibrwRegistryReadMemory(&table, &s, 15, &geometry) && calls == 3);
    }
    s.Type.memory.position = 1;
    assert(!LibrwRegistryReadMemory(&table, &s, UINT_MAX, &geometry));
}

int main(void)
{
    memoryPlugins();
    memoryBridge();
    recordBounds();
    decodedRecords();
    RwEngineInstance = &globals;
    globals.memoryFuncs.rwmalloc = allocate;
    globals.memoryFuncs.rwfree = release;
    RwPluginRegistry frame = {sizeof(RwFrame), sizeof(RwFrame), 0, 0, NULL, NULL};
    RwPluginRegistry other = {32, 32, 0, 0, NULL, NULL};
    RwPluginRegistry *reg = &frame;
    assert(_rwPluginRegistryAddPlugin(reg, 1, 1, NULL, NULL, NULL) == -1);
    RwPluginRegistrySetFreeListCreateParams(2, 2);
    allocationFailure = 1;
    assert(!_rwPluginRegistryOpen() && !allocations);
    allocationFailure = 0;
    RwPluginRegistrySetFreeListCreateParams(2, 0);
    assert(_rwPluginRegistryOpen());
    int base = reg->sizeOfStruct, align = sizeof(void *);
    assert(_rwPluginRegistryGetPluginOffset(reg, 99) == -1);
    assert(_rwPluginRegistryAddPlugin(reg, -1, 1, NULL, NULL, NULL) == -1);
    assert(_rwPluginRegistryAddPlugin(reg, INT_MAX, 1, NULL, NULL, NULL) == -1);
    allocationFailure = 1;
    assert(_rwPluginRegistryAddPlugin(reg, 1, 1, NULL, NULL, NULL) == -1);
    allocationFailure = 0;
    int a = _rwPluginRegistryAddPlugin(reg, 1, 1, construct, destruct, copy);
    int b = _rwPluginRegistryAddPlugin(reg, 3, 2, construct, destruct, copy);
    int c = _rwPluginRegistryAddPlugin(reg, 0, 3, NULL, NULL, NULL);
    assert(a == base && b == base + align && c == base + 2 * align);
    assert(reg->sizeOfStruct == c);
    assert(_rwPluginRegistryAddPlugin(reg, 100, 1, NULL, NULL, NULL) == a);
    assert(reg->sizeOfStruct == c);
    assert(_rwPluginRegistryAddPlugin(&other, 8, 1, NULL, NULL, NULL) == 32);
    assert(_rwPluginRegistryGetPluginOffset(&other, 1) == 32);
    assert(_rwPluginRegistryGetPluginOffset(reg, 1) == base);
    assert(_rwPluginRegistryAddPlgnStrmRightsCB(reg, 1, rights) == a);
    assert(_rwPluginRegistryInvokeRights(reg, 1, reg, 71));
    assert(!_rwPluginRegistryInvokeRights(reg, 1, reg, 72));
    assert(!_rwPluginRegistryInvokeRights(&other, 1, reg, 71));
    instances = 1;
    assert(_rwPluginRegistryAddPlugin(reg, 1, 4, NULL, NULL, NULL) == -1);
    instances = 0;
    assert(!_rwPluginRegistrySetStaticPluginsSize(reg, 500));
    unsigned char *obj = calloc(1, c), *dst = calloc(1, c);
    assert(_rwPluginRegistryInitObject(reg, obj));
    assert(eventCount == 2 && events[0] == 1 && events[1] == 3);
    assert(_rwPluginRegistryCopyObject(reg, dst, obj));
    assert(events[2] == 11 && events[3] == 13 && !memcmp(obj, dst, c));
    assert(_rwPluginRegistryDeInitObject(reg, obj));
    assert(events[4] == -3 && events[5] == -1);
    eventCount = 0;
    callbackFailure = 3;
    assert(!_rwPluginRegistryInitObject(reg, obj));
    assert(eventCount == 3 && events[0] == 1 && events[1] == 3 && events[2] == -1);
    callbackFailure = 0;
    assert(_rwPluginRegistryAddPluginStream(reg, 99, readChunk, writeChunk, chunkSize) == -1);
    assert(_rwPluginRegistryAddPluginStream(reg, 1, readChunk, writeChunk, chunkSize) == a);
    assert(_rwPluginRegistryAddPlgnStrmlwysCB(reg, 2, always) == b);
    assert(_rwPluginRegistryGetSize(reg, obj) == rwCHUNKHEADERSIZE + 1);
    TestStream s = {0};
    assert(_rwPluginRegistryWriteDataChunks(reg, stream(&s), obj));
    s.pos = 0;
    assert(_rwPluginRegistryReadDataChunks(reg, stream(&s), dst));
    assert(alwaysCount == 1 && dst[a] == obj[a]);
    s.pos = 0;
    callbackFailure = 1;
    assert(!_rwPluginRegistryReadDataChunks(reg, stream(&s), dst));
    s.pos = 0;
    assert(!_rwPluginRegistryWriteDataChunks(reg, stream(&s), obj));
    callbackFailure = 0;
    s = (TestStream){0};
    header(&s, rwID_EXTENSION, 0);
    s.pos = 0;
    assert(_rwPluginRegistryReadDataChunks(reg, stream(&s), dst));
    assert(alwaysCount == 2);
    s.pos = 0;
    callbackFailure = 1;
    assert(!_rwPluginRegistryReadDataChunks(reg, stream(&s), dst));
    callbackFailure = 0;
    s = (TestStream){0};
    header(&s, rwID_EXTENSION, 16);
    header(&s, 999, 4);
    unsigned data = 123;
    assert(RwStreamWrite(stream(&s), &data, 4));
    s.pos = 0;
    assert(_rwPluginRegistryReadDataChunks(reg, stream(&s), dst));
    assert(s.pos == s.end);
    s = (TestStream){0};
    header(&s, rwID_EXTENSION, 12);
    header(&s, 999, 100);
    s.pos = 0;
    assert(!_rwPluginRegistryReadDataChunks(reg, stream(&s), dst));
    s = (TestStream){0};
    header(&s, rwID_EXTENSION, 1);
    s.pos = 0;
    assert(!_rwPluginRegistryReadDataChunks(reg, stream(&s), dst));
    s = (TestStream){0};
    header(&s, rwID_EXTENSION, 13);
    header(&s, 1, 1);
    s.pos = 0;
    assert(!_rwPluginRegistryReadDataChunks(reg, stream(&s), dst));
    s = (TestStream){0};
    s.failWrite = 1;
    assert(!_rwPluginRegistryWriteDataChunks(reg, stream(&s), obj));
    s = (TestStream){0};
    header(&s, rwID_EXTENSION, 12);
    header(&s, 999, 0);
    s.pos = 0;
    assert(_rwPluginRegistrySkipDataChunks(reg, stream(&s)) && s.pos == s.end);
    s = (TestStream){0};
    header(&s, rwID_EXTENSION, 12);
    header(&s, 999, UINT_MAX);
    s.pos = 0;
    assert(!_rwPluginRegistrySkipDataChunks(reg, stream(&s)));
    free(obj);
    free(dst);
    assert(_rwPluginRegistryClose());
    assert(allocations == 0 && reg->sizeOfStruct == base);
    assert(!other.firstRegEntry && !other.lastRegEntry && other.sizeOfStruct == 32);
    RwPluginRegistrySetFreeListCreateParams(2, 2);
    assert(_rwPluginRegistryOpen());
    assert(_rwPluginRegistryGetPluginOffset(reg, 1) == -1);
    assert(_rwPluginRegistrySetStaticPluginsSize(reg, align));
    assert(_rwPluginRegistryAddPlugin(reg, align + 1, 1, NULL, NULL, NULL) == -1);
    assert(_rwPluginRegistryAddPlugin(reg, 1, 1, NULL, NULL, NULL) == base);
    assert(_rwPluginRegistryClose());
    assert(allocations == 0);
    for (int epoch = 0; epoch < 64; ++epoch) {
        assert(_rwPluginRegistryOpen());
        assert(RwFrameRegisterPluginStream(17, NULL, NULL, NULL) == -1);
        assert(RwFrameRegisterPlugin(8, 17, NULL, NULL, NULL) == sizeof(RwFrame));
        assert(RwFrameRegisterPluginStream(17, NULL, NULL, NULL) == sizeof(RwFrame));
        assert(RpGeometryRegisterPlugin(4, 17, NULL, NULL, NULL) == sizeof(RpGeometry));
        instances = 1;
        assert(RpClumpRegisterPlugin(8, 17, NULL, NULL, NULL) == -1);
        instances = 0;
        for (unsigned id = 0; id < 64; ++id)
            assert(_rwPluginRegistryAddPlugin(&other, 1, id, NULL, NULL, NULL) == 32 + id * align);
        assert(_rwPluginRegistryClose() && !allocations && !other.firstRegEntry);
    }
    puts("PASS: dynamic registration, offsets, lifecycle rollback, nested memory dispatch, decoded records, stream failures, unknown chunks, always "
         "callbacks, reset");
    return 0;
}
