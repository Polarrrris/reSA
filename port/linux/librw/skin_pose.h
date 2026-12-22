#pragma once
#include <rpskin.h>

enum { LIBRW_POSE_BONES = 128 };
#ifdef __cplusplus
extern "C" {
#endif
/* The bones' matrices of a draw. Borrowed until the next call. */
__attribute__((visibility("default")))
const RwMatrix *LibrwSkinPose(const RpAtomic *, const RpSkin *, const RpHAnimHierarchy *);
__attribute__((visibility("default"))) RwUInt32 LibrwSkinWeightCount(const RpSkin *);
#ifdef __cplusplus
}
#endif
