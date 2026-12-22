#pragma once
#include <rwcore.h>
#include "dxt.h"

/* Handles are opaque to the CPU reader. Only the GPU adapter dereferences them. */
#ifdef __cplusplus
class RQTexture;
class RQRenderTarget;
extern "C" {
#else
typedef struct RQTexture RQTexture;
typedef struct RQRenderTarget RQRenderTarget;
#endif

typedef struct LibrwRasterState {
    RQTexture *tex;
    RQRenderTarget *rt;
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
    RQRenderTarget *(*createTarget)(RwInt32 width, RwInt32 height, RQTexture **borrowed);
    void (*deleteTarget)(RQRenderTarget *);
    void (*deleteTexture)(RQTexture *);
    /* Return the original handle, a replacement owned by the reader, or NULL on failure. */
    RQTexture *(*upload)(RQTexture *, RwInt32, RwInt32, RwBool, RwUInt8, const RwRGBA *);
    RwBool (*readRow)(RwInt32 y, RwInt32 width, RwUInt8 *rgba);
    void (*restoreViewport)(RwInt32 width, RwInt32 height);
    /* The source is borrowed until return. Level zero creates a reader-owned
     * handle. Later levels return that handle or NULL without consuming it. */
    RQTexture *(*uploadNative)(RQTexture *, const LibrwNativeMip *);
} LibrwRasterBackend;

#define RASTER_ABI __attribute__((visibility("default")))
RASTER_ABI LibrwRasterState *LibrwRasterData(const RwRaster *raster);
RASTER_ABI RwBool LibrwRasterKeepBase(RwRaster *raster, const void *pixels, size_t bytes);
RASTER_ABI void LibrwRasterSetTexture(RwRaster *raster, RQTexture *texture);
#ifdef __cplusplus
}
#endif
