#pragma once
#include "matfx_backend.h"
#ifdef __cplusplus
extern "C" {
#endif
__attribute__((visibility("default"))) RxPipeline *LibrwMatFXAtomicPipeline(void);
__attribute__((visibility("default"))) RxPipeline *LibrwMatFXSectorPipeline(void);

#ifdef __cplusplus
}
#endif
