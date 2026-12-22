#pragma once
#include <rwcore.h>

/* The reader owns stream storage. Bind after its free list
 * opens and unbind only after the last stream has been closed. File functions
 * are borrowed so runtime file-system overrides remain visible to readers. */
#define STREAMS_ABI __attribute__((visibility("default")))
typedef struct LibrwStreamsHost {
    RwFileFunctions *files;
    RwStream *(*allocate)(void);
    void (*release)(RwStream *);
    void *(*malloc)(RwUInt32, RwUInt32);
    void *(*realloc)(void *, RwUInt32, RwUInt32);
    void (*error)(RwInt32);
} LibrwStreamsHost;

STREAMS_ABI void LibrwBindStreams(const LibrwStreamsHost *host);
