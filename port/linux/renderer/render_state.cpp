// The device's render states. Fixed-function states go to the stream as they change;
// fog, the alpha test and texturing belong to the draws, through draw_state.h.
#include "render_state.h"
#include "draw_state.h"
#include "screen.h"
#include "raster_state.h"
#include "vulkan/queue.h"
#include "vulkan/texture.h"

bool AllowDistanceFog(); // the game's

namespace {
struct States {
    RwRaster *raster;
    RwTextureAddressMode address;
    RwTextureFilterMode filter;
    RwShadeMode shade;
    RwCullMode cull;
    RwBool vertexAlpha, textureAlpha, depthTest, depthWrite;
    RwBlendFunction source, destination;
    RwBool fog;
    RwUInt32 fogColor; // 0xAARRGGBB
    RwFogType fogType;
    RwReal fogStart, fogEnd;
    RwBool stencil;
    RwStencilFunction stencilFunction;
    RwInt32 stencilReference;
    RwUInt32 stencilMask, stencilWriteMask, stencilClear;
    RwStencilOperation stencilFail, stencilZFail, stencilPass;
    RwUInt32 colorWriteMask;
    RwAlphaTestFunction alphaFunction;
    RwUInt32 alphaReference;
} now;
bool blending;

// RenderWare's blend factors as the stream's, in the order zero, one, color, 1 - color, alpha, 1 - alpha of the
// source, then alpha, 1 - alpha, color, 1 - color of the destination. NONE: the device doesn't take it there.
const int NONE = -1;
int SourceFactor(RwUInt32 f)
{
    static const int table[] = {NONE, 0, 1, NONE, NONE, 4, 5, 6, 7, 8, 9, 4};
    return f < rwBLENDZERO || f > rwBLENDSRCALPHASAT ? NONE : table[f];
}
int DestinationFactor(RwUInt32 f)
{
    static const int table[] = {NONE, 0, 1, 2, 3, 4, 5, 6, 7};
    return f < rwBLENDZERO || f > rwBLENDINVDESTALPHA ? NONE : table[f];
}
void SendBlendFunction()
{
    PortState(RWVK_BLEND_FUNC, SourceFactor(now.source), DestinationFactor(now.destination));
}

// The faces dropped: none, front or back.
RwUInt32 CulledFaces(RwCullMode mode)
{
    return mode == rwCULLMODECULLNONE ? 0 : mode == rwCULLMODECULLFRONT ? 1 : 2;
}
enum { DEPTH_LESS_EQUAL = 3, DEPTH_ALWAYS = 7 };

// D3D9 blends for vertex alpha or a texture with alpha, and tests the alpha while it blends.
bool WantsBlending() { return now.vertexAlpha || now.textureAlpha; }
bool WantsAlphaTest() { return WantsBlending() && now.alphaFunction != rwALPHATESTFUNCTIONALWAYS; }

void UpdateAlpha()
{
    PortSetBlending(WantsBlending());
    portDraw.alphaTest = WantsAlphaTest();
}

RwReal AlphaThreshold()
{
    // A pixel's alpha is a multiple of 1/255: GREATER passes from ref + 1, GREATEREQUAL from ref (the shader tests
    // alpha >= threshold). PC's game uses no other.
    const RwReal ref = RwReal(now.alphaReference);
    return (now.alphaFunction == rwALPHATESTFUNCTIONGREATEREQUAL ? ref - 0.5f : ref + 0.5f) / 255.0f;
}

void FogColor(float out[3])
{
    out[0] = (now.fogColor >> 16 & 255) / 255.0f;
    out[1] = (now.fogColor >> 8 & 255) / 255.0f;
    out[2] = (now.fogColor & 255) / 255.0f;
}

// Linear fog from the camera's fog plane to its far plane, taken when the fog type is set, in the colour of now.
void UpdateFog()
{
    portDraw.block.fogStart = now.fogStart;
    portDraw.block.fogScale = 1.0f / (now.fogEnd - now.fogStart);
    FogColor(portDraw.block.fogColor);
}

void SetRaster(RwRaster *raster)
{
    if (raster == now.raster) return;
    now.raster = raster;
    portDraw.textured = raster != NULL;
    now.textureAlpha = raster && LibrwRasterData(raster)->alpha;
    UpdateAlpha();
    PortTexture *texture = raster ? LibrwRasterData(raster)->tex : NULL;
    if (texture) {
        const bool repeat = now.address != rwTEXTUREADDRESSCLAMP;
        PortSelectTexture(texture, 0);
        PortSetWrap(texture, repeat, repeat);
    }
}

RwBool SetFilter(RwTextureFilterMode filter)
{
    if (!now.raster) return TRUE;
    LibrwRasterState *ext = LibrwRasterData(now.raster);
    if (!ext->tex || !ext->tex->mips || ext->filterMode == filter) return TRUE;
    if (!(RwRasterGetFormat(now.raster) & rwRASTERFORMATMIPMAP)) {
        if (filter == rwFILTERMIPNEAREST || filter == rwFILTERMIPLINEAR) filter = rwFILTERNEAREST;
        else if (filter == rwFILTERLINEARMIPNEAREST || filter == rwFILTERLINEARMIPLINEAR) filter = rwFILTERLINEAR;
    }
    if (filter < rwFILTERNEAREST || filter > rwFILTERLINEARMIPLINEAR) return FALSE;
    static const PortFilter filters[] = {PORT_BASE_LEVEL, PORT_BASE_LEVEL, PORT_BASE_LEVEL, PORT_NEAREST_LEVEL,
                                         PORT_NEAREST_LEVEL, PORT_LINEAR_LEVELS, PORT_LINEAR_LEVELS};
    PortSetFilter(ext->tex, filters[filter]);
    ext->filterMode = filter;
    now.filter = filter;
    return TRUE;
}

RwBool SetStencilOperation(RwStencilOperation &slot, RwStencilOperation op)
{
    if (op < rwSTENCILOPERATIONKEEP || op > rwSTENCILOPERATIONDECR) return FALSE;
    if (slot == op) return TRUE;
    slot = op;
    // Both orders are D3D9's, RenderWare's from one.
    PortState(RWVK_STENCIL_OP, now.stencilFail - rwSTENCILOPERATIONKEEP, now.stencilZFail - rwSTENCILOPERATIONKEEP,
              now.stencilPass - rwSTENCILOPERATIONKEEP);
    return TRUE;
}

void SetStencilFunction(RwStencilFunction function, RwInt32 reference, RwUInt32 mask)
{
    if (function == now.stencilFunction && reference == now.stencilReference && mask == now.stencilMask) return;
    now.stencilFunction = function;
    now.stencilReference = reference;
    now.stencilMask = mask;
    PortState(RWVK_STENCIL_FUNC, function - rwSTENCILFUNCTIONNEVER, reference, mask);
}

// Stores a switch; true if it changed.
bool Switch(RwBool &slot, RwUInt32 value)
{
    const bool changed = slot != RwBool(value);
    slot = RwBool(value);
    return changed;
}
} // namespace

