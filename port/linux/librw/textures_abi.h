#pragma once
#include <rwcore.h>

#define TEXTURES_ABI __attribute__((visibility("default")))
TEXTURES_ABI RwBool LibrwRegisterTextures(void);
TEXTURES_ABI RwTexture *LibrwTextureFind(const RwChar *name);
RwTexture *LibrwReadTextureImages(const RwChar *name, const RwChar *mask);
RwRaster *LibrwBuildMipmaps(RwRaster *raster, RwImage *source);
RwBool LibrwMipName(RwChar *name, RwChar *mask, RwUInt8 level, RwInt32 format);
