#pragma once
#include <rwcore.h>
#include <rpworld.h>
#include "raster_state.h"

#ifdef __cplusplus
extern "C" {
#endif
#define DEVICE_ABI __attribute__((visibility("default")))

/* Installed before engine init. The descriptor is copied; the backend owns
 * the render functions and both terminal definitions for the process lifetime.
 * No backend-private bytes are registered on the game raster. */
typedef struct LibrwView {
    RwReal projection[16], view[16], eye[3];
    RwReal shiftX, shiftY;
    RwBool inverted;
} LibrwView;

typedef struct LibrwCameraBackend {
    RQRenderTarget *(*selected)(void);
    void (*select)(RQRenderTarget *, RwInt32 width, RwInt32 height);
    void (*view)(const LibrwView *);
    void (*resetWinding)(void);
    void (*clear)(const RwRGBA *, RwInt32 mask, const RwRect *clip);
} LibrwCameraBackend;

typedef struct LibrwDevice {
    RwDevice driver;
    LibrwRasterBackend raster;
    RxNodeDefinition *atomic, *sector;
    LibrwCameraBackend camera;
} LibrwDevice;
const LibrwDevice *LibrwActiveDevice(void);
DEVICE_ABI RwBool LibrwBindDevice(const LibrwDevice *device);
DEVICE_ABI RwDevice *_rwDeviceGetHandle(void);
DEVICE_ABI RwBool _rpWorldPipelineOpen(void);
DEVICE_ABI void _rpWorldPipelineClose(void);
#ifdef __cplusplus
}
#endif
