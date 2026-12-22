#pragma once
#include <rwcore.h>
#include <rpworld.h>

#define CAMERA_ABI __attribute__((visibility("default")))
CAMERA_ABI RwBool LibrwRegisterCameras(void);
CAMERA_ABI RwBool LibrwRegisterWorldCameras(void);
CAMERA_ABI RwBool LibrwRegisterClumpCameras(void);
/* Borrowed until the next sync or detach. Only the reader knows the plugin layout. */
CAMERA_ABI RwInt32 LibrwCameraSectors(RwCamera *camera, RpWorldSector ***sectors);

void LibrwCameraProjection(RwCamera *camera, const RwMatrix *ltm);
void LibrwCameraSyncWorld(RwCamera *camera, const RwV3d *eye);
void LibrwDestroyClumpCameras(RpClump *clump);
void LibrwCameraForgetWorld(RpWorld *world);

RwBool LibrwCameraStartView(RwCamera *camera);
RwBool LibrwCameraFinishView(RwCamera *camera);
RwBool LibrwCameraClearView(RwCamera *camera, const RwRGBA *color, RwInt32 mask);
void LibrwCameraStopView(void);
RwBool LibrwCameraUsesRaster(const RwRaster *raster);
