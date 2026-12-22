#include "engine_abi.h"
#include "clumps_abi.h"
extern int PortLibrwAtomic(RwStream *, RwUInt32, RwInt32 *, RwInt32 *, RwInt32 *);
#include "host_objects.h"
#include "immediate_abi.h"
#include "hanim_reader.h"
#include "skin_abi.h"
#include "graph_abi.h"
extern int PortLibrwGeometry(RwStream *, RpGeometry *);
extern int PortLibrwSkin(RwStream *, RwInt32, RwUInt32, const LibrwSkin **);
#include <stdio.h>

extern int PortLibrwFrame(RwStream *, void *, RwUInt32);
extern int PortLibrwHAnim(RwStream *, RwInt32, const LibrwHAnim **);

/* Keep the Linux path resolver and renderer hooks on the executable side. */
static void *openAsset(const char *name, const char *mode) { return fopen(name, mode); }

RwBool PortBindLibrwEngine(void)
{
    if (!LibrwBindGameEngine(openAsset, PortLibrwObjectsEnabled(), PortLibrwFrame)) return FALSE;
    LibrwBindImmediate(PortImmediateSink());
    LibrwObserveHAnim(PortLibrwHAnim);
    LibrwObserveSkin(PortLibrwSkin);
    LibrwObserveGeometry(PortLibrwGeometry);
    LibrwObserveAtomic(PortLibrwAtomic);
    return TRUE;
}
