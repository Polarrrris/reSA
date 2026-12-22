#include "glue/renderer_glue.h"
#include "RWMBR/SDK/rq/RQRenderTarget.h"
#include "RWMBR/SDK/rq/RenderQueue.h"
#include "stream.h"

extern "C" int skipFrame;
extern "C" int PortSmoothGradients();

static void QueueSwap(RwInt32 flags)
{
    // A paced flip increments the number of pending presents. Never arm a skipped flip.
    PortRendererSetSwapFlags(flags);
    PortRendererSetSmoothGradients(PortSmoothGradients() != 0);
    if (LibrwSend(RWVK_PRESENT, 0u)) return;
    renderQueue->QueueCommand(rqSwapBuffers);
    renderQueue->ApplyQueued();
}

RwBool PortShowRaster(void *, void *, RwInt32 flags)
{
    // Finish the previous submission before changing its shared swap settings.
    renderQueue->Finish();
    if (skipFrame)
        --skipFrame;
    else
        QueueSwap(flags);

    // Even on a skipped frame.
    RQRenderTarget::Select(NULL, true);
    return TRUE;
}
