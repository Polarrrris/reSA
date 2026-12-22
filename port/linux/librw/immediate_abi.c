#include "immediate_abi.h"
#include <stddef.h>

static LibrwDrawSink sink;
static rwImmediGlobals *active;
static RwUInt32 vertexCount;
static RwBool submitting;

IMMEDIATE_ABI void LibrwBindImmediate(const LibrwDrawSink *device)
{
    if (!active) sink = device ? *device : (LibrwDrawSink){0};
}

static void report(RwInt32 code)
{
    RwError error = {rwID_COREPLUGIN, code};
    RwErrorSet(&error);
}

/* Keep the public pool's 16-bit count but retain its full extent for bounds
 * checking. The submission node only accepts the current transform's stash. */
static RwBool transformNode(RxPipelineNode *node, const RxPipelineNodeParam *params)
{
    (void)node;
    if (!active || params->dataParam != &active->curPool) return FALSE;
    rwIm3DPool *pool = &active->curPool;
    pool->stash.objVerts = pool->elements;
    pool->stash.numVerts = vertexCount;
    return pool->elements && pool->stride == sizeof(RwIm3DVertex);
}

static RwBool submitNode(RxPipelineNode *node, const RxPipelineNodeParam *params)
{
    (void)node;
    if (!active || params->dataParam != &active->curPool.stash) return FALSE;
    const _rwIm3DPoolStash *s = &active->curPool.stash;
    if (!s->objVerts || s->numVerts > vertexCount) return FALSE;
    LibrwTopology topology;
    RwUInt32 count = s->indices ? s->numIndices : s->numVerts;
    switch (s->primType) {
    case rwPRIMTYPELINELIST: topology = LIBRW_LINES; count -= count % 2; break;
    case rwPRIMTYPEPOLYLINE: topology = LIBRW_LINE_STRIP; break;
    case rwPRIMTYPETRILIST: topology = LIBRW_TRIANGLES; count -= count % 3; break;
    case rwPRIMTYPETRISTRIP: topology = LIBRW_TRIANGLE_STRIP; break;
    case rwPRIMTYPETRIFAN: topology = LIBRW_TRIANGLE_FAN; break;
    default: return FALSE;
    }
    if (s->indices) for (RwUInt32 i = 0; i < count; ++i)
        if (s->indices[i] >= s->numVerts) return FALSE;
    const RwMatrix *m = s->ltm;
    float matrix[16];
    const int push = m && !(m->flags & rwMATRIXINTERNALIDENTITY);
    if (push) {
        const RwV3d *basis[] = {&m->right, &m->up, &m->at, &m->pos};
        for (unsigned i = 0; i < 4; ++i) {
            matrix[4*i] = basis[i]->x;
            matrix[4*i+1] = basis[i]->y;
            matrix[4*i+2] = basis[i]->z;
            matrix[4*i+3] = i == 3 ? 1.0f : 0.0f;
        }
    }
    if (!sink.begin(topology, !(s->flags & rwIM3D_ALLOPAQUE), push ? matrix : NULL)) return FALSE;
    const int textured = !!(s->flags & rwIM3D_VERTEXUV);
    LibrwDrawVertex span[128];
    for (RwUInt32 i = 0; i < count;) {
        unsigned n = 0;
        for (; n < 128 && i < count; ++n, ++i) {
            const RwIm3DVertex *v = &s->objVerts[s->indices ? s->indices[i] : i];
            span[n] = (LibrwDrawVertex){.xyz = {v->objVertex.x, v->objVertex.y, v->objVertex.z},
                .rgba = {v->color >> 16, v->color >> 8, v->color, v->color >> 24}};
            if (textured) { span[n].uv[0] = v->u; span[n].uv[1] = v->v; }
        }
        sink.vertices(span, n, textured);
    }
    sink.end(push);
    return TRUE;
}

static RxPipeline *makePipe(RxNodeDefinition *definition)
{
    RxPipeline *pipe = RxPipelineCreate();
    if (!pipe) return NULL;
    pipe->pluginId = rwID_COREPLUGIN;
    if (RxPipelineLock(pipe) && RxLockedPipeAddFragment(pipe, NULL, definition, (RxNodeDefinition *)NULL) &&
        RxLockedPipeUnlock(pipe)) return pipe;
    _rxPipelineDestroy(pipe);
    return NULL;
}

