#pragma once
#include <rwcore.h>
#include "framelist_abi.h"
#define ENGINE_ABI __attribute__((visibility("default")))
/* Process-lifetime host entry points. No device pointer survives engine close. */
typedef struct LibrwEngineHost {
    rwFnFopen openFile;
    RwBool nativePages;
    RwBool (*attachCore)(void);
    RwBool (*gamma)(RwReal);
} LibrwEngineHost;
RwBool LibrwUseObjectStores(void);
ENGINE_ABI void LibrwBindEngine(const LibrwEngineHost *host);
/* The platform supplies I/O and the optional scene cursor, not a module list. */
ENGINE_ABI RwBool LibrwBindGameEngine(rwFnFopen openFile, RwBool pages, LibrwFrameImport import);
