#pragma once
#include "raster_state.h"

RwBool LibrwRasterFormat(RwRaster *raster, RwInt32 flags);
void LibrwRasterReadRGBA(const RwRaster *raster, RwRGBA *out, RwInt32 width, RwInt32 height, size_t stride);

/* The reader owns the module, context stack and per-raster storage. */
RASTER_ABI RwBool LibrwRegisterRasters(void);
