#pragma once
#include <rwcore.h>

#ifdef __cplusplus
extern "C" {
#endif
#define TXD_ABI __attribute__((visibility("default")))
/* The game owns filter promotion and split-load policy, not the native wire layout. */
TXD_ABI RwTexDictionary *LibrwImportUi(const char *path, int *count);
TXD_ABI RwTexture *LibrwReadNativeTexture(RwStream *stream, RwUInt32 size, RwBool plugins);
#ifdef __cplusplus
}
#endif
