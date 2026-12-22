#include "engine_abi.h"
#include "immediate_abi.h"
#include <stdio.h>

/* Keep the Linux path resolver and renderer hooks on the executable side. */
static void *openAsset(const char *name, const char *mode) { return fopen(name, mode); }

RwBool PortBindLibrwEngine(void)
{
    if (!LibrwBindGameEngine(openAsset, FALSE, NULL)) return FALSE;
    LibrwBindImmediate(PortImmediateSink());
    return TRUE;
}