bool PortSetBlending(bool on)
{
    const bool old = blending;
    if (on != old) PortState(RWVK_BLEND, on);
    blending = on;
    return old;
}

bool PortTextureHasAlpha(const RwTexture *texture)
{
    const RwRaster *raster = texture ? RwTextureGetRaster(texture) : NULL;
    return raster && LibrwRasterData(raster)->alpha;
}

void PortBindTexture(RwTexture *texture)
{
    SetRaster(texture ? RwTextureGetRaster(texture) : NULL);
    if (texture) SetFilter(RwTextureGetFilterMode(texture));
}

RwBool PortSetRenderState(RwRenderState state, void *param)
{
    const RwUInt32 value = RwUInt32(uintptr_t(param));
    switch (state) {
    case rwRENDERSTATETEXTURERASTER: SetRaster(static_cast<RwRaster *>(param)); break;
    case rwRENDERSTATETEXTUREADDRESS: now.address = RwTextureAddressMode(value); break;
    case rwRENDERSTATETEXTUREFILTER: return SetFilter(RwTextureFilterMode(value));
    case rwRENDERSTATETEXTUREPERSPECTIVE: return value != 0;
    case rwRENDERSTATESHADEMODE: break;
    case rwRENDERSTATEVERTEXALPHAENABLE:
        now.vertexAlpha = value != 0;
        UpdateAlpha();
        break;
    case rwRENDERSTATESRCBLEND:
        if (SourceFactor(value) == NONE) return FALSE;
        if (now.source != RwBlendFunction(value)) {
            now.source = RwBlendFunction(value);
            SendBlendFunction();
        }
        break;
    case rwRENDERSTATEDESTBLEND:
        if (DestinationFactor(value) == NONE) return FALSE;
        if (now.destination != RwBlendFunction(value)) {
            now.destination = RwBlendFunction(value);
            SendBlendFunction();
        }
        break;
    case rwRENDERSTATEZWRITEENABLE:
        if (Switch(now.depthWrite, value)) PortState(RWVK_DEPTH_WRITE, value);
        break;
    case rwRENDERSTATEZTESTENABLE:
        // The test stays on: without it there would be no depth writes either.
        if (Switch(now.depthTest, value)) PortState(RWVK_DEPTH_FUNC, value ? DEPTH_LESS_EQUAL : DEPTH_ALWAYS);
        break;
    case rwRENDERSTATECULLMODE:
        if (now.cull != RwCullMode(value)) {
            now.cull = RwCullMode(value);
            PortState(RWVK_CULL, CulledFaces(now.cull));
        }
        break;
    case rwRENDERSTATEFOGENABLE:
        if (Switch(now.fog, value)) portDraw.fog = now.fog && AllowDistanceFog();
        break;
    case rwRENDERSTATEFOGCOLOR:
        now.fogColor = value;
        UpdateFog();
        break;
    case rwRENDERSTATEFOGTYPE:
        now.fogType = RwFogType(value);
        if (now.fogType == rwFOGTYPELINEAR) {
            const RwCamera *camera = RwCameraGetCurrentCamera();
            now.fogStart = camera->fogPlane;
            now.fogEnd = camera->farPlane;
            UpdateFog();
        }
        break;
    case rwRENDERSTATEALPHATESTFUNCTION:
        now.alphaFunction = RwAlphaTestFunction(value);
        portDraw.block.alphaRef = AlphaThreshold();
        UpdateAlpha();
        break;
    case rwRENDERSTATEALPHATESTFUNCTIONREF:
        now.alphaReference = value;
        portDraw.block.alphaRef = AlphaThreshold();
        break;
    case rwRENDERSTATESTENCILENABLE:
        if (Switch(now.stencil, value)) PortState(RWVK_STENCIL, value != 0);
        break;
    case rwRENDERSTATESTENCILFAIL: return SetStencilOperation(now.stencilFail, RwStencilOperation(value));
    case rwRENDERSTATESTENCILZFAIL: return SetStencilOperation(now.stencilZFail, RwStencilOperation(value));
    case rwRENDERSTATESTENCILPASS: return SetStencilOperation(now.stencilPass, RwStencilOperation(value));
    case rwRENDERSTATESTENCILFUNCTION:
        if (RwInt32(value) < rwSTENCILFUNCTIONNEVER || RwInt32(value) > rwSTENCILFUNCTIONALWAYS) return FALSE;
        SetStencilFunction(RwStencilFunction(value), now.stencilReference, now.stencilMask);
        break;
    case rwRENDERSTATESTENCILFUNCTIONREF:
        SetStencilFunction(now.stencilFunction, RwInt32(value), now.stencilMask);
        break;
    case rwRENDERSTATESTENCILFUNCTIONMASK:
        SetStencilFunction(now.stencilFunction, now.stencilReference, value);
        break;
    case rwRENDERSTATESTENCILFUNCTIONWRITEMASK:
        if (now.stencilWriteMask != value) {
            now.stencilWriteMask = value;
            PortState(RWVK_STENCIL_WRITE_MASK, value);
        }
        break;
    default: return FALSE;
    }
    return TRUE;
}

