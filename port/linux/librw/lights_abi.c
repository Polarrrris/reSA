#include "lights_abi.h"
#include "object_abi.h"
#include "math_abi.h"
#include "registry.h"
#include <stddef.h>
#include <limits.h>

static LibrwPayloadPool lights;
#include "RenderWare/world/baworobj.h"
static RwInt32 blockSize = 32, preallocate = 1;
LIGHTS_ABI void RpLightSetFreeListCreateParams(RwInt32 block, RwInt32 count)
{
    blockSize = block;
    preallocate = count;
}
LIGHTS_ABI void *_rpLightOpen(void *instance, RwInt32 offset, RwInt32 size)
{
    return LibrwPayloadOpen(&lights, instance, offset, size, LIBRW_LIGHT,
                            LibrwLightRegistry()->sizeOfStruct, blockSize, preallocate, rwID_LIGHT);
}
static void destroyLight(void *object, void *data) { RpLightDestroy(object); }
LIGHTS_ABI void *_rpLightClose(void *instance, RwInt32 offset, RwInt32 size)
{
    return LibrwPayloadClose(&lights, instance, offset, destroyLight);
}

/* Extension layouts match the host plugin registration, including alignment. */
typedef struct LibrwWorldLightExt {
    RpWorld *world;
    RwObjectHasFrameSyncFunction oldSync;
} RpWorldLightExt;
#define WORLDLIGHTEXTFROMLIGHT(p) ((RpWorldLightExt *)((RwUInt8 *)(p) + lightExtOffset))
#define WORLDLIGHTEXTFROMCONSTLIGHT(p) ((const RpWorldLightExt *)((const RwUInt8 *)(p) + lightExtOffset))

static RwObjectHasFrame *syncLight(RwObjectHasFrame *object) { return object; }
LIGHTS_ABI RpLight *RpLightCreate(RwInt32 type)
{
    RpLight *light = LibrwPayloadNew(&lights, rwID_LIGHT);
    if (!light) return NULL;
    *light = (RpLight){.color = {1, 1, 1, 1}, .minusCosAngle = 0};
    rwObjectHasFrameInitialize(light, rpLIGHT, type, syncLight);
    rwObjectSetPrivateFlags(light, rpLIGHTPRIVATENOCHROMA);
    rwLinkListInitialize(&light->WorldSectorsInLight);
    rwLLLinkInitialize(&light->inWorld);
    light->lightFrame = RWSRCGLOBAL(lightFrame) - 1;
    RpLightSetFlags(light, rpLIGHTLIGHTATOMICS | rpLIGHTLIGHTWORLD);
    if (!LibrwRegistryInit(LibrwLightRegistry(), light)) {
        /* Registry init has already unwound the constructed plugin prefix. */
        _rwObjectHasFrameReleaseFrame(light);
        LibrwPayloadFree(&lights, light);
        return NULL;
    }
    return light;
}

LIGHTS_ABI RwBool RpLightDestroy(RpLight *light)
{
    LibrwRegistryDestroy(LibrwLightRegistry(), light);
    _rwObjectHasFrameReleaseFrame(light);
    LibrwPayloadFree(&lights, light);
    return TRUE;
}

LIGHTS_ABI RpLight *RpLightSetRadius(RpLight *light, RwReal radius)
{
    RwFrame *frame = RpLightGetFrame(light);

    light->radius = radius;

    if (frame)
    {
        RwFrameUpdateObjects(frame);
    }

    return light;
}

LIGHTS_ABI RpLight *RpLightSetColor(RpLight *light, const RwRGBAReal *color)
{
    light->color = *color;

    if ((light->color.red == light->color.green) && (light->color.red == light->color.blue))
    {
        rwObjectSetPrivateFlags(light, rpLIGHTPRIVATENOCHROMA);
    }
    else
    {
        rwObjectSetPrivateFlags(light, 0);
    }

    return light;
}

