#pragma once
#include "raster_state.h"

#ifdef __cplusplus
extern "C" {
#endif
enum {
    nativeA8R8G8B8 = 21, nativeX8R8G8B8 = 22,
    nativeDXT1 = 0x31545844, nativeDXT3 = 0x33545844, nativeDXT5 = 0x35545844
};

/* Private bridge between the RW_NULL callbacks and the game ABI. */
RwBool LibrwUploadLevel(RwRaster *raster, const LibrwNativeMip *mip);
int LibrwImportWorld(const RwUInt8 *chunk, RwUInt32 length, RwRaster **out);
#ifdef __cplusplus
}
#endif
