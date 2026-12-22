#pragma once
#include <rwcore.h>
#include <rpworld.h>
#include "RenderWare/src/baframe.h"
#define CLUMP_ABI __attribute__((visibility("default")))
typedef struct LibrwClumpGeometries {
    RpGeometry **geometries;
    RwInt32 numGeoms;
} LibrwClumpGeometries;

typedef int (*LibrwAtomicImport)(RwStream *, RwUInt32, RwInt32 *, RwInt32 *, RwInt32 *);
CLUMP_ABI void LibrwObserveAtomic(LibrwAtomicImport callback);
CLUMP_ABI RwBool PortLibrwAtomicPlugins(RwStream *stream, RpAtomic *atomic);