RwBool PortGetRenderState(RwRenderState state, void *out)
{
    switch (state) {
#define GET(name, type, field) \
    case name: *static_cast<type *>(out) = field; break;
    GET(rwRENDERSTATETEXTURERASTER, RwRaster *, now.raster)
    GET(rwRENDERSTATETEXTUREADDRESS, RwTextureAddressMode, now.address)
    GET(rwRENDERSTATETEXTUREFILTER, RwTextureFilterMode, now.filter)
    GET(rwRENDERSTATETEXTUREPERSPECTIVE, RwBool, TRUE)
    GET(rwRENDERSTATESHADEMODE, RwShadeMode, now.shade)
    GET(rwRENDERSTATEVERTEXALPHAENABLE, RwBool, now.vertexAlpha)
    GET(rwRENDERSTATESRCBLEND, RwBlendFunction, now.source)
    GET(rwRENDERSTATEDESTBLEND, RwBlendFunction, now.destination)
    GET(rwRENDERSTATEZWRITEENABLE, RwBool, now.depthWrite)
    GET(rwRENDERSTATEZTESTENABLE, RwBool, now.depthTest)
    GET(rwRENDERSTATECULLMODE, RwCullMode, now.cull)
    GET(rwRENDERSTATEFOGENABLE, RwBool, now.fog)
    GET(rwRENDERSTATEFOGCOLOR, RwUInt32, now.fogColor)
    GET(rwRENDERSTATEFOGTYPE, RwFogType, now.fogType)
    GET(rwRENDERSTATEALPHATESTFUNCTION, RwAlphaTestFunction, now.alphaFunction)
    GET(rwRENDERSTATEALPHATESTFUNCTIONREF, RwUInt32, now.alphaReference)
    GET(rwRENDERSTATESTENCILENABLE, RwBool, now.stencil)
    GET(rwRENDERSTATESTENCILFAIL, RwStencilOperation, now.stencilFail)
    GET(rwRENDERSTATESTENCILZFAIL, RwStencilOperation, now.stencilZFail)
    GET(rwRENDERSTATESTENCILPASS, RwStencilOperation, now.stencilPass)
    GET(rwRENDERSTATESTENCILFUNCTION, RwStencilFunction, now.stencilFunction)
    GET(rwRENDERSTATESTENCILFUNCTIONREF, RwInt32, now.stencilReference)
    GET(rwRENDERSTATESTENCILFUNCTIONMASK, RwUInt32, now.stencilMask)
    GET(rwRENDERSTATESTENCILFUNCTIONWRITEMASK, RwUInt32, now.stencilWriteMask)
#undef GET
    default: return FALSE;
    }
    return TRUE;
}

