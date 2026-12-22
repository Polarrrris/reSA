#pragma once
#include <rwcore.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Bind before engine open; replacement is forbidden while skin pipes exist.
 * The backend configures instancing only and must preserve the render callback. */
typedef RwBool (*LibrwSkinConfigureNode)(RxPipelineNode *node);
__attribute__((visibility("default"))) RwBool LibrwBindSkinBackend(LibrwSkinConfigureNode configure);
/* Implemented by the OpenGL backend, passed to the binder by device setup. */
RwBool LibrwSkinConfigureOpenGLNode(RxPipelineNode *node);
#ifdef __cplusplus
}
#endif
