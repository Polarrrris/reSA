// The device's render states. Fixed-function states go to the stream as they change;
// fog, the alpha test and texturing belong to the draws, through draw_state.h.
#include "render_state.h"
#include "draw_state.h"
#include "screen.h"
#include "RWMBR/SDK/driver/mbr/baintogl.h"
#include "RWMBR/SDK/rq/RQEnums.h"
#include "RWMBR/SDK/rq/RQTexture.h"
#include "RWMBR/SDK/rq/RenderQueue.h"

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

const int NONE = -1; // The render queue has no such value.

int SourceFactor(RwBlendFunction f)
{
    static const int table[] = {NONE, RBF_Zero, RBF_One, NONE, NONE, RBF_SrcAlpha, RBF_InvSrcAlpha, RBF_DstAlpha,
                                RBF_InvDstAlpha, RBF_DstColor, RBF_InvDstColor, RBF_SrcAlpha};
    return f < rwBLENDZERO || f > rwBLENDSRCALPHASAT ? NONE : table[f];
}

int DestinationFactor(RwBlendFunction f)
{
    static const int table[] = {NONE, RBF_Zero, RBF_One, RBF_SrcColor, RBF_InvSrcColor, RBF_SrcAlpha, RBF_InvSrcAlpha,
                                RBF_DstAlpha, RBF_InvDstAlpha};
    return f < rwBLENDZERO || f > rwBLENDINVDESTALPHA ? NONE : table[f];
}

unsigned CullFace(RwCullMode mode)
{
    return mode == rwCULLMODECULLNONE ? RCM_None : mode == rwCULLMODECULLFRONT ? RCM_Front : RCM_Back;
}

void SendBlendFunction()
{
    RQ_QueueState(rqBlendFunc, unsigned(SourceFactor(now.source)), unsigned(DestinationFactor(now.destination)));
}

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
    now.textureAlpha = raster && RASTEREXTFROMRASTER(raster)->alpha;
    UpdateAlpha();
    RQTexture *texture = raster ? RASTEREXTFROMRASTER(raster)->tex : NULL;
    if (texture) {
        const RQWrapMode wrap = now.address == rwTEXTUREADDRESSCLAMP ? WM_Clamp : WM_Repeat;
        texture->Select(0);
        texture->SetWrap(wrap, wrap);
    }
}

RwBool SetFilter(RwTextureFilterMode filter)
{
    if (!now.raster) return TRUE;
    _rwGlRasterExt *ext = RASTEREXTFROMRASTER(now.raster);
    if (!ext->tex || !ext->tex->HasMips() || ext->filterMode == filter) return TRUE;
    if (!(RwRasterGetFormat(now.raster) & rwRASTERFORMATMIPMAP)) {
        if (filter == rwFILTERMIPNEAREST || filter == rwFILTERMIPLINEAR) filter = rwFILTERNEAREST;
        else if (filter == rwFILTERLINEARMIPNEAREST || filter == rwFILTERLINEARMIPLINEAR) filter = rwFILTERLINEAR;
    }
    if (filter < rwFILTERNEAREST || filter > rwFILTERLINEARMIPLINEAR) return FALSE;
    static const RQMipMode mips[] = {MM_None, MM_None, MM_None, MM_NearestLinear, MM_NearestLinear, MM_LinearLinear,
                                     MM_LinearLinear};
    ext->tex->SetMipMode(mips[filter]);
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
    RQ_QueueState(rqStencilOp, unsigned(now.stencilFail - rwSTENCILOPERATIONKEEP + RSO_Keep),
                  unsigned(now.stencilZFail - rwSTENCILOPERATIONKEEP + RSO_Keep),
                  unsigned(now.stencilPass - rwSTENCILOPERATIONKEEP + RSO_Keep));
    return TRUE;
}

void SetStencilFunction(RwStencilFunction function, RwInt32 reference, RwUInt32 mask)
{
    if (function == now.stencilFunction && reference == now.stencilReference && mask == now.stencilMask) return;
    now.stencilFunction = function;
    now.stencilReference = reference;
    now.stencilMask = mask;
    RQ_QueueState(rqStencilFunc, unsigned(function - rwSTENCILFUNCTIONNEVER + RDF_Never), unsigned(reference),
                  unsigned(mask));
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
    if (on != old) RQ_QueueState(rqEnableBlend, on ? 1u : 0u);
    blending = on;
    return old;
}

bool PortTextureHasAlpha(const RwTexture *texture)
{
    const RwRaster *raster = texture ? RwTextureGetRaster(texture) : NULL;
    return raster && RASTEREXTFROMRASTER(const_cast<RwRaster *>(raster))->alpha;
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
        if (SourceFactor(RwBlendFunction(value)) == NONE) return FALSE;
        if (now.source != RwBlendFunction(value)) {
            now.source = RwBlendFunction(value);
            SendBlendFunction();
        }
        break;
    case rwRENDERSTATEDESTBLEND:
        if (DestinationFactor(RwBlendFunction(value)) == NONE) return FALSE;
        if (now.destination != RwBlendFunction(value)) {
            now.destination = RwBlendFunction(value);
            SendBlendFunction();
        }
        break;
    case rwRENDERSTATEZWRITEENABLE:
        if (Switch(now.depthWrite, value)) RQ_QueueState(rqEnableDepthWrite, value);
        break;
    case rwRENDERSTATEZTESTENABLE:
        // The test stays on: without it there would be no depth writes either.
        if (Switch(now.depthTest, value)) RQ_QueueState(rqDepthFunc, unsigned(value ? RDF_LEqual : RDF_Always));
        break;
    case rwRENDERSTATECULLMODE:
        if (now.cull != RwCullMode(value)) {
            now.cull = RwCullMode(value);
            RQ_QueueState(rqSetCull, CullFace(now.cull));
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
        if (Switch(now.stencil, value)) RQ_QueueState(rqEnableStencil, value ? 1u : 0u);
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
            RQ_QueueState(rqStencilWriteMask, unsigned(value));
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

    RQ_QueueState(rqEnableDepthRead, 1u);
    RQ_QueueState(rqEnableDepthWrite, 1u);
    RQ_QueueState(rqDepthFunc, unsigned(RDF_LEqual));
    SendBlendFunction();
    RQ_QueueState(rqEnableBlend, 0u);
    blending = false;
    RQ_QueueState(rqSetCull, CullFace(now.cull));
}

void PortCloseRenderState()
{
    now.raster = NULL;
    now.textureAlpha = FALSE;
    portDraw.textured = false;
}

void PortRestoreRasterState(bool blend)
{
    RQ_QueueState(rqEnableDepthWrite, unsigned(now.depthWrite));
    if (!blend) return;
    RQ_QueueState(rqEnableBlend, blending ? 1u : 0u);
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
    RQ_QueueState(rqColorWriteMask, unsigned(mask));
}
