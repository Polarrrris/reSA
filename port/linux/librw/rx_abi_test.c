#include "rx_abi.h"
#include <assert.h>
#include <string.h>

static int definitions, definitionsEnded, nodes, nodesEnded, bodies;
static int failDefinition, failNode, failConfig, failBody;
static RxPipeline *executing;

static RwBool definitionInit(RxNodeDefinition *def)
{
    assert(def->InputPipesCnt == 1);
    ++definitions;
    assert(!RxPipelineCreate());
    assert(!_rxPipelineClose());
    return !failDefinition;
}
static void definitionTerm(RxNodeDefinition *def)
{
    assert(def->InputPipesCnt == 0);
    ++definitionsEnded;
}
static RwBool nodeInit(RxPipelineNode *node)
{
    unsigned char *bytes = node->privateData;
    assert(bytes);
    for (unsigned i = 0; i < 32; ++i) assert(bytes[i] == 0);
    bytes[0] = 7;
    ++nodes;
    return !failNode;
}
static void nodeTerm(RxPipelineNode *node)
{
    assert(node->privateData && *(unsigned char *)node->privateData == 7);
    ++nodesEnded;
}
static RwBool configure(RxPipelineNode *node, RxPipeline *pipe)
{
    assert(pipe->locked);
    assert(RxPipelineFindNodeByIndex(pipe, 0) == node);
    assert(!RxPipelineLock(pipe));
    return !failConfig;
}
static RwBool body(RxPipelineNode *node, const RxPipelineNodeParam *params)
{
    assert(params->dataParam == &bodies && !params->heap);
    assert(RxPipelineFindNodeByIndex(executing, 0) == node);
    assert(!RxPipelineExecute(executing, NULL, FALSE));
    assert(!RxPipelineLock(executing));
    assert(!_rxPipelineClose());
    _rxPipelineDestroy(executing);
    assert(RxPipelineFindNodeByIndex(executing, 0) == node);
    ++bodies;
    return !failBody;
}
static RxNodeDefinition definition = {
    .name = "reader-terminal",
    .nodeMethods = {body, definitionInit, definitionTerm, nodeInit, nodeTerm, configure, NULL},
    .pipelineNodePrivateDataSize = 32,
    .editable = rxNODEDEFCONST
};
static RxPipeline *make(void)
{
    RxPipeline *p = RxPipelineCreate();
    RwUInt32 first = 99;
    assert(p && !p->locked);
    assert(!RxPipelineExecute(p, NULL, TRUE));
    assert(!RxLockedPipeAddFragment(p, &first, &definition, (RxNodeDefinition *)NULL));
    assert(RxPipelineLock(p) == p);
    assert(RxPipelineLock(p) == p);
    assert(!RxLockedPipeAddFragment(p, &first, &definition, &definition, (RxNodeDefinition *)NULL));
    assert(!p->numNodes && first == 99);
    assert(RxLockedPipeAddFragment(p, &first, &definition, (RxNodeDefinition *)NULL) == p);
    assert(first == 0 && p->numNodes == 1);
    assert(!RxLockedPipeAddFragment(p, NULL, &definition, (RxNodeDefinition *)NULL));
    return p;
}
void rxTest(void)
{
    RxPipeline foreign = {0};
    RxPipelineNode foreignNode = {0};
    RwInt32 index = 55;
    assert(!RxPipelineCreate());
    assert(!RxPipelineLock(&foreign));
    assert(!RxPipelineFindNodeByName(NULL, "reader-terminal", NULL, &index) && index == -1);
    _rxPipelineDestroy(&foreign);
    assert(_rxPipelineOpen());
    assert(!_rxPipelineOpen());
    RxPipeline *empty = RxPipelineCreate();
    assert(RxPipelineLock(empty) && RxLockedPipeUnlock(empty));
    assert(!RxPipelineExecute(empty, NULL, FALSE));
    _rxPipelineDestroy(empty);

    RxPipeline *a = make(), *b = make();
    RxPipelineNode *node = RxPipelineFindNodeByIndex(a, 0);
    assert(node && !RxPipelineFindNodeByIndex(a, 1));
    assert(RxPipelineFindNodeByName(a, "reader-terminal", NULL, &index) == node && index == 0);
    assert(!RxPipelineFindNodeByName(a, "missing", NULL, &index) && index == -1);
    assert(!RxPipelineFindNodeByName(a, "reader-terminal", node, NULL));
    assert(!RxPipelineFindNodeByName(a, "reader-terminal", &foreignNode, NULL));
    assert(RxLockedPipeUnlock(a) == a && definition.InputPipesCnt == 1);
    assert(!RxLockedPipeUnlock(a));
    assert(RxLockedPipeUnlock(b) == b && definition.InputPipesCnt == 2);
    assert(definitions == 1 && nodes == 2);
    executing = a;
    assert(RxPipelineExecute(a, &bodies, TRUE) == a && bodies == 1);
    failBody = 1;
    assert(!RxPipelineExecute(a, &bodies, FALSE) && bodies == 2);
    failBody = 0;
    assert(RxPipelineLock(a) == a && definition.InputPipesCnt == 1);
    assert(!node->privateData && nodesEnded == 1 && !definitionsEnded);
    _rxPipelineDestroy(a);
    assert(nodesEnded == 1);
    _rxPipelineDestroy(b);
    assert(definition.InputPipesCnt == 0 && nodesEnded == 2 && definitionsEnded == 1);

    a = make();
    int terms = definitionsEnded, nodeTerms = nodesEnded;
    failDefinition = 1;
    assert(!RxLockedPipeUnlock(a) && a->locked && !definition.InputPipesCnt);
    assert(definitionsEnded == terms && nodesEnded == nodeTerms && !a->nodes[0].privateData);
    failDefinition = 0;
    failNode = 1;
    assert(!RxLockedPipeUnlock(a) && a->locked && !definition.InputPipesCnt);
    assert(definitionsEnded == ++terms && nodesEnded == nodeTerms);
    failNode = 0;
    failConfig = 1;
    assert(!RxLockedPipeUnlock(a) && a->locked && !definition.InputPipesCnt);
    assert(definitionsEnded == ++terms && nodesEnded == ++nodeTerms);
    failConfig = 0;
    assert(RxLockedPipeUnlock(a) == a);
    assert(_rxPipelineClose());
    assert(!definition.InputPipesCnt && nodesEnded == ++nodeTerms && definitionsEnded == ++terms);
    assert(!RxPipelineCreate());
    assert(_rxPipelineClose() && _rxPipelineOpen());

    a = RxPipelineCreate();
    assert(RxPipelineLock(a));
    RxNodeDefinition unsupported = definition;
    unsupported.io.numOutputs = 1;
    assert(!RxLockedPipeAddFragment(a, NULL, &unsupported, (RxNodeDefinition *)NULL));
    unsupported.io.numOutputs = 0;
    unsupported.io.numClustersOfInterest = 1;
    assert(!RxLockedPipeAddFragment(a, NULL, &unsupported, (RxNodeDefinition *)NULL));
    assert(!a->numNodes);
    assert(_rxPipelineClose());
}
