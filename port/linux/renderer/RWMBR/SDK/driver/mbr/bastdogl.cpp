#include "../common/barwtyp.h"
#include "../../os/mbr/ostypes.h"
#include "../../src/plcore/badevice.h"
#include "../../src/plcore/balibtyp.h"

#ifndef GTASA_LIBRW_RASTER
RwBool _rwOpenGLCameraBeginUpdate(void *out, void *inOut, RwInt32 in);
RwBool _rwOpenGLCameraEndUpdate(void *out, void *inOut, RwInt32 in);
RwBool _rwOpenGLCameraClear(void *out, void *inOut, RwInt32 in);
#endif
RwBool _rwOpenGLRasterShowRaster(void *out, void *inOut, RwInt32 in);
RwBool _rwOpenGLRGBToPixel(void *out, void *inOut, RwInt32 in);
RwBool _rwOpenGLPixelToRGB(void *out, void *inOut, RwInt32 in);
RwBool _rwOpenGLRasterSetImage(void *out, void *inOut, RwInt32 in);
RwBool _rwOpenGLImageSetRaster(void *out, void *inOut, RwInt32 in);
RwBool _rwOpenGLRasterDestroy(void *out, void *inOut, RwInt32 in);
RwBool _rwOpenGLRasterCreate(void *out, void *inOut, RwInt32 in);
RwBool _rwOpenGLImageFindRasterFormat(void *out, void *inOut, RwInt32 in);
RwBool _rwOpenGLTextureSetRaster(void *out, void *inOut, RwInt32 in);
RwBool _rwOpenGLRasterLock(void *out, void *inOut, RwInt32 in);
RwBool _rwOpenGLRasterUnlock(void *out, void *inOut, RwInt32 in);
RwBool _rwOpenGLRasterLockPalette(void *out, void *inOut, RwInt32 in);
RwBool _rwOpenGLRasterUnlockPalette(void *out, void *inOut, RwInt32 in);
RwBool _rwOpenGLRasterClear(void *out, void *inOut, RwInt32 in);
RwBool _rwOpenGLRasterClearRect(void *out, void *inOut, RwInt32 in);
RwBool _rwOpenGLRasterRender(void *out, void *inOut, RwInt32 in);
RwBool _rwOpenGLRasterRenderScaled(void *out, void *inOut, RwInt32 in);
RwBool _rwOpenGLRasterRenderFast(void *out, void *inOut, RwInt32 in);
RwBool _rwOpenGLSetRasterContext(void *out, void *inOut, RwInt32 in);
RwBool _rwOpenGLRasterSubRaster(void *out, void *inOut, RwInt32 in);
RwBool _rwOpenGLNativeTextureGetSize(void *out, void *inOut, RwInt32 in);
RwBool _rwOpenGLNativeTextureWrite(void *out, void *inOut, RwInt32 in);
RwBool _rwOpenGLNativeTextureRead(void *out, void *inOut, RwInt32 in);
RwBool _rwOpenGLRasterGetMipLevels(void *out, void *inOut, RwInt32 in);

static RwStandard StandardFuncs[] = {
#ifndef GTASA_LIBRW_RASTER
    {rwSTANDARDCAMERABEGINUPDATE, _rwOpenGLCameraBeginUpdate},
    {rwSTANDARDCAMERAENDUPDATE, _rwOpenGLCameraEndUpdate},
    {rwSTANDARDCAMERACLEAR, _rwOpenGLCameraClear},
#endif
    {rwSTANDARDRASTERSHOWRASTER, _rwOpenGLRasterShowRaster},
#ifndef GTASA_LIBRW_RASTER
    {rwSTANDARDRGBTOPIXEL, _rwOpenGLRGBToPixel},
    {rwSTANDARDPIXELTORGB, _rwOpenGLPixelToRGB},
    {rwSTANDARDRASTERSETIMAGE, _rwOpenGLRasterSetImage},
    {rwSTANDARDIMAGEGETRASTER, _rwOpenGLImageSetRaster},
    {rwSTANDARDIMAGEFINDRASTERFORMAT, _rwOpenGLImageFindRasterFormat},
    {rwSTANDARDRASTERDESTROY, _rwOpenGLRasterDestroy},
    {rwSTANDARDRASTERCREATE, _rwOpenGLRasterCreate},
    {rwSTANDARDTEXTURESETRASTER, _rwOpenGLTextureSetRaster},
    {rwSTANDARDRASTERLOCK, _rwOpenGLRasterLock},
    {rwSTANDARDRASTERUNLOCK, _rwOpenGLRasterUnlock},
    {rwSTANDARDRASTERLOCKPALETTE, _rwOpenGLRasterLockPalette},
    {rwSTANDARDRASTERUNLOCKPALETTE, _rwOpenGLRasterUnlockPalette},
#endif
    {rwSTANDARDRASTERCLEAR, _rwOpenGLRasterClear},
    {rwSTANDARDRASTERCLEARRECT, _rwOpenGLRasterClearRect},
    {rwSTANDARDRASTERRENDER, _rwOpenGLRasterRender},
    {rwSTANDARDRASTERRENDERSCALED, _rwOpenGLRasterRenderScaled},
    {rwSTANDARDRASTERRENDERFAST, _rwOpenGLRasterRenderFast},
#ifndef GTASA_LIBRW_RASTER
    {rwSTANDARDRASTERGETMIPLEVELS, _rwOpenGLRasterGetMipLevels},
    {rwSTANDARDSETRASTERCONTEXT, _rwOpenGLSetRasterContext},
    {rwSTANDARDRASTERSUBRASTER, _rwOpenGLRasterSubRaster},
    {rwSTANDARDNATIVETEXTUREGETSIZE, _rwOpenGLNativeTextureGetSize},
    {rwSTANDARDNATIVETEXTUREWRITE, _rwOpenGLNativeTextureWrite},
    {rwSTANDARDNATIVETEXTUREREAD, _rwOpenGLNativeTextureRead},
#endif
};

static RwBool OpenGLNullStandard(void *out, void *inOut, RwInt32 in)
{
    return FALSE;
}

void _rwOpenGLSetStandards(RwStandardFunc *funcs, RwInt32 numFuncs)
{
    RwInt32 i;
    RwStandard *standards = StandardFuncs;
    RwInt32 numStandards = sizeof(StandardFuncs) / sizeof(RwStandard);

    for (i = 0; i < numFuncs; i++)
    {
        funcs[i] = OpenGLNullStandard;
    }

    for (i = 0; i < numStandards; i++)
    {
        if ((standards->nStandard < numFuncs) && (standards->nStandard >= 0))
        {
            funcs[standards->nStandard] = standards->fpStandard;
        }
        standards++;
    }
}
