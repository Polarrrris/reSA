#pragma once
#include <rwcore.h>
#include <rpworld.h>

#define LIBRW_USAGE_ABI __attribute__((visibility("default")))
#ifdef __cplusplus
extern "C" {
#endif

/* Call once in the original world-device attach slot, after light attach and
 * before engine open. The engine and object registry services must be ready.
 * Failure leaves the successfully registered prefix, as in the PC driver;
 * unwind engine initialization rather than retrying attach in place. */
LIBRW_USAGE_ABI RwBool LibrwUsageAttach(void);

#ifdef __cplusplus
}
#endif
