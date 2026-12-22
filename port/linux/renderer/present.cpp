#include "glue/renderer_glue.h"
#include "RWMBR/SDK/gl2toes2/emuinternal.h"
#include "RWMBR/SDK/rq/RQRenderTarget.h"
#include "RWMBR/SDK/rq/RenderQueue.h"
#ifdef GTASA_WITH_RWVK
#include "stream.h"
#endif

extern "C" int skipFrame;
extern "C" int PortSmoothGradients();
void emu_SwapAltRenderTarget();
void emu_BindAltRenderTarget();

static void QueueSwap(RwInt32 flags)
{
    // A paced flip increments the number of pending presents. Never arm a skipped flip.
    PortRendererSetSwapFlags(flags);
    PortRendererSetSmoothGradients(PortSmoothGradients() != 0);
#ifdef GTASA_WITH_RWVK
    if (LibrwSend(RWVK_PRESENT, 0u))
        return;
#endif
    renderQueue->QueueCommand(rqSwapBuffers);
    renderQueue->ApplyQueued();
}

RwBool PortShowRaster(void *, void *, RwInt32 flags)
{
    if (emu_IsAltRenderTarget())
        emu_SwapAltRenderTarget();

    // Finish the previous submission before changing its shared swap settings.
    renderQueue->Finish();
    if (skipFrame)
        --skipFrame;
    else
        QueueSwap(flags);

    // Stored arrays release their own references; the queue owns GPU retirement.
    // Recheck the active target after the barrier, even on a skipped frame.
    if (emu_IsAltRenderTarget())
        emu_BindAltRenderTarget();
    else
        RQRenderTarget::Select(NULL, true);
    return TRUE;
}
