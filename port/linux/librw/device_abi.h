#pragma once
#include <rwcore.h>
#include <rpworld.h>
#include "raster_state.h"

#ifdef __cplusplus
extern "C" {
#endif
/* What librw's device does with the renderer. Bound once before the engine opens. */
typedef struct LibrwView {
    RwReal projection[16], view[16], eye[3];
    RwReal shiftX, shiftY;
    RwBool inverted;
} LibrwView;

typedef struct LibrwCameraBackend {
    PortTarget *(*selected)(void);
    void (*select)(PortTarget *, RwInt32 width, RwInt32 height);
    void (*view)(const LibrwView *);
    void (*resetWinding)(void);
    void (*clear)(const RwRGBA *, RwInt32 mask, const RwRect *clip);
} LibrwCameraBackend;

typedef struct LibrwDisplay {
    RwSystemFunc window; /* Video modes and sub systems. */
    RwBool (*open)(void);
    void (*close)(void);
    void (*start)(void);
    void (*stop)(void);
    RwStandardFunc show;
    /* The back buffer into a texture: the old one, its replacement or NULL. */
    PortTexture *(*copy)(PortTarget *, PortTexture *, RwInt32, RwInt32, const RwInt32 rect[8]);
} LibrwDisplay;

typedef struct LibrwDevice {
    RwDevice driver;
    LibrwRasterBackend raster;
    LibrwCameraBackend camera;
    LibrwDisplay display;
    RxPipeline *atomic, *skin, *matFX;
    /* Without indices the vertices are drawn in order. No matrix: they are in the world. */
    void (*draw3D)(RwUInt32 primitive, const RwIm3DVertex *, RwUInt32 vertices, const RwUInt16 *, RwUInt32 indices,
                   const RwMatrix *world, RwUInt32 flags);
} LibrwDevice;

#define DEVICE_ABI __attribute__((visibility("default")))
DEVICE_ABI void LibrwBindDevice(const LibrwDevice *, rwFnFopen openFile);
const LibrwDevice *LibrwActiveDevice(void);

/* D3D9's driver gives a light one of its slots for life. -1: none was left. */
enum { LIBRW_DEVICE_LIGHT_LIMIT = 8 };
DEVICE_ABI RwInt32 LibrwDeviceLightGetIndex(const RpLight *);
#ifdef __cplusplus
}
#endif
