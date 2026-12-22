#pragma once
#include <rtquat.h>

#define QUATERNION_ABI __attribute__((visibility("default")))

typedef enum LibrwQuaternionError {
    LIBRW_QUATERNION_NULL,
    LIBRW_QUATERNION_COMBINE,
    LIBRW_QUATERNION_ZERO_LENGTH
} LibrwQuaternionError;

#ifdef __cplusplus
extern "C" {
#endif

/* Optional compatibility override; errors default to reader-owned reporting. */
QUATERNION_ABI void LibrwBindQuaternion(void (*error)(LibrwQuaternionError));
/* Legacy entry point; resets the optional override. */
QUATERNION_ABI void LibrwInitQuaternionHost(void);

#ifdef __cplusplus
}
#endif
