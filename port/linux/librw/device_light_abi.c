#include "device_light_abi.h"
#include "lights_abi.h"
#include "registry.h"
#include <limits.h>

/* The reader owns payloads and indices; no emulator or native rw::Light state. */
typedef struct DeviceLightData {
    LibrwDeviceLightParams params;
    RwInt32 index;
} DeviceLightData;
_Static_assert(sizeof(DeviceLightData) == 5 * sizeof(RwUInt32), "device light ABI");
static RwInt32 *freeIndices;
static RwInt32 freeCount, nextIndex, capacity;
static void *construct(void *, RwInt32, RwInt32);
static void *destruct(void *, RwInt32, RwInt32);
static void *copy(void *, const void *, RwInt32, RwInt32);

static void resetPool(void)
{
    if (freeIndices) RwFree(freeIndices);
    freeIndices = NULL;
    freeCount = nextIndex = capacity = 0;
}

static RwBool ownsEntry(const RwPluginRegEntry *entry)
{
    return entry && entry->size == sizeof(DeviceLightData) &&
        entry->constructCB == construct && entry->destructCB == destruct && entry->copyCB == copy;
}

/* Query the live registry instead of caching an offset across engine restarts. */
static DeviceLightData *payload(const RpLight *light)
{
    const RwPluginRegEntry *entry = LibrwRegistryFind(LibrwLightRegistry(), LIBRW_DEVICE_LIGHT_PLUGIN_ID);
    return light && ownsEntry(entry) ? (DeviceLightData *)((RwUInt8 *)light + entry->offset) : NULL;
}

RwBool LibrwDeviceLightIsAttached(void)
{
    return ownsEntry(LibrwRegistryFind(LibrwLightRegistry(), LIBRW_DEVICE_LIGHT_PLUGIN_ID));
}

RwBool LibrwDeviceLightAttach(void)
{
    const RwPluginRegEntry *entry = LibrwRegistryFind(LibrwLightRegistry(), LIBRW_DEVICE_LIGHT_PLUGIN_ID);
    if (entry) return ownsEntry(entry);
    if (RpLightRegisterPlugin(sizeof(DeviceLightData), LIBRW_DEVICE_LIGHT_PLUGIN_ID,
                             construct, destruct, copy) < 0) return FALSE;
    /* A new registration follows registry teardown, with no surviving objects. */
    resetPool();
    return TRUE;
}

static void releaseIndex(DeviceLightData *data)
{
    if (data->index < 0) return;
    /* Capacity was reserved before assigning every new index. */
    freeIndices[freeCount++] = data->index;
    data->index = -1;
    if (freeCount == nextIndex) resetPool();
}

static void *construct(void *object, RwInt32 offset, RwInt32 size)
{
    (void)size;
    if (!object) return NULL;
    DeviceLightData *data = (DeviceLightData *)((RwUInt8 *)object + offset);
    data->params = (LibrwDeviceLightParams){5.0f, 1.0f, 0.0f, 5.0f};
    data->index = -1;
    return object;
}

static void *destruct(void *object, RwInt32 offset, RwInt32 size)
{
    (void)size;
    if (object) releaseIndex((DeviceLightData *)((RwUInt8 *)object + offset));
    return object;
}

static void *copy(void *dst, const void *src, RwInt32 offset, RwInt32 size)
{
    (void)size;
    if (!dst || !src) return NULL;
    if (dst != src) {
        DeviceLightData *to = (DeviceLightData *)((RwUInt8 *)dst + offset);
        const DeviceLightData *from = (const DeviceLightData *)((const RwUInt8 *)src + offset);
        releaseIndex(to);
        to->params = from->params;
        /* A clone owns its own lazily allocated index, never the source's. */
    }
    return dst;
}

RwInt32 LibrwDeviceLightGetIndex(const RpLight *light)
{
    DeviceLightData *data = payload(light);
    if (!data) return -1;
    if (data->index < 0) {
        if (freeCount) data->index = freeIndices[--freeCount];
        else {
            if (nextIndex == capacity) {
                const RwInt32 maxCapacity = INT_MAX / (RwInt32)sizeof(RwInt32);
                if (capacity == maxCapacity) return -1;
                RwInt32 count = capacity > maxCapacity / 2 ? maxCapacity : (capacity ? capacity * 2 : 32);
                RwInt32 *indices = RwMalloc((RwUInt32)count * sizeof(*indices),
                    rwID_WORLDPIPEMODULE | rwMEMHINTDUR_GLOBAL);
                if (!indices) return -1;
                if (freeIndices) RwFree(freeIndices);
                freeIndices = indices;
                capacity = count;
            }
            data->index = nextIndex++;
        }
    }
    /* Preserve PC persistent indices, including non-addressable overflow lights. */
    return data->index < LIBRW_DEVICE_LIGHT_LIMIT ? data->index : -1;
}

RwBool LibrwDeviceLightGetParams(const RpLight *light, LibrwDeviceLightParams *params)
{
    DeviceLightData *data = payload(light);
    if (!data || !params) return FALSE;
    *params = data->params;
    return TRUE;
}

RwBool LibrwDeviceLightSetParams(RpLight *light, const LibrwDeviceLightParams *params)
{
    DeviceLightData *data = payload(light);
    if (!data || !params) return FALSE;
    data->params = *params;
    return TRUE;
}
