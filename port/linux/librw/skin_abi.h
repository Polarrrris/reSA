#pragma once
#include <rwcore.h>
#include <rpskin.h>
#include "rig.h"

/* The observer consumes a matching payload, declines it (0), or reports a
 * scene mismatch (-1). Its view is borrowed only until we finish the read. */
typedef int (*LibrwSkinObserver)(RwStream *, RwInt32, RwUInt32, const LibrwSkin **);
__attribute__((visibility("default"))) void LibrwObserveSkin(LibrwSkinObserver callback);
RpSkin *LibrwAllocateSkin(RwUInt32 vertices, RwUInt32 bones, RwUInt32 used, RwUInt32 weights);
RwBool LibrwScanSkin(RpSkin *skin, RwUInt32 vertices);
RwStream *LibrwReadSkinSplit(RwStream *stream, RpSkin *skin, RwInt32 available);
