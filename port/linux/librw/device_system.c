#include "display_internal.h"

static LibrwDisplay display;

const LibrwDisplay *LibrwActiveDisplay(void)
{
    return &display;
}

static RwBool systemRequest(RwInt32 op, void *out, void *in, RwInt32 value)
{
    RwDevice *driver = _rwDeviceGetHandle();
    if (!driver || driver->fpSystem != systemRequest) return FALSE;
    switch (op) {
    case rwDEVICESYSTEMREGISTER:
        if (!out || !in) return FALSE;
        *(RwDevice *)out = *driver;
        display.initIm2D(out);
        return LibrwInstallIm2D(out);
    case rwDEVICESYSTEMOPEN: return display.open();
    case rwDEVICESYSTEMCLOSE: display.close(); return TRUE;
    case rwDEVICESYSTEMSTART: display.start(); return TRUE;
    case rwDEVICESYSTEMSTOP:
        display.stop();
        LibrwReleaseIm2D();
        return TRUE;
    case rwDEVICESYSTEMSTANDARDS: return LibrwRasterStandards(out, value);
    case rwDEVICESYSTEMGETID:
        if (!out) return FALSE;
        *(RwUInt16 *)out = rwID_PCOGL;
        return TRUE;
    case rwDEVICESYSTEMGETMAXTEXTURESIZE:
        if (!out) return FALSE;
        *(RwInt32 *)out = 2048; /* RWMBR's compatibility limit, not the GPU limit. */
        return TRUE;
    case rwDEVICESYSTEMFOCUS:
    case rwDEVICESYSTEMINITPIPELINE:
    case rwDEVICESYSTEMINITIATESTOP:
        return TRUE;
    case rwDEVICESYSTEMGETNUMMODES:
    case rwDEVICESYSTEMGETMODEINFO:
    case rwDEVICESYSTEMUSEMODE:
    case rwDEVICESYSTEMGETMODE:
    case rwDEVICESYSTEMGETNUMSUBSYSTEMS:
    case rwDEVICESYSTEMGETSUBSYSTEMINFO:
    case rwDEVICESYSTEMGETCURRENTSUBSYSTEM:
    case rwDEVICESYSTEMSETSUBSYSTEM:
    case rwDEVICESYSTEMGETTEXMEMSIZE:
        if (!out && op != rwDEVICESYSTEMUSEMODE && op != rwDEVICESYSTEMSETSUBSYSTEM) return FALSE;
        return display.window(op, out, in, value);
    default: return FALSE;
    }
}

RwBool LibrwBindDisplay(const LibrwDevice *device, const LibrwDisplay *backend)
{
    if (!device || !backend || !backend->window || !backend->initIm2D || !backend->open ||
        !backend->close || !backend->start || !backend->stop || !backend->show || !backend->clear ||
        !backend->copy || !backend->quad) return FALSE;
    LibrwDevice plan = *device;
    plan.driver.fpSystem = systemRequest;
    /* Do not replace an active backend on a failed bind. */
    if (!LibrwBindDevice(&plan)) return FALSE;
    display = *backend;
    return TRUE;
}
