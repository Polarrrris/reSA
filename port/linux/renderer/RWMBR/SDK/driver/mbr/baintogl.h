#pragma once

#include "../../os/mbr/ostypes.h"
#include "../../src/plcore/baimmedi.h"
#include "../../src/plcore/badevice.h"

#ifdef GTASA_LIBRW_RASTER
#include "raster_state.h"
typedef LibrwRasterState _rwGlRasterExt;
#define RASTEREXTFROMRASTER(_raster) LibrwRasterData(_raster)
#else
class RQRenderTarget;
class RQTexture;

typedef struct
{
    RQTexture *tex;
    RwTextureAddressMode addressModeU;
    RwTextureAddressMode addressModeV;
    RwTextureFilterMode filterMode;
    RwInt32 lockRefCount;
    RwUInt8 dxtFormat;
    RwUInt8 cube;
    RwUInt8 alpha;
    RQRenderTarget *rt;
    // PC: D3D9's lock of one mip level (_rwD3D9RasterLock's lockedMipLevel), and a texture's kept level 0 pixels
    // (rwRASTERMAINTAINCPU) set aside while another level is locked (_rwOpenGLRasterLock)
    RwUInt8 lockedMipLevel;
    RwUInt8 *keptPixels;
} _rwGlRasterExt;

// defined in baintogl.cpp
extern "C" RwInt32 RasterExtOffset;

#define RASTEREXTFROMRASTER(_raster) ((_rwGlRasterExt *)(((RwUInt8 *)(_raster)) + RasterExtOffset))
#endif

// PC: both called by RenderWare's core, which is C (src/RenderWare/src/badevice.c, baraster.c)
extern "C" {
// defined in baintogl.cpp
RwDevice *_rwDeviceGetHandle();

// defined in bawines2.cpp
RwBool _rwDeviceRegisterPlugin();
}