LIGHTS_ABI RwReal RpLightGetConeAngle(const RpLight *light)
{
    RwReal result;
    RwReal cosAngle = -light->minusCosAngle;

    /* Keep the PC approximation, including its configured square root. */
#define _rwSqrt(value) ReaderRoot(value)
    RwIEEEACosfMacro(result, cosAngle);
#undef _rwSqrt

    return result;
}

LIGHTS_ABI RpLight *RpLightSetConeAngle(RpLight *light, RwReal angle)
{
    RwReal minusCosAngle;

    if ((angle < rpLIGHTMINCONEANGLE) || (angle > rpLIGHTMAXCONEANGLE))
    {
        return NULL;
    }

    minusCosAngle = -(RwReal)RwCos(angle);
    light->minusCosAngle = minusCosAngle;

    return light;
}

static void LightDestroyTies(RpLight *light)
{
    RwLLLink *cur, *end;
    RpLightTie *tie;

    cur = rwLinkListGetFirstLLLink(&light->WorldSectorsInLight);
    end = rwLinkListGetTerminator(&light->WorldSectorsInLight);
    while (cur != end)
    {
        tie = rwLLLinkGetData(cur, RpLightTie, WorldSectorInLight);
        cur = rwLLLinkGetNext(cur);
        _rpLightTieDestroy(tie);
    }
}

LIGHTS_ABI RpWorld *RpWorldAddLight(RpWorld *world, RpLight *light)
{
    RpWorldLightExt *lightExt = WORLDLIGHTEXTFROMLIGHT(light);

    lightExt->world = world;

    if (RpLightGetType(light) < rpLIGHTPOINT)
    {
        rwLinkListAddLLLink(&world->directionalLightList, &light->inWorld);
    }
    else
    {
        RwFrame *frame = RpLightGetFrame(light);

        if (frame)
        {
            RwFrameUpdateObjects(frame);
        }

        rwLinkListAddLLLink(&world->lightList, &light->inWorld);
    }

    return world;
}

LIGHTS_ABI RpWorld *RpWorldRemoveLight(RpWorld *world, RpLight *light)
{
    RpWorldLightExt *lightExt = WORLDLIGHTEXTFROMLIGHT(light);

    lightExt->world = NULL;

    LightDestroyTies(light);

    rwLinkListRemoveLLLink(&light->inWorld);

    return world;
}

LIGHTS_ABI RpWorld *RpLightGetWorld(const RpLight *light)
{
    const RpWorldLightExt *lightExt = WORLDLIGHTEXTFROMCONSTLIGHT(light);

    return lightExt->world;
}

LIGHTS_ABI RpLight *RpLightForAllWorldSectors(RpLight *light, RpWorldSectorCallBack callback, void *data)
{
    if (RpLightGetType(light) < rpLIGHTPOINT)
    {
        RpWorld *world = RpLightGetWorld(light);

        if (world)
        {
            if (!RpWorldForAllWorldSectors(world, callback, data))
            {
                return NULL;
            }
        }
    }
    else
    {
        RwLLLink *cur, *end, *next;

        cur = rwLinkListGetFirstLLLink(&light->WorldSectorsInLight);
        end = rwLinkListGetTerminator(&light->WorldSectorsInLight);
        while (cur != end)
        {
            RpLightTie *tie = rwLLLinkGetData(cur, RpLightTie, WorldSectorInLight);

            next = rwLLLinkGetNext(cur);
            if (!callback(tie->sect, data))
            {
                return light;
            }
            cur = next;
        }
    }

    return light;
}

/* Keep PC plugin payload offsets separate from native rw::Light objects. */
LIGHTS_ABI RwPluginRegistry *LibrwLightRegistry(void)
{
    static RwPluginRegistry registry = {sizeof(RpLight), sizeof(RpLight)};
    return &registry;
}

