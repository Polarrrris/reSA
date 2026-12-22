#pragma once
#include <rwcore.h>
#include "draw.h"
#define IMMEDIATE_ABI __attribute__((visibility("default")))
IMMEDIATE_ABI void LibrwBindImmediate(const LibrwDrawSink *device);
IMMEDIATE_ABI void *_rwIm3DOpen(void *instance, RwInt32 offset, RwInt32 size);
IMMEDIATE_ABI void *_rwIm3DClose(void *instance, RwInt32 offset, RwInt32 size);
