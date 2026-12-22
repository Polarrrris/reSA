#pragma once
#include <rwcore.h>
#include <rpworld.h>

#ifdef __cplusplus
extern "C" {
#endif
#define LIBRW_DEVICE_LIGHT_ABI __attribute__((visibility("default")))
#define LIBRW_DEVICE_LIGHT_PLUGIN_ID 0x505
#define LIBRW_DEVICE_LIGHT_LIMIT 8

typedef struct LibrwDeviceLightParams {
    RwReal softSpotExponent;
    RwReal constant, linear, quadratic;
} LibrwDeviceLightParams;

/* Call during reader plugin attachment, before opening light object stores.
 * All lights must be destroyed before registry/engine termination.
 * Device close/open does not invalidate a surviving light's index. */
LIBRW_DEVICE_LIGHT_ABI RwBool LibrwDeviceLightAttach(void);
LIBRW_DEVICE_LIGHT_ABI RwBool LibrwDeviceLightIsAttached(void);
LIBRW_DEVICE_LIGHT_ABI RwInt32 LibrwDeviceLightGetIndex(const RpLight *light);
LIBRW_DEVICE_LIGHT_ABI RwBool LibrwDeviceLightGetParams(const RpLight *light, LibrwDeviceLightParams *params);
LIBRW_DEVICE_LIGHT_ABI RwBool LibrwDeviceLightSetParams(RpLight *light, const LibrwDeviceLightParams *params);
#ifdef __cplusplus
}
#endif