LIGHTS_ABI RwInt32 RpLightRegisterPlugin(RwInt32 size, RwUInt32 id,
    RwPluginObjectConstructor ctor, RwPluginObjectDestructor dtor, RwPluginObjectCopy copy)
{
    /* The shared reader registry enforces the engine registration phase. */
    return _rwPluginRegistryAddPlugin(LibrwLightRegistry(), size, id, ctor, dtor, copy);
}

LIGHTS_ABI RwInt32 RpLightRegisterPluginStream(RwUInt32 id, RwPluginDataChunkReadCallBack read,
    RwPluginDataChunkWriteCallBack write, RwPluginDataChunkGetSizeCallBack size)
{
    return _rwPluginRegistryAddPluginStream(LibrwLightRegistry(), id, read, write, size);
}

LIGHTS_ABI RwInt32 RpLightSetStreamAlwaysCallBack(RwUInt32 id, RwPluginDataChunkAlwaysCallBack callback)
{
    RwPluginRegEntry *entry = LibrwRegistryFind(LibrwLightRegistry(), id);
    if (!entry) return -1;
    entry->alwaysCB = callback;
    return entry->offset;
}

LIGHTS_ABI RwInt32 RpLightGetPluginOffset(RwUInt32 id)
{
    const RwPluginRegEntry *entry = LibrwRegistryFind(LibrwLightRegistry(), id);
    return entry ? entry->offset : -1;
}

LIGHTS_ABI RwBool RpLightValidatePlugins(const RpLight *light)
{
    /* Release PC payloads have no debug guard words. */
    (void)light;
    return TRUE;
}

static RwInt32 lightExtensionSize(const RpLight *light)
{
    RwInt32 total = 0;
    for (const RwPluginRegEntry *e = LibrwLightRegistry()->firstRegEntry; e; e = e->nextRegEntry) {
        if (!e->getSizeCB) continue;
        RwInt32 size = e->getSizeCB(light, e->offset, e->size);
        if (size <= 0) continue;
        if (size > INT_MAX - (RwInt32)rwCHUNKHEADERSIZE - total) return -1;
        total += rwCHUNKHEADERSIZE + size;
    }
    return total;
}

LIGHTS_ABI RwUInt32 RpLightStreamGetSize(const RpLight *light)
{
    RwInt32 bytes = lightExtensionSize(light);
    const RwUInt32 fixed = sizeof(_rpLight) + 2 * rwCHUNKHEADERSIZE;
    return bytes < 0 || (RwUInt32)bytes > INT_MAX - fixed ? 0 : fixed + bytes;
}

LIGHTS_ABI const RpLight *RpLightStreamWrite(const RpLight *light, RwStream *stream)
{
    const RwUInt32 size = RpLightStreamGetSize(light);
    _rpLight wire = {0};
    if (!size || !RwStreamWriteChunkHeader(stream, rwID_LIGHT, size) ||
        !RwStreamWriteChunkHeader(stream, rwID_STRUCT, sizeof(wire))) return NULL;
    wire.radius = light->radius;
    wire.red = light->color.red;
    wire.green = light->color.green;
    wire.blue = light->color.blue;
    wire.minusCosAngle = light->minusCosAngle;
    wire.typeAndFlags = ((RwUInt32)RpLightGetType(light) << 16) | RpLightGetFlags(light);
    (void)RwMemRealToFloat32(&wire.radius, sizeof(wire.radius));
    (void)RwMemRealToFloat32(&wire.red, sizeof(wire.red));
    (void)RwMemRealToFloat32(&wire.green, sizeof(wire.green));
    (void)RwMemRealToFloat32(&wire.blue, sizeof(wire.blue));
    (void)RwMemRealToFloat32(&wire.minusCosAngle, sizeof(wire.minusCosAngle));
    (void)RwMemLittleEndian32(&wire, sizeof(wire));
    if (!RwStreamWrite(stream, &wire, sizeof(wire))) return NULL;
    RwInt32 remaining = (RwInt32)(size - sizeof(wire) - 2 * rwCHUNKHEADERSIZE);
    if (!RwStreamWriteChunkHeader(stream, rwID_EXTENSION, remaining)) return NULL;
    for (const RwPluginRegEntry *e = LibrwLightRegistry()->firstRegEntry; e; e = e->nextRegEntry) {
        if (!e->getSizeCB) continue;
        RwInt32 bytes = e->getSizeCB(light, e->offset, e->size);
        if (bytes <= 0) continue;
        if (!e->writeCB || remaining < (RwInt32)rwCHUNKHEADERSIZE ||
            bytes > remaining - (RwInt32)rwCHUNKHEADERSIZE ||
            !RwStreamWriteChunkHeader(stream, e->pluginID, bytes) ||
            !e->writeCB(stream, bytes, light, e->offset, e->size)) return NULL;
        remaining -= rwCHUNKHEADERSIZE + bytes;
    }
    return remaining == 0 ? light : NULL;
}

