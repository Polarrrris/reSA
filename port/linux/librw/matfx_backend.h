#pragma once
#include <rwcore.h>
#include <rpworld.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Bind before engine open; configuration must not retain the node.
 * The backend function must remain valid until after engine close. */
typedef RwBool (*LibrwMatFXConfigure)(RxPipelineNode *, RwBool atomic);
__attribute__((visibility("default"))) RwBool LibrwBindMatFXBackend(LibrwMatFXConfigure configure);
/* Backend implementation: call LibrwBindMatFXBackend(LibrwMatFXConfigureNode). */
RwBool LibrwMatFXConfigureNode(RxPipelineNode *, RwBool atomic);
#ifdef __cplusplus
}
#endif
