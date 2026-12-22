#pragma once
// Shared by the raster, image and texture files.
#include <rwcore.h>
#include "../librw/device_abi.h"

namespace native {
void registerRasters(); // The driver's data on each raster.
void bindRasters();     // The driver itself, in an opened engine.
void readRGBA(const RwRaster *locked, RwRGBA *out, int width, int height, int stride);
RwImage *resample(const RwImage *image, int width, int height);
}
