#pragma once
#include "display_abi.h"

const LibrwDisplay *LibrwActiveDisplay(void);
RwBool LibrwRasterStandards(RwStandardFunc *table, RwInt32 count);
RwBool LibrwInstallIm2D(RwDevice *device);
void LibrwReleaseIm2D(void);
