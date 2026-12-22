#pragma once
#include "RWMBR/SDK/rq/RQTexture.h"
#include "../librw/dxt.h"

static inline LibrwNativeFormat DxtFormat(RQTextureFormat format)
{
    switch (format) {
    case TF_DXT1: return LIBRW_DXT1;
    case TF_DXT1A: return LIBRW_DXT1A;
    case TF_DXT3: return LIBRW_DXT3;
    case TF_DXT5: return LIBRW_DXT5;
    default: return LIBRW_RGBA8; // Rejected by the block decoder.
    }
}
