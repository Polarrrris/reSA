#include "rx_abi.h"
#include "device_abi.h"
#include <limits.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#ifdef GTASA_LIBRW_OBJECT_ABI
/* Keep public layouts exact; ownership and transition state stay private. */
typedef struct ReaderPipe {
    RxPipeline pipe;
    RxPipelineNode node;
    struct ReaderPipe *next;
    RwBool initialized;
} ReaderPipe;

RX_ABI RwInt32 _rxPipelineGlobalsOffset;
static ReaderPipe *pipes;
static RwBool opened, busy;

/* World defaults belong to the engine's Rx globals. Application overrides
 * are borrowed. Never expose half a pair, including to node destructors. */
static rwPipeGlobals *globals;
static RwBool worldOpen;

static RwBool isDefault(const RxPipeline *pipe)
{
    return worldOpen && (pipe == globals->platformAtomicPipeline ||
                         pipe == globals->platformWorldSectorPipeline);
}

static RxPipeline *makeWorldPipe(RxNodeDefinition *def)
{
    RxPipeline *pipe = RxPipelineCreate();
    if (!pipe) return NULL;
    pipe->pluginId = rwID_WORLDPLUGIN;
    if (RxPipelineLock(pipe) && RxLockedPipeAddFragment(pipe, NULL, def, (RxNodeDefinition *)NULL) &&
        RxLockedPipeUnlock(pipe)) return pipe;
    _rxPipelineDestroy(pipe);
    return NULL;
}

RwBool _rpWorldPipelineOpen(void)
{
    const LibrwDevice *device = LibrwActiveDevice();
    if (!globals || busy || worldOpen || !device || !device->atomic || !device->sector) return FALSE;
    RxPipeline *atomic = makeWorldPipe(device->atomic);
    if (!atomic) return FALSE;
    RxPipeline *sector = makeWorldPipe(device->sector);
    if (!sector) {
        _rxPipelineDestroy(atomic);
        return FALSE;
    }
    globals->currentAtomicPipeline = globals->platformAtomicPipeline = atomic;
    globals->currentWorldSectorPipeline = globals->platformWorldSectorPipeline = sector;
    worldOpen = TRUE;
    return TRUE;
}

void _rpWorldPipelineClose(void)
{
    if (busy || !worldOpen) return;
    RxPipeline *sector = globals->platformWorldSectorPipeline;
    RxPipeline *atomic = globals->platformAtomicPipeline;
    worldOpen = FALSE;
    globals->currentAtomicPipeline = globals->platformAtomicPipeline = NULL;
    globals->currentWorldSectorPipeline = globals->platformWorldSectorPipeline = NULL;
    globals->currentMaterialPipeline = NULL;
    _rxPipelineDestroy(sector);
    _rxPipelineDestroy(atomic);
}

RX_ABI RxPipeline *RpAtomicSetDefaultPipeline(RxPipeline *pipe)
{
    if (!worldOpen || busy) return NULL;
    globals->currentAtomicPipeline = pipe ? pipe : globals->platformAtomicPipeline;
    return globals->currentAtomicPipeline;
}

RX_ABI RxPipeline *RpWorldSetDefaultSectorPipeline(RxPipeline *pipe)
{
    if (!worldOpen || busy) return NULL;
    globals->currentWorldSectorPipeline = pipe ? pipe : globals->platformWorldSectorPipeline;
    return globals->currentWorldSectorPipeline;
}

RX_ABI RxPipeline *RpMaterialSetDefaultPipeline(RxPipeline *pipe)
{
    if (!worldOpen || busy) return NULL;
    globals->currentMaterialPipeline = pipe ? pipe : globals->platformMaterialPipeline;
    return globals->currentMaterialPipeline;
}

static ReaderPipe *owned(const RxPipeline *pipe)
{
    ReaderPipe *p;
    for (p = pipes; p; p = p->next)
        if (&p->pipe == pipe) return p;
    return NULL;
}

static RwBool supported(const RxNodeDefinition *def)
{
    return def && def->name && def->nodeMethods.nodeBody &&
           def->io.numClustersOfInterest == 0 && def->io.numOutputs == 0 &&
           def->InputPipesCnt >= 0 && def->InputPipesCnt < INT_MAX &&
           def->editable == rxNODEDEFCONST;
}

static void terminate(ReaderPipe *p)
{
    if (p->initialized) {
        RxNodeDefinition *def = p->node.nodeDef;
        if (def->nodeMethods.pipelineNodeTerm)
            def->nodeMethods.pipelineNodeTerm(&p->node);
        if (--def->InputPipesCnt == 0 && def->nodeMethods.nodeTerm)
            def->nodeMethods.nodeTerm(def);
        p->initialized = FALSE;
    }
    free(p->node.privateData);
    p->node.privateData = NULL;
}

RX_ABI RwBool _rxPipelineOpen(void)
{
    if (opened || busy) return FALSE;
    opened = TRUE;
    return TRUE;
}

RX_ABI RwBool _rxPipelineClose(void)
{
    if (busy) return FALSE;
    _rpWorldPipelineClose();
    globals = NULL;
    busy = TRUE;
    /* Keep all services alive through the last node destructor. */
    while (pipes) {
        ReaderPipe *p = pipes;
        terminate(p);
        pipes = p->next;
        free(p);
    }
    opened = FALSE;
    busy = FALSE;
    return TRUE;
}

RX_ABI void *_rwRenderPipelineOpen(void *instance, RwInt32 offset, RwInt32 size)
{
    if (!instance || offset < 0 || size < (RwInt32)sizeof(rwPipeGlobals) || !_rxPipelineOpen()) return NULL;
    _rxPipelineGlobalsOffset = offset;
    rwPipeGlobals *g = RWPLUGINOFFSET(rwPipeGlobals, instance, offset);
    *g = (rwPipeGlobals){.maxNodesPerPipe = 1};
    rwLinkListInitialize(&g->allPipelines);
    globals = g;
    return instance;
}