IMMEDIATE_ABI void *_rwIm3DOpen(void *instance, RwInt32 offset, RwInt32 size)
{
    static RxNodeDefinition transform = {.name = "OpenGLImmInstance.csl", .nodeMethods = {transformNode},
                                         .editable = rxNODEDEFCONST};
    static RxNodeDefinition render = {.name = "OpenGLSubmitNoLight.csl", .nodeMethods = {submitNode},
                                      .editable = rxNODEDEFCONST};
    if (active || !instance || offset < 0 || size < (RwInt32)sizeof(*active) ||
        !sink.begin || !sink.vertices || !sink.end) return NULL;
    RxPipeline *input = makePipe(&transform);
    if (!input) return NULL;
    RxPipeline *output = makePipe(&render);
    if (!output) { _rxPipelineDestroy(input); return NULL; }
    rwIm3DRenderPipelines renderers = {output, output, output, output, output, NULL};
    active = RWPLUGINOFFSET(rwImmediGlobals, instance, offset);
    *active = (rwImmediGlobals){input, renderers, input, renderers, {0}};
    vertexCount = 0;
    return instance;
}

IMMEDIATE_ABI void *_rwIm3DClose(void *instance, RwInt32 offset, RwInt32 size)
{
    if (submitting || !active || !instance || offset < 0 || size < (RwInt32)sizeof(*active) ||
        active != RWPLUGINOFFSET(rwImmediGlobals, instance, offset)) return NULL;
    /* Five primitive slots share one owner. Custom pipelines stay borrowed. */
    _rxPipelineDestroy(active->platformIm3DRenderPipelines.triList);
    _rxPipelineDestroy(active->platformIm3DTransformPipeline);
    *active = (rwImmediGlobals){0};
    active = NULL;
    vertexCount = 0;
    return instance;
}

static RxPipeline **pipelineSlot(rwIm3DRenderPipelines *pipes, RwPrimitiveType type)
{
    switch (type) {
    case rwPRIMTYPETRILIST: return &pipes->triList;
    case rwPRIMTYPETRIFAN: return &pipes->triFan;
    case rwPRIMTYPETRISTRIP: return &pipes->triStrip;
    case rwPRIMTYPELINELIST: return &pipes->lineList;
    case rwPRIMTYPEPOLYLINE: return &pipes->polyLine;
    case rwPRIMTYPEPOINTLIST: return &pipes->pointList;
    default: report(E_RX_INVALIDPRIMTYPE); return NULL;
    }
}

IMMEDIATE_ABI rwIm3DPool *_rwIm3DGetPool(void)
{
    return active ? &active->curPool : NULL;
}

IMMEDIATE_ABI RxPipeline *RwIm3DGetTransformPipeline(void)
{
    return active ? active->im3DTransformPipeline : NULL;
}

IMMEDIATE_ABI RxPipeline *RwIm3DSetTransformPipeline(RxPipeline *pipeline)
{
    if (!active) return NULL;
    return active->im3DTransformPipeline = pipeline ? pipeline :
        active->platformIm3DTransformPipeline;
}

IMMEDIATE_ABI RxPipeline *RwIm3DGetRenderPipeline(RwPrimitiveType type)
{
    if (!active) return NULL;
    RxPipeline **slot = pipelineSlot(&active->im3DRenderPipelines, type);
    return slot ? *slot : NULL;
}

IMMEDIATE_ABI RxPipeline *RwIm3DSetRenderPipeline(RxPipeline *pipeline, RwPrimitiveType type)
{
    if (!active) return NULL;
    RxPipeline **slot = pipelineSlot(&active->im3DRenderPipelines, type);
    if (!slot) return NULL;
    if (!pipeline) pipeline = *pipelineSlot(&active->platformIm3DRenderPipelines, type);
    return *slot = pipeline;
}

