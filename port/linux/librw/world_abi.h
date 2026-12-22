#pragma once
#include "host_objects.h"
#include <rwcore.h>
#include <rpworld.h>

/* Streamed worlds and their leaves share a single allocation, unlike
 * runtime worlds. Register the allocation before reading leaf plugins. */
RwBool LibrwTrackWorld(RpWorld *world, RwUInt32 bytes);
