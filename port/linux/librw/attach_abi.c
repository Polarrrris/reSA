#include "attach_abi.h"
#include "device_light_abi.h"
#include "usage_abi.h"
#include "registry.h"
#include "plugins_abi.h"
#include <rpuvanim.h>

/* Descriptor lifetimes are process-wide, but offsets are assigned anew for
 * each registry epoch. No plugin is published before its last registration. */
static LibrwModulePlan modules[LIBRW_MODULE_COUNT];
ATTACH_ABI RtDictSchema _rpUVAnimDictSchema;
void LibrwDescribeUV(const RtDictSchema *schema) { _rpUVAnimDictSchema = *schema; }
void LibrwDescribeModule(LibrwModule id, const LibrwModulePlan *plan)
{
    if ((unsigned)id < LIBRW_MODULE_COUNT && plan) modules[id] = *plan;
}
static RwBool attach(LibrwModule id)
{
    const LibrwModulePlan *plan = &modules[id];
    if (!plan->engine[0].open) return FALSE;
    for (unsigned i = 0; i < 8 && plan->engine[i].open; ++i) {
        const LibrwEngineEntry *e = &plan->engine[i];
        RwInt32 offset = RwEngineRegisterPlugin(e->size, e->id, e->open, e->close);
        if (offset < 0) return FALSE;
        if (e->offset) *e->offset = offset;
    }
    RwUInt32 plugin = plan->engine[0].id;
    for (unsigned i = 0; i < 3 && plan->extensions[i].registry; ++i) {
        const LibrwExtension *e = &plan->extensions[i];
        RwInt32 offset = _rwPluginRegistryAddPlugin(e->registry, e->size, plugin, e->construct, e->destroy, e->copy);
        if (offset < 0 || _rwPluginRegistryAddPluginStream(e->registry, plugin, e->read, e->write, e->streamSize) < 0)
            return FALSE;
        RwPluginRegEntry *entry = LibrwRegistryFind(e->registry, plugin);
        if (!entry) return FALSE;
        entry->alwaysCB = e->always;
        entry->rightsCB = e->rights;
        *e->offset = offset;
    }
    for (unsigned i = 0; i < 3 && plan->finish[i]; ++i)
        if (!plan->finish[i]()) return FALSE;
    if (id == LIBRW_WORLD_MODULE && (!LibrwDeviceLightAttach() || !LibrwUsageAttach())) return FALSE;
    if (plan->publish) plan->publish();
    return TRUE;
}
ATTACH_ABI RwBool RtAnimInitialize(void) { return attach(LIBRW_ANIMATION_MODULE); }
ATTACH_ABI RwBool RpSkinPluginAttach(void) { return attach(LIBRW_SKIN_MODULE); }
ATTACH_ABI RwBool RpMatFXPluginAttach(void) { return attach(LIBRW_FX_MODULE); }
ATTACH_ABI RwBool RpWorldPluginAttach(void) { return attach(LIBRW_WORLD_MODULE); }
ATTACH_ABI RwBool RpUVAnimPluginAttach(void) { return attach(LIBRW_UV_MODULE); }
ATTACH_ABI RwBool RpHAnimPluginAttach(void)
{
    if (!attach(LIBRW_HANIM_MODULE)) return FALSE;
    LibrwBindHAnim(*modules[LIBRW_HANIM_MODULE].extensions[0].offset);
    return TRUE;
}