static RwBool readLightStruct(RwStream *stream, _rpLight *wire, RwUInt32 *bytes, RwUInt32 *version)
{
    if (!RwStreamFindChunk(stream, rwID_STRUCT, bytes, version)) return FALSE;
    if (*version < rwLIBRARYBASEVERSION || *version > rwLIBRARYCURRENTVERSION) {
        RwError error = {rwID_WORLDPLUGIN, E_RW_BADVERSION};
        RwErrorSet(&error);
        return FALSE;
    }
    /* Never let a chunk length overflow the fixed ABI record or underflow skip. */
    if (*bytes < sizeof(*wire) || *bytes > INT_MAX - rwCHUNKHEADERSIZE ||
        RwStreamRead(stream, wire, sizeof(*wire)) != sizeof(*wire)) return FALSE;
    if (*bytes > sizeof(*wire) && !RwStreamSkip(stream, *bytes - sizeof(*wire))) return FALSE;
    (void)RwMemNative32(wire, sizeof(*wire));
    (void)RwMemFloat32ToReal(&wire->radius, sizeof(wire->radius));
    (void)RwMemFloat32ToReal(&wire->red, sizeof(wire->red));
    (void)RwMemFloat32ToReal(&wire->green, sizeof(wire->green));
    (void)RwMemFloat32ToReal(&wire->blue, sizeof(wire->blue));
    (void)RwMemFloat32ToReal(&wire->minusCosAngle, sizeof(wire->minusCosAngle));
    return TRUE;
}

LIGHTS_ABI RpLight *RpLightStreamRead(RwStream *stream)
{
    _rpLight wire;
    RwUInt32 bytes, version;
    if (!readLightStruct(stream, &wire, &bytes, &version)) return NULL;
    RpLight *light = RpLightCreate((wire.typeAndFlags >> 16) & 0xff);
    if (!light) return NULL;
    RwRGBAReal color = {wire.red, wire.green, wire.blue, 1.0f};
    RpLightSetRadius(light, wire.radius);
    RpLightSetColor(light, &color);
    /* Older light chunks store tan(angle), not minus cos(angle). */
    light->minusCosAngle = version < 0x30300
        ? -ReaderRoot(1.0f / (1.0f + wire.minusCosAngle * wire.minusCosAngle))
        : wire.minusCosAngle;
    RpLightSetFlags(light, wire.typeAndFlags & 0xff);
    if (!_rwPluginRegistryReadDataChunks(LibrwLightRegistry(), stream, light)) {
        RpLightDestroy(light);
        return NULL;
    }
    return light;
}

LIGHTS_ABI RpLightChunkInfo *_rpLightChunkInfoRead(RwStream *stream, RpLightChunkInfo *info, RwInt32 *bytesRead)
{
    RwUInt32 bytes, version;
    if (!readLightStruct(stream, info, &bytes, &version)) return NULL;
    *bytesRead = (RwInt32)(bytes + rwCHUNKHEADERSIZE);
    return info;
}
