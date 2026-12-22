/* Partial: declarations are added as decompiled units need them. */
#pragma once

#include <rwcore.h>
#include <rpworld.h>
#include <rpmatfx.h>
#include "matfx.h"

/* The material plugin's data, which the SDK headers don't declare. Android's effectPipes.h and effectPipesMBR.h, with
   sizes this build's RpMatFXMaterialGetEffects proves: it reads the flags at 0x30, after two 0x18-byte passes */
typedef struct rpMatFXMaterialData rpMatFXMaterialData;

enum MatFXPass
{
    rpSECONDPASS,
    rpTHIRDPASS,
    rpMAXPASS
};

typedef struct MatFXBumpMapData MatFXBumpMapData;

typedef struct MatFXEnvMapData MatFXEnvMapData;

struct MatFXEnvMapData
{
    RwFrame *frame;
    RwTexture *texture;
    RwReal coef;
    RwBool useFrameBufferAlpha;
};

typedef struct MatFXUVAnimData MatFXUVAnimData;

struct MatFXUVAnimData
{
    RwMatrix *baseTransform;
    RwMatrix *dualTransform;
};

typedef struct MatFXDualData MatFXDualData;

/* the platform's pipelines, with the bump map and dual pass data (Android's mbr/effectPipesMBR.h) */
#include "d3d9/effectPipesD3D9.h"

typedef union MatFXEffectUnion MatFXEffectUnion;

union MatFXEffectUnion
{
    MatFXBumpMapData bumpMap;
    MatFXEnvMapData envMap;
    MatFXDualData dual;
    MatFXUVAnimData uvAnim;
};

typedef struct MatFXEffectData MatFXEffectData;

struct MatFXEffectData
{
#ifdef GTASA_LIBRW_NATIVE
    RpMatFXMaterialFlags flag;
    MatFXEffectUnion data;
#else
    MatFXEffectUnion data;
    RpMatFXMaterialFlags flag;
#endif
};

struct rpMatFXMaterialData
{
    MatFXEffectData data[rpMAXPASS];
    RpMatFXMaterialFlags flags;
};

#define MATFXMATERIALGETDATA(_material) ((rpMatFXMaterialData **)(((RwUInt8 *)(_material)) + MatFXMaterialDataOffset))
