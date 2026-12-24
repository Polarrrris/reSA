#pragma once
#include <rwcore.h>
#include "dxt.h"

/* Handles are opaque to the CPU reader. Only the GPU adapter dereferences them. */
#ifdef __cplusplus
struct RwvkTexture;
struct RwvkTarget;
extern "C" {
#else
typedef struct RwvkTexture RwvkTexture;
typedef struct RwvkTarget RwvkTarget;
#endif

typedef struct LibrwRasterState {
    RwvkTexture *tex;
    RwvkTarget *rt;
    RwTextureFilterMode filterMode;
    RwUInt8 lockedMipLevel, dxtFormat, cube, alpha;
} LibrwRasterState;

typedef struct LibrwNativeMip {
    LibrwNativeFormat format;
    RwUInt32 width, height, level, levels, bytes;
    const void *pixels;
} LibrwNativeMip;

typedef struct LibrwRasterBackend {
    RwInt32 zDepth;
    RwvkTarget *(*createTarget)(RwInt32 width, RwInt32 height, RwvkTexture **borrowed);
    void (*deleteTarget)(RwvkTarget *);
    void (*deleteTexture)(RwvkTexture *);
    /* Return the original handle, a replacement owned by the reader, or NULL on failure. */
    RwvkTexture *(*upload)(RwvkTexture *, RwInt32, RwInt32, RwBool, RwUInt8, const RwRGBA *);
    RwBool (*readRow)(RwInt32 y, RwInt32 width, RwUInt8 *rgba);
    void (*restoreViewport)(RwInt32 width, RwInt32 height);
    /* The source is borrowed until return. Level zero creates a reader-owned
     * handle. Later levels return that handle or NULL without consuming it. */
    RwvkTexture *(*uploadNative)(RwvkTexture *, const LibrwNativeMip *);
} LibrwRasterBackend;

#define RASTER_ABI __attribute__((visibility("default")))
RASTER_ABI LibrwRasterState *LibrwRasterData(const RwRaster *raster);
RASTER_ABI RwBool LibrwRasterKeepBase(RwRaster *raster, const void *pixels, size_t bytes);
RASTER_ABI void LibrwRasterSetTexture(RwRaster *raster, RwvkTexture *texture);
#ifdef __cplusplus
}
#endif
