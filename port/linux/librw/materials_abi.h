#pragma once
#include <rwcore.h>
#include <rpworld.h>

/* Reader-owned default shared by material creation and legacy geometry reads. */
__attribute__((visibility("default")))
void _rpMaterialSetDefaultSurfaceProperties(const RwSurfaceProperties *surface);
const RwSurfaceProperties *LibrwMaterialDefaultSurface(void);
