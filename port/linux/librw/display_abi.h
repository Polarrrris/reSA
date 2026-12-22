#pragma once
#include "device_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The CPU reader owns device requests and raster standards. No backend
 * receives a raster record or retains the rectangle or vertex data. */
typedef struct LibrwRasterQuad {
    RwReal x, y, width, height, u, v, du, dv;
    RwBool opaque;
} LibrwRasterQuad;

typedef struct LibrwDisplay {
    RwSystemFunc window;
    void (*initIm2D)(RwDevice *);
    RwBool (*open)(void);
    void (*close)(void);
    void (*start)(void);
    void (*stop)(void);
    RwStandardFunc show;
    void (*clear)(const RwRect *, const RwRGBA *); /* NULL color selects depth. */
    /* NULL requests CPU fallback without consuming the old handle. */
    PortTexture *(*copy)(PortTarget *, PortTexture *, RwInt32, RwInt32, const RwInt32 rect[8]);
    void (*quad)(PortTexture *, const LibrwRasterQuad *);
} LibrwDisplay;

DEVICE_ABI RwBool LibrwBindDisplay(const LibrwDevice *, const LibrwDisplay *);
/* Render-thread fallback only; borrowed until the next pack or engine stop. */
DEVICE_ABI RwIm2DVertex *LibrwPackIm2D(RwPrimitiveType, const RwIm2DVertex *, RwInt32);
#ifdef __cplusplus
}
#endif
