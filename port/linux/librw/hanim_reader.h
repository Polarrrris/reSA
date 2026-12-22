#pragma once
#include <rwcore.h>
#include <rphanim.h>
#include "rig.h"
/* Return 0 to use the reader codec, 1 for an already-consumed payload, -1 on error.
 * Successful borrowed descriptors must remain valid through the enclosing HAnim read.
 * Bind at scene import initialization; clear before unloading that implementation. */
typedef int (*LibrwHAnimObserver)(RwStream *, RwInt32, const LibrwHAnim **);
#ifdef __cplusplus
extern "C" {
#endif
__attribute__((visibility("default"))) void LibrwObserveHAnim(LibrwHAnimObserver callback);
#ifdef __cplusplus
}
#endif
