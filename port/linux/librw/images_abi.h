#pragma once
#include <rwcore.h>

#define IMAGE_ABI __attribute__((visibility("default")))
IMAGE_ABI RwBool LibrwRegisterImages(void);
IMAGE_ABI void _rwImageGammaCorrectArrayOfRGBA(RwRGBA *out, RwRGBA *in, RwInt32 count);
IMAGE_ABI void _rwImageGammaUnCorrectArrayOfRGBA(RwRGBA *out, RwRGBA *in, RwInt32 count);

RwBool LibrwImageIOOpen(void);
void LibrwImageIOClose(void);
RwBool LibrwImageReadable(const RwImage *image);
