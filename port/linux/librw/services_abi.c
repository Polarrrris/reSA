#include "services_abi.h"
#include "engine_abi.h"
#include "pools.h"
#include "streams_abi.h"
#include <limits.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Descriptors may live in module storage or on the engine heap. Never put
 * them in a recursive master pool: rollback must work without allocating. */
static RwLinkList descriptors;
static RwBool active, usePools;
static RwFreeList *streams;
static RwInt32 streamCount = 16, streamBlocks = 1;

static void *allocate(size_t bytes, RwUInt32 hint) { (void)hint; return malloc(bytes); }
static void *resize(void *p, size_t bytes, RwUInt32 hint) { (void)hint; return realloc(p, bytes); }
static void *zero(size_t n, size_t bytes, RwUInt32 hint) { (void)hint; return calloc(n, bytes); }
ENGINE_ABI RwMemoryFunctions *RwOsGetMemoryInterface(void) { return &RWSRCGLOBAL(memoryFuncs); }
ENGINE_ABI RwInt32 _rwerror(RwInt32 code, ...) { return code; }

ENGINE_ABI RwFreeList *RwFreeListCreateAndPreallocateSpace(RwInt32 size, RwInt32 count, RwInt32 alignment,
                                                           RwInt32 blocks, RwFreeList *storage, RwUInt32 hint)
{
    if (!active || size <= 0 || count <= 0 || alignment < 0 || blocks < 0) return NULL;
    if (!alignment) alignment = sizeof(RwUInt32);
    RwFreeList *pool = storage ? storage : RwMalloc(sizeof(*pool), RwMemoryHintGetDuration(hint));
    if (!pool) return NULL;
    pool->flags = rwFREELISTFLAG_FREEBLOCKS | (storage ? rwFREELISTFLAG_STATIC : 0);
    if (!LibrwPoolInit(pool, size, count, alignment, usePools ? blocks : 0, hint)) {
        if (!storage) RwFree(pool);
        return NULL;
    }
    rwLinkListAddLLLink(&descriptors, &pool->link);
    return pool;
}
ENGINE_ABI RwFreeList *RwFreeListCreate(RwInt32 size, RwInt32 count, RwInt32 alignment, RwUInt32 hint)
{
    return RwFreeListCreateAndPreallocateSpace(size, count, alignment, 1, NULL, hint);
}
ENGINE_ABI RwBool RwFreeListDestroy(RwFreeList *pool)
{
    if (!active || !pool || !pool->link.next) return FALSE;
    rwLinkListRemoveLLLink(&pool->link);
    rwLLLinkInitialize(&pool->link);
    LibrwPoolDispose(pool);
    if (!(pool->flags & rwFREELISTFLAG_STATIC)) RwFree(pool);
    return TRUE;
}
ENGINE_ABI void RwFreeListSetFlags(RwFreeList *pool, RwUInt32 flags)
{
    pool->flags = (pool->flags & rwFREELISTFLAG_STATIC) | (flags & ~rwFREELISTFLAG_STATIC);
}
ENGINE_ABI RwUInt32 RwFreeListGetFlags(RwFreeList *pool) { return pool->flags; }
ENGINE_ABI RwFreeList *RwFreeListForAllUsed(RwFreeList *pool, RwFreeListCallBack cb, void *data)
{
    return pool ? LibrwPoolVisit(pool, cb, data) : NULL;
}
ENGINE_ABI RwInt32 RwFreeListPurge(RwFreeList *pool) { return pool ? LibrwPoolPurge(pool) : 0; }
ENGINE_ABI RwInt32 RwFreeListPurgeAllFreeLists(void)
{
    RwInt32 total = 0;
    if (!active) return 0;
    for (RwLLLink *p = rwLinkListGetFirstLLLink(&descriptors); p != rwLinkListGetTerminator(&descriptors); p = p->next) {
        RwInt32 n = LibrwPoolPurge(rwLLLinkGetData(p, RwFreeList, link));
        total = n > INT_MAX - total ? INT_MAX : total + n;
    }
    return total;
}

static RwStream *newStream(void) { return RwFreeListAlloc(streams, rwID_STREAMMODULE | rwMEMHINTDUR_EVENT); }
static void dropStream(RwStream *s) { RwFreeListFree(streams, s); }
static void *streamAlloc(RwUInt32 n, RwUInt32 hint) { return RwMalloc(n, hint); }
static void *streamResize(void *p, RwUInt32 n, RwUInt32 hint) { return RwRealloc(p, n, hint); }
static void streamError(RwInt32 code) { RwError e = {rwID_COREPLUGIN, code}; RwErrorSet(&e); }
ENGINE_ABI void RwStreamSetFreeListCreateParams(RwInt32 count, RwInt32 blocks)
{
    streamCount = count;
    streamBlocks = blocks;
}
ENGINE_ABI void *_rwStreamModuleOpen(void *instance, RwInt32 offset, RwInt32 size)
{
    if (!instance || streams || size < (RwInt32)sizeof(streams)) return NULL;
    streams = RwFreeListCreateAndPreallocateSpace(sizeof(RwStream), streamCount, sizeof(void *), streamBlocks,
                                                  NULL, rwID_STREAMMODULE | rwMEMHINTDUR_GLOBAL);
    if (!streams) return NULL;
    *RWPLUGINOFFSET(RwFreeList *, instance, offset) = streams;
    const LibrwStreamsHost services = {&RWSRCGLOBAL(fileFuncs), newStream, dropStream, streamAlloc, streamResize, streamError};
    LibrwBindStreams(&services);
    return instance;
}
ENGINE_ABI void *_rwStreamModuleClose(void *instance, RwInt32 offset, RwInt32 size)
{
    (void)size;
    LibrwBindStreams(NULL);
    RwFreeListDestroy(streams);
    *RWPLUGINOFFSET(RwFreeList *, instance, offset) = streams = NULL;
    return instance;
}

