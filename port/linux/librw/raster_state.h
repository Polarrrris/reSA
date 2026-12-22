#pragma once
#include <rwcore.h>
#include "dxt.h"

/* Handles are opaque to the CPU reader. Only the GPU adapter dereferences them. */
#ifdef __cplusplus
struct PortTexture;
struct PortTarget;
extern "C" {
#else
typedef struct PortTexture PortTexture;
typedef struct PortTarget PortTarget;
#endif

typedef struct LibrwRasterState {
    PortTexture *tex;
    PortTarget *rt;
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
    PortTarget *(*createTarget)(RwInt32 width, RwInt32 height, PortTexture **borrowed);
    void (*deleteTarget)(PortTarget *);
    void (*deleteTexture)(PortTexture *);
    /* Return the original handle, a replacement owned by the reader, or NULL on failure. */
    PortTexture *(*upload)(PortTexture *, RwInt32, RwInt32, RwBool, RwUInt8, const RwRGBA *);
    RwBool (*readRow)(RwInt32 y, RwInt32 width, RwUInt8 *rgba);
    void (*restoreViewport)(RwInt32 width, RwInt32 height);
    /* The source is borrowed until return. Level zero creates a reader-owned
     * handle. Later levels return that handle or NULL without consuming it. */
    PortTexture *(*uploadNative)(PortTexture *, const LibrwNativeMip *);
} LibrwRasterBackend;

#define RASTER_ABI __attribute__((visibility("default")))
RASTER_ABI LibrwRasterState *LibrwRasterData(const RwRaster *raster);
RASTER_ABI RwBool LibrwRasterKeepBase(RwRaster *raster, const void *pixels, size_t bytes);
RASTER_ABI void LibrwRasterSetTexture(RwRaster *raster, PortTexture *texture);
#ifdef __cplusplus
}
#endif
