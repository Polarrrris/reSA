#pragma once
#include <rwcore.h>
#include <rpworld.h>
#include <rtdict.h>
#define ATTACH_ABI __attribute__((visibility("default")))

typedef enum LibrwModule {
    LIBRW_ANIMATION_MODULE, LIBRW_HANIM_MODULE, LIBRW_SKIN_MODULE,
    LIBRW_UV_MODULE, LIBRW_FX_MODULE, LIBRW_WORLD_MODULE, LIBRW_MODULE_COUNT
} LibrwModule;
typedef struct LibrwEngineEntry {
    RwInt32 size;
    RwUInt32 id;
    RwPluginObjectConstructor open;
    RwPluginObjectDestructor close;
    RwInt32 *offset;
} LibrwEngineEntry;
typedef struct LibrwExtension {
    RwPluginRegistry *registry;
    RwInt32 size;
    RwInt32 *offset;
    RwPluginObjectConstructor construct;
    RwPluginObjectDestructor destroy;
    RwPluginObjectCopy copy;
    RwPluginDataChunkReadCallBack read;
    RwPluginDataChunkWriteCallBack write;
    RwPluginDataChunkGetSizeCallBack streamSize;
    RwPluginDataChunkAlwaysCallBack always;
    RwPluginDataChunkRightsCallBack rights;
} LibrwExtension;
typedef struct LibrwModulePlan {
    LibrwEngineEntry engine[8];
    LibrwExtension extensions[3];
    void (*publish)(void);
    RwBool (*finish[3])(void);
} LibrwModulePlan;
ATTACH_ABI void LibrwDescribeModule(LibrwModule id, const LibrwModulePlan *plan);
ATTACH_ABI void LibrwDescribeUV(const RtDictSchema *schema);
void PortDescribeAnimation(void);
void PortDescribeHAnim(void);
void PortDescribeSkin(void);
void PortDescribeUV(void);
void PortDescribeFX(void);
void PortDescribeWorld(void);
