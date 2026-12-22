#pragma once
#include <rpmatfx.h>
#include <rpuvanim.h>
#include "RenderWare/plugin/matfx/effectPipes.h"

/* Services are borrowed until module close; bind only after successful open. */
typedef struct LibrwFXHost {
    RwInt32 materialOffset, atomicOffset, sectorOffset;
    RwFreeList *materialData;
    RxPipeline *atomicPipeline, *sectorPipeline;
} LibrwFXHost;
__attribute__((visibility("default"))) void LibrwBindFX(const LibrwFXHost *);
void LibrwFXClear(rpMatFXMaterialData *data);
RpUVAnimMaterialExtension *LibrwUVExtension(const RpMaterial *material);
