#pragma once
#include <rwcore.h>

/* Imported records are native words. Zero selects the normal LE stream,
 * positive consumes one record, negative reports an invalid import cursor. */
typedef int (*LibrwFrameImport)(RwStream *, void *, RwUInt32);
__attribute__((visibility("default"))) RwBool LibrwRegisterFrames(LibrwFrameImport import);
void LibrwFrameListsOpen(LibrwFrameImport import);
void LibrwFrameListsClose(void);
