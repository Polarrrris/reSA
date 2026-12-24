#include "glue/renderer_glue.h"
#include "vkrenderer.h"

extern "C" int skipFrame;
extern "C" int PortSmoothGradients();

RwBool PortShowRaster(void *, void *, RwInt32 flags)
{
    // The render thread reads the swap's settings: it must be done with the last one.
    rwvkFinish();
    if (skipFrame)
        --skipFrame;
    else {
        // A paced swap is one more for the main thread to wait for. Never set the flags without a swap.
        PortRendererSetSwapFlags(flags);
        PortRendererSetSmoothGradients(PortSmoothGradients() != 0);
        rwvkSend(RWVK_PRESENT, 0u);
    }
    // Even on a skipped frame.
    rwvkSelectTarget(NULL, true);
    return TRUE;
}
