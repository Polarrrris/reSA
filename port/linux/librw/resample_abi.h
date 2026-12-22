#pragma once
#include <rwcore.h>

#ifdef __cplusplus
extern "C" {
#endif

/* CPU reader exports; image allocation and conversion use images_abi.c. */
__attribute__((visibility("default")))
RwImage *RwImageResample(RwImage *dstImage, const RwImage *srcImage);
__attribute__((visibility("default")))
RwImage *RwImageCreateResample(const RwImage *srcImage, RwInt32 width, RwInt32 height);

#ifdef __cplusplus
}
#endif
