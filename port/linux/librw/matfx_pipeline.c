#include "fx_abi.h"
#include "matfx_pipeline.h"
#include "device_abi.h"
#include <rpcriter.h>
#pragma GCC visibility push(default)
static LibrwMatFXConfigure configureNode;
static RxPipeline *atomicPipe, *sectorPipe;
RwBool LibrwBindMatFXBackend(LibrwMatFXConfigure configure)
{
    if (LibrwActiveDevice() || atomicPipe || sectorPipe) return FALSE;
    configureNode = configure;
    return TRUE;
}
RxPipeline *LibrwMatFXAtomicPipeline(void) { return atomicPipe; }
RxPipeline *LibrwMatFXSectorPipeline(void) { return sectorPipe; }
static RxPipeline *createPipeline(RxNodeDefinition *definition, RwBool atomic)
{
    RxPipeline *pipe;
    RxLockedPipe *locked;
    RxPipelineNode *node;
    if (!definition || !configureNode) return NULL;
    pipe = RxPipelineCreate();
    if (!pipe) return NULL;
    pipe->pluginId = rwID_MATERIALEFFECTSPLUGIN;
    locked = RxPipelineLock(pipe);
    if (!locked) goto fail;
    locked = RxLockedPipeAddFragment(locked, NULL, definition, (RxNodeDefinition *)NULL);
    if (!locked || !RxLockedPipeUnlock(locked)) goto fail;
    node = RxPipelineFindNodeByName(pipe, definition->name, NULL, NULL);
    if (!node || !configureNode(node, atomic)) goto fail;
    return pipe;
fail:
    _rxPipelineDestroy(pipe);
    return NULL;
}
RwBool _rpMatFXPipelinesDestroy(void)
{
    RxPipeline *a = atomicPipe, *s = sectorPipe;
    sectorPipe = atomicPipe = NULL;
    if (s) _rxPipelineDestroy(s);
    if (a) _rxPipelineDestroy(a);
    return TRUE;
}
RwBool _rpMatFXPipelinesCreate(void)
{
    const LibrwDevice *device = LibrwActiveDevice();
    if (atomicPipe || sectorPipe) return FALSE;
    if (!device) return FALSE;
    RxPipeline *a = createPipeline(device->atomic, TRUE);
    if (!a) return FALSE;
    RxPipeline *s = createPipeline(device->sector, FALSE);
    if (!s) { _rxPipelineDestroy(a); return FALSE; }
    atomicPipe = a;
    sectorPipe = s;
    return TRUE;
}
RpAtomic *_rpMatFXPipelineAtomicSetup(RpAtomic *atomic)
{
    if (!atomic || !atomicPipe) return NULL;
    RpAtomicSetPipeline(atomic, atomicPipe);
    return atomic;
}
RpWorldSector *_rpMatFXPipelineWorldSectorSetup(RpWorldSector *sector)
{
    if (!sector || !sectorPipe) return NULL;
    sector->pipeline = sectorPipe;
    return sector;
}
RwTexture *_rpMatFXSetupBumpMapTexture(const RwTexture *base, const RwTexture *effect)
{ return _rpMatFXTextureMaskCreate(base, effect); }
/* This backend has no cached dual render state; drawing reads the data directly. */
RwBool _rpMatFXSetupDualRenderState(MatFXDualData *dual, RwRenderState state)
{ (void)dual; (void)state; return TRUE; }
#pragma GCC visibility pop