IMMEDIATE_ABI void *RwIm3DTransform(RwIm3DVertex *vertices, RwUInt32 count,
                                   RwMatrix *matrix, RwUInt32 flags)
{
    if (count > 65536) {
        report(E_RX_TOOMANYVERTS);
        return NULL;
    }
    rwIm3DPool *pool = _rwIm3DGetPool();
    if (submitting || !pool || !vertices || !active->im3DTransformPipeline) return NULL;
    /* The 16-bit pool count deliberately wraps at 65536, as in the game ABI. */
    vertexCount = count;
    pool->numElements = (RwUInt16)count;
    pool->elements = vertices;
    pool->stride = sizeof(*vertices);
    pool->stash.ltm = matrix;
    pool->stash.flags = flags | rwIM3D_VERTEXXYZ | rwIM3D_VERTEXRGBA;
    if (RxPipelineExecute(active->im3DTransformPipeline, pool, TRUE)) return vertices;
    *pool = (rwIm3DPool){0};
    vertexCount = 0;
    return NULL;
}

IMMEDIATE_ABI RwBool RwIm3DEnd(void)
{
    rwIm3DPool *pool = _rwIm3DGetPool();
    if (submitting || !pool || !pool->elements) return FALSE;
    *pool = (rwIm3DPool){0};
    vertexCount = 0;
    return TRUE;
}

static RwBool submit(RwPrimitiveType type, RwImVertexIndex *indices,
                     RwUInt32 count, RwBool indexed)
{
    rwIm3DPool *pool = _rwIm3DGetPool();
    if (!pool || !pool->elements) {
        report(E_RX_IM3DNOTACTIVE);
        return FALSE;
    }
    if (submitting) return FALSE;
    /* Point pipelines can be queried/set, but are not Im3D render primitives. */
    if (type == rwPRIMTYPEPOINTLIST) {
        report(E_RX_INVALIDPRIMTYPE);
        return FALSE;
    }
    RxPipeline **slot = pipelineSlot(&active->im3DRenderPipelines, type);
    if (!slot || !*slot) return FALSE;
    if (indexed && !count) return TRUE;
    if (indexed) {
        if (type == rwPRIMTYPETRILIST) count -= count % 3;
        if (type == rwPRIMTYPELINELIST) count -= count % 2;
    }
    _rwIm3DPoolStash *stash = &pool->stash;
    stash->pipeline = *slot;
    stash->primType = type;
    stash->indices = indices;
    stash->numIndices = count;
    submitting = TRUE;
    RwBool ok = RxPipelineExecute(*slot, stash, FALSE) != NULL;
    submitting = FALSE;
    stash->indices = NULL;
    return ok;
}

IMMEDIATE_ABI RwBool RwIm3DRenderIndexedPrimitive(RwPrimitiveType type,
                                                RwImVertexIndex *indices, RwInt32 count)
{
    if (count < 0 || (count && !indices)) return FALSE;
    return submit(type, indices, (RwUInt32)count, TRUE);
}

IMMEDIATE_ABI RwBool RwIm3DRenderPrimitive(RwPrimitiveType type)
{
    rwIm3DPool *pool = _rwIm3DGetPool();
    return submit(type, NULL, pool ? pool->numElements : 0, FALSE);
}

static RwBool submitSmall(RwPrimitiveType type, const RwInt32 *vertices, RwUInt32 count)
{
    rwIm3DPool *pool = _rwIm3DGetPool();
    if (!pool || !pool->elements) {
        report(E_RX_IM3DNOTACTIVE);
        return FALSE;
    }
    /* The packetless node consumes the indices synchronously. */
    RxVertexIndex indices[3];
    if (count > 3) return FALSE;
    for (RwUInt32 i = 0; i < count; ++i) {
        if ((RwUInt32)vertices[i] >= vertexCount) return FALSE;
        indices[i] = (RxVertexIndex)vertices[i];
    }
    RwBool result = submit(type, indices, count, TRUE);
    return result;
}

IMMEDIATE_ABI RwBool RwIm3DRenderTriangle(RwInt32 a, RwInt32 b, RwInt32 c)
{
    const RwInt32 vertices[] = {a, b, c};
    return submitSmall(rwPRIMTYPETRILIST, vertices, 3);
}

IMMEDIATE_ABI RwBool RwIm3DRenderLine(RwInt32 a, RwInt32 b)
{
    const RwInt32 vertices[] = {a, b};
    return submitSmall(rwPRIMTYPELINELIST, vertices, 2);
}
