// One light per process. Link the actual local-light dispatcher, emulator lighting and
// enable/disable state; no GL context, game, render thread or reader is needed.
#include "RWMBR/SDK/world/pipe/p2/mbr/opengllights.h"
#include "RWMBR/SDK/gl2toes2/emuinternal.h"
#include "RWMBR/SDK/gl2toes2/emulight.h"
#include "RWMBR/SDK/rq/RQMatrix.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Engine allocation, frame and cone services for a stationary light.
static RwGlobals engine;
void *RwEngineInstance = &engine;
static void *allocate(size_t size, RwUInt32) { return malloc(size); }
RwMatrix *RwFrameGetLTM(RwFrame *frame) { return &frame->ltm; }
RwReal RpLightGetConeAngle(const RpLight *light) { return acosf(-light->minusCosAngle); }

// The default RQMatrix is identity. Unrelated material, shader and queue services
// must not be used when applying a local light.
static RQMatrix objectMatrix;
RQMatrix *GetCurrentObjectMatrix() { return &objectMatrix; }
RQMatrix *GetCurrentViewMatrix() { abort(); }
RQMatrix *GetCurrentProjectionMatrix() { abort(); }
unsigned int curShaderStateFlags, curEmulatorStateFlags;
bool emu_InternalBlendEnabled;
int GetMobileEffectSetting() { abort(); }
void emu_glColorMaterial(GLenum, GLenum) { abort(); }
RenderQueue *renderQueue;
void RenderQueue::Flush() { abort(); }
bool RenderQueue::Process() { abort(); }
void OS_MutexObtain(OSMutex) { abort(); }
void OS_MutexRelease(OSMutex) { abort(); }
void PortRenderQueueWake() { abort(); }

#ifdef GTASA_LIBRW_OBJECT_ABI
// Stand in for the reader's single device slot and plugin parameter storage only.
static LibrwDeviceLightParams params = {5, 1, 0, 5};
RwInt32 LibrwDeviceLightGetIndex(const RpLight *) { return 0; }
RwBool LibrwDeviceLightGetParams(const RpLight *, LibrwDeviceLightParams *out)
{
    *out = params;
    return TRUE;
}
RwBool LibrwDeviceLightSetParams(RpLight *, const LibrwDeviceLightParams *in)
{
    params = *in;
    return TRUE;
}
#else
// Without the reader, let the real plugin own the extension layout and slot index.
static RwPluginObjectConstructor construct;
static RwPluginObjectDestructor destruct;
static RwInt32 pluginSize;
RwInt32 RpLightRegisterPlugin(RwInt32 size, RwUInt32 id, RwPluginObjectConstructor init,
                              RwPluginObjectDestructor drop, RwPluginObjectCopy)
{
    if (id != rwID_OPENGLLIGHTPLUGIN || size <= 0 || !init || !drop) return -1;
    construct = init;
    destruct = drop;
    pluginSize = size;
    return sizeof(RpLight);
}
#endif

static const char *scenario;
static int failures;
static bool check(const char *field, float actual, float expected, float tolerance = 0.0f)
{
    if (fabsf(actual - expected) <= tolerance) return true;
    fprintf(stderr, "spotlight_%s: %s actual=%.9g expected=%.9g tolerance=%.9g\n",
            scenario, field, actual, expected, tolerance);
    ++failures;
    return false;
}

static void exercise(RpLight *light, bool soft)
{
    RwFrame frame = {};
    frame.ltm.pos = {2, -3, 7};
    frame.ltm.at = {3.0f / 13, -4.0f / 13, 12.0f / 13};
    rwObjectInitialize(light, rpLIGHT, soft ? rpLIGHTSPOTSOFT : rpLIGHTSPOT);
    rwObjectSetParent(light, &frame);
    light->color = {1, 1, 1, 1};
    light->radius = 10;
    light->minusCosAngle = -0.5f; // 60 degrees
    if (soft) RpOpenGLLightSetSoftSpotExponent(light, 17);

    if (!check("open", _rwOpenGLLightsOpen(), TRUE)) return;
    // Seed through the emulator API so a missing regular exponent write cannot pass.
    emu_glLightf(GL_LIGHT0, GL_SPOT_EXPONENT, 9);
    const EmuLight *slot = GetLight(0);
    check("initial exponent", slot->spotExponent, 9);
    check("enable", _rwOpenGLLightsLocalLightEnable(light), TRUE);
    check("active", slot->IsActive(), true);
    check("position.x", slot->position.x, frame.ltm.pos.x);
    check("position.y", slot->position.y, frame.ltm.pos.y);
    check("position.z", slot->position.z, frame.ltm.pos.z);
    check("position.w", slot->position.w, 1);
    check("type", slot->GetType(), ELT_SPOT);
    check("direction.x", slot->spotDirection.x, frame.ltm.at.x);
    check("direction.y", slot->spotDirection.y, frame.ltm.at.y);
    check("direction.z", slot->spotDirection.z, frame.ltm.at.z);
    check("direction.w", slot->spotDirection.w, 0);
    check("cutoff (degrees)", slot->spotCutoff, 60, 0.0001f);
    check("exponent", slot->spotExponent, soft ? 17 : 0);
    check("close", _rwOpenGLLightsClose(), TRUE);
    rwObjectSetParent(light, NULL);
}

int main(int argc, char **argv)
{
    if (argc != 2 || (strcmp(argv[1], "regular") && strcmp(argv[1], "soft"))) {
        fprintf(stderr, "usage: spotlight_test regular|soft\n");
        return 2;
    }
    scenario = argv[1];
    engine.memoryFuncs.rwmalloc = allocate;
    engine.memoryFuncs.rwfree = free;
    const bool soft = !strcmp(scenario, "soft");
#ifdef GTASA_LIBRW_OBJECT_ABI
    RpLight light = {};
    exercise(&light, soft);
#else
    if (!check("plugin attach", _rpOpenGLLightPluginAttach(), TRUE)) return 1;
    RpLight *light = (RpLight *)calloc(1, sizeof(RpLight) + pluginSize);
    if (!check("allocation", light != NULL, true)) return 1;
    if (check("plugin init", construct(light, sizeof(RpLight), pluginSize) == light, true)) {
        exercise(light, soft);
        destruct(light, sizeof(RpLight), pluginSize);
    }
    free(light);
#endif
    return failures ? 1 : 0;
}