RX_ABI void *_rwRenderPipelineClose(void *instance, RwInt32 offset, RwInt32 size)
{
    if (!instance || offset != _rxPipelineGlobalsOffset || !_rxPipelineClose()) return NULL;
    _rxPipelineGlobalsOffset = 0;
    return instance;
}

RX_ABI RxPipeline *RxPipelineCreate(void)
{
    ReaderPipe *p;
    if (!opened || busy) return NULL;
    p = calloc(1, sizeof(*p));
    if (!p) return NULL;
    p->next = pipes;
    pipes = p;
    return &p->pipe;
}

RX_ABI void _rxPipelineDestroy(RxPipeline *pipe)
{
    ReaderPipe *p = owned(pipe), **link;
    if (!p || busy || isDefault(pipe)) return;
    if (worldOpen) {
        if (globals->currentAtomicPipeline == pipe) RpAtomicSetDefaultPipeline(NULL);
        if (globals->currentWorldSectorPipeline == pipe) RpWorldSetDefaultSectorPipeline(NULL);
        if (globals->currentMaterialPipeline == pipe) RpMaterialSetDefaultPipeline(NULL);
    }
    busy = TRUE;
    terminate(p);
    for (link = &pipes; *link != p; link = &(*link)->next) {}
    *link = p->next;
    free(p);
    busy = FALSE;
}

RX_ABI RxLockedPipe *RxPipelineLock(RxPipeline *pipe)
{
    ReaderPipe *p = owned(pipe);
    if (!p || busy || isDefault(pipe)) return NULL;
    if (!pipe->locked) {
        busy = TRUE;
        terminate(p);
        pipe->locked = TRUE;
        busy = FALSE;
    }
    return pipe;
}

RX_ABI RxLockedPipe *RxLockedPipeAddFragment(RxPipeline *pipe, RwUInt32 *first,
                                            RxNodeDefinition *def, ...)
{
    ReaderPipe *p = owned(pipe);
    RxNodeDefinition *second;
    va_list args;
    if (!p || busy || !pipe->locked || pipe->numNodes || !supported(def)) return NULL;
    va_start(args, def);
    second = va_arg(args, RxNodeDefinition *);
    va_end(args);
    /* Reject a longer fragment atomically; never install a partial graph. */
    if (second) return NULL;
    p->node = (RxPipelineNode){.nodeDef = def};
    pipe->nodes = &p->node;
    pipe->numNodes = 1;
    pipe->entryPoint = 0;
    if (first) *first = 0;
    return pipe;
}

RX_ABI RxPipeline *RxLockedPipeUnlock(RxPipeline *pipe)
{
    ReaderPipe *p = owned(pipe);
    RxNodeDefinition *def;
    RwBool first;
    if (!p || busy || !pipe->locked) return NULL;
    if (!pipe->numNodes) {
        pipe->locked = FALSE;
        return pipe;
    }
    def = p->node.nodeDef;
    if (!supported(def) || pipe->entryPoint != 0) return NULL;
    if (def->pipelineNodePrivateDataSize) {
        p->node.privateData = calloc(1, def->pipelineNodePrivateDataSize);
        if (!p->node.privateData) return NULL;
    }
    busy = TRUE;
    first = def->InputPipesCnt++ == 0;
    if (first && def->nodeMethods.nodeInit && !def->nodeMethods.nodeInit(def)) {
        --def->InputPipesCnt;
        goto failed;
    }
    if (def->nodeMethods.pipelineNodeInit && !def->nodeMethods.pipelineNodeInit(&p->node)) {
        if (--def->InputPipesCnt == 0 && def->nodeMethods.nodeTerm)
            def->nodeMethods.nodeTerm(def);
        goto failed;
    }
    p->initialized = TRUE;
    if (def->nodeMethods.pipelineNodeConfig && !def->nodeMethods.pipelineNodeConfig(&p->node, pipe)) {
        terminate(p);
        goto failed;
    }
    pipe->locked = FALSE;
    busy = FALSE;
    return pipe;
failed:
    free(p->node.privateData);
    p->node.privateData = NULL;
    busy = FALSE;
    return NULL;
}

RX_ABI RxPipelineNode *RxPipelineFindNodeByIndex(RxPipeline *pipe, RwUInt32 index)
{
    ReaderPipe *p = owned(pipe);
    return p && index < pipe->numNodes ? &p->node : NULL;
}

RX_ABI RxPipelineNode *RxPipelineFindNodeByName(RxPipeline *pipe, const RwChar *name,
                                               RxPipelineNode *start, RwInt32 *index)
{
    ReaderPipe *p = owned(pipe);
    if (index) *index = -1;
    /* The search begins strictly after start; a foreign start is not accepted. */
    if (!p || !name || !pipe->numNodes || start) return NULL;
    if (strcmp(p->node.nodeDef->name, name)) return NULL;
    if (index) *index = 0;
    return &p->node;
}

RX_ABI RxPipeline *RxPipelineExecute(RxPipeline *pipe, void *data, RwBool heapReset)
{
    ReaderPipe *p = owned(pipe);
    RxPipelineNodeParam params = {data, NULL};
    RwBool result;
    (void)heapReset; /* No heap exists in this packetless subset. */
    if (!p || busy || pipe->locked || !p->initialized || pipe->entryPoint != 0) return NULL;
    busy = TRUE;
    pipe->embeddedPacketState = rxPKST_PACKETLESS;
    result = p->node.nodeDef->nodeMethods.nodeBody(&p->node, &params);
    busy = FALSE;
    return result ? pipe : NULL;
}
#endif
