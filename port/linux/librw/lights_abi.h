#pragma once
#include "host_objects.h"
#include <rwcore.h>
#include <rpworld.h>

#define LIGHTS_ABI __attribute__((visibility("default")))
extern RwInt32 lightExtOffset;
/* The reader owns this registry across light module open/close. */
LIGHTS_ABI RwPluginRegistry *LibrwLightRegistry(void);
