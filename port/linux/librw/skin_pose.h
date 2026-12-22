#pragma once
#include <rpskin.h>

#ifdef __cplusplus
extern "C" {
#endif
/* Borrowed until the next preparation or skin module close. The caller
 * serializes preparation and consumption on the render thread. */
__attribute__((visibility("default")))
const RwMatrix *LibrwSkinPose(const RpAtomic *atomic, const RpSkin *skin,
                             const RpHAnimHierarchy *hierarchy, RwBool worldSpace);
__attribute__((visibility("default"))) RwUInt32 LibrwSkinWeightCount(const RpSkin *skin);
/* Packed indices address the prepared palette. The optional normal stream
 * uses the same byte stride as positions. No GPU storage is retained. */
__attribute__((visibility("default")))
RwBool LibrwSkinBlend(RwUInt32 count, const RwMatrixWeights *weights, const RwUInt32 *indices,
                      const RwMatrix *palette, RwUInt32 bones, RwUInt8 *positions, const RwV3d *vertices,
                      RwUInt8 *normals, const RwV3d *directions, RwUInt32 stride);
#ifdef __cplusplus
}
#endif