// D3D9's defaults, sent whole: nothing is known about the device yet.
void PortOpenRenderState()
{
    const RwUInt32 fogColor = now.fogColor;
    const RwBool fog = now.fog;
    now = States();
    now.fogColor = fogColor;
    now.fog = fog;
    now.address = rwTEXTUREADDRESSWRAP;
    now.filter = rwFILTERLINEAR;
    now.shade = rwSHADEMODEGOURAUD;
    now.cull = rwCULLMODECULLBACK;
    now.depthTest = now.depthWrite = TRUE;
    now.source = rwBLENDSRCALPHA;
    now.destination = rwBLENDINVSRCALPHA;
    now.fogType = rwFOGTYPELINEAR;
    now.fogStart = now.fogEnd = -1;
    now.stencilFunction = rwSTENCILFUNCTIONALWAYS;
    now.stencilMask = now.stencilWriteMask = 0xffffffff;
    now.stencilFail = now.stencilZFail = now.stencilPass = rwSTENCILOPERATIONKEEP;
    now.colorWriteMask = 0xf;
    now.alphaFunction = rwALPHATESTFUNCTIONGREATER;
    portDraw.block.alphaRef = AlphaThreshold();
    portDraw.textured = portDraw.alphaTest = portDraw.lighting = false;
    for (PortLight &light : portDraw.lights) light = PortLight();
    PortSetWorld(NULL);

    PortState(RWVK_DEPTH_TEST, TRUE);
    PortState(RWVK_DEPTH_WRITE, TRUE);
    PortState(RWVK_DEPTH_FUNC, DEPTH_LESS_EQUAL);
    SendBlendFunction();
    PortState(RWVK_BLEND, FALSE);
    blending = false;
    PortState(RWVK_CULL, CulledFaces(now.cull));
}

void PortCloseRenderState()
{
    now.raster = NULL;
    now.textureAlpha = FALSE;
    portDraw.textured = false;
}

void PortRestoreRasterState(bool blend)
{
    PortState(RWVK_DEPTH_WRITE, now.depthWrite);
    if (!blend) return;
    PortState(RWVK_BLEND, blending);
    SendBlendFunction();
}

// A pretransformed draw takes no lighting, texture matrix or stage 1. Its eye depth is one, so linear fog is the same
// for every pixel.
unsigned PortScreenMaterial(float fog[4], float *alphaRef)
{
    FogColor(fog);
    fog[3] = 0;
    if (now.fog && AllowDistanceFog()) {
        const float amount = (1.0f - now.fogStart) * (1.0f / (now.fogEnd - now.fogStart));
        fog[3] = amount > 1 ? 1 : amount > 0 ? amount : 0;
    }
    *alphaRef = AlphaThreshold();
    return (now.raster ? PORT_SCREEN_TEXTURED : 0) | (WantsAlphaTest() ? PORT_SCREEN_ALPHA_TEST : 0);
}

// The camera's clear sends these with its command.
void RwOpenGLSetStencilClear(RwUInt32 value) { now.stencilClear = value; }
RwUInt32 RwOpenGLGetStencilClear() { return now.stencilClear; }

// D3DRS_COLORWRITEENABLE, which RenderWare has no state for: the moon's phases write only alpha.
void RwOpenGLSetColorWriteMask(RwUInt32 mask)
{
    mask &= 0xf;
    if (now.colorWriteMask == mask) return;
    now.colorWriteMask = mask;
    PortState(RWVK_COLOR_MASK, mask);
}