/* Use typed wrappers rather than calling a function through a mismatched
 * pointer. The ABI has a 32-bit tell result even when long is 64 bits. */
static RwBool exists(const RwChar *name)
{
    RwFileFunctions *io = &RWSRCGLOBAL(fileFuncs);
    void *file = io->rwfopen(name, "rb");
    if (!file) return FALSE;
    io->rwfclose(file);
    return TRUE;
}
static int closeFile(void *f) { return fclose(f); }
static size_t readFile(void *p, size_t n, size_t count, void *f) { return fread(p, n, count, f); }
static size_t writeFile(const void *p, size_t n, size_t count, void *f) { return fwrite(p, n, count, f); }
static char *getLine(char *p, int n, void *f) { return fgets(p, n, f); }
static int putLine(const char *p, void *f) { return fputs(p, f); }
static int atEnd(void *f) { return feof(f); }
static int seekFile(void *f, long offset, int origin) { return fseek(f, offset, origin); }
static int flushFile(void *f) { return fflush(f); }
static int tellFile(void *f) { long n = ftell(f); return n > INT_MAX ? -1 : (int)n; }
ENGINE_ABI RwBool _rwpathisabsolute(const RwChar *name)
{
    if (!name || !*name) return FALSE;
    int drive = name[0] | 32;
    return name[0] == '\\' || (drive >= 'a' && drive <= 'z' && name[1] == ':');
}
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 'a' - 'A' : c; }
static int compare(const char *a, const char *b)
{
    if (!a || !b) return 0;
    while (*a && lower(*a) == lower(*b)) { ++a; ++b; }
    return lower(*a) - lower(*b);
}
static char *upperCase(char *s)
{
    if (s) for (char *p = s; *p; ++p) if (*p >= 'a' && *p <= 'z') *p -= 'a' - 'A';
    return s;
}
static char *lowerCase(char *s)
{
    if (s) for (char *p = s; *p; ++p) *p = (char)lower(*p);
    return s;
}
ENGINE_ABI RwUInt32 _rwStringStreamGetSize(const RwChar *s)
{
    size_t n = s ? strlen(s) : 0;
    return n > INT_MAX - 4 ? 0 : (RwUInt32)(n + 4) & ~3u;
}
ENGINE_ABI const RwChar *_rwStringStreamWrite(const RwChar *s, RwStream *stream)
{
    static const char empty[] = "";
    if (!s) s = empty;
    RwUInt32 size = _rwStringStreamGetSize(s);
    if (!size || !RwStreamWriteChunkHeader(stream, rwID_STRING, size)) return NULL;
    RwUInt32 n = (RwUInt32)strlen(s);
    const RwUInt32 pad = 0;
    if (n && !RwStreamWrite(stream, s, n)) return NULL;
    return RwStreamWrite(stream, &pad, size - n) ? s : NULL;
}

RwBool LibrwServicesOpen(const RwMemoryFunctions *memory, rwFnFopen openFile, RwBool pools, RwBool nativePages)
{
    if (active || !openFile) return FALSE;
    RwMemoryFunctions mem = memory ? *memory : (RwMemoryFunctions){allocate, free, resize, zero};
    if (!mem.rwmalloc || !mem.rwfree || !mem.rwrealloc || !mem.rwcalloc) return FALSE;
    if (!LibrwPoolsStartWithMemory(nativePages && pools ? NULL : &mem)) return FALSE;
    RWSRCGLOBAL(memoryFuncs) = mem;
    RWSRCGLOBAL(fileFuncs) = (RwFileFunctions){exists, openFile, closeFile, readFile, writeFile, getLine,
                                              putLine, atEnd, seekFile, flushFile, tellFile};
    RWSRCGLOBAL(stringFuncs) = (RwStringFunctions){sprintf, vsprintf, strcpy, strncpy, strcat, strncat, strrchr,
                                                   strchr, strstr, strcmp, strncmp, compare, strlen, upperCase,
                                                   lowerCase, strtok, sscanf};
    rwLinkListInitialize(&descriptors);
    usePools = pools;
    active = TRUE;
    return TRUE;
}
void LibrwServicesClose(void)
{
    while (rwLinkListGetFirstLLLink(&descriptors) != rwLinkListGetTerminator(&descriptors)) {
        RwLLLink *link = rwLinkListGetFirstLLLink(&descriptors);
        RwFreeListDestroy(rwLLLinkGetData(link, RwFreeList, link));
    }
    active = FALSE;
    LibrwPoolsStop();
}
