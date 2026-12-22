#pragma once
#include <rwcore.h>
#include <rtanim.h>
#include <rphanim.h>

#define KEYFRAME_ABI __attribute__((visibility("default")))

/* PC-layout frames use the existing reader math macros and stream ABI.
 * HAnimOpen registers these eight public callbacks without a separate binder.
 * Serialized previous-frame offsets always use the 36-byte RW disk layout,
 * independently of the host pointer size. No native librw objects cross here.
 * Preserve the SDK's shortest-path sign flip of the second input quaternion.
 */
