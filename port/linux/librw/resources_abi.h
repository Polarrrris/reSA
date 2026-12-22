#pragma once
#include <rwcore.h>
#define RESOURCES_ABI __attribute__((visibility("default")))
/* Register these callbacks with rwID_RESOURCESMODULE and rwResourcesGlobals.
 * The reader owns resourcesModule; the PC translation unit exports no symbols. */
RESOURCES_ABI void *_rwResourcesOpen(void *instance, RwInt32 offset, RwInt32 size);
RESOURCES_ABI void *_rwResourcesClose(void *instance, RwInt32 offset, RwInt32 size);
