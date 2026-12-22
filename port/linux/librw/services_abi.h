#pragma once
#include <rwcore.h>

/* The file opener is the only platform-specific part of the file table.
 * The allocator and file tables are copied into each live engine instance. */
RwBool LibrwServicesOpen(const RwMemoryFunctions *, rwFnFopen, RwBool pools, RwBool nativePages);
void LibrwServicesClose(void);
RwBool LibrwPoolsStartWithMemory(const RwMemoryFunctions *);
