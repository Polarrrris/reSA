#pragma once
#include <stddef.h>
#include <rwcore.h>
#include <rtanim.h>
#include <rtslerp.h>

/* Deprecated compatibility interface: the reader ignores this table.
 * Scheme registration/lookup need no binding.
 * Keep allocator services alive until the last destructor. Rebinding while
 * objects exist is not supported. AnimOpen must not reset registered schemes. */
typedef struct LibrwAnimationHost {
    void *(*allocate)(size_t);
    void (*release)(void *);
    RwMatrix *(*createMatrix)(void);
    void (*destroyMatrix)(RwMatrix *);
    RwMatrix *(*invertMatrix)(RwMatrix *, const RwMatrix *);
    RwMatrix *(*transformMatrix)(RwMatrix *, const RwMatrix *, RwOpCombineType);
    const RwMatrix *(*queryRotate)(const RwMatrix *, RwV3d *, RwReal *, RwV3d *);
    RwMatrix *(*rotateMatrix)(RwMatrix *, const RwV3d *, RwReal, RwOpCombineType);
} LibrwAnimationHost;
#ifdef __cplusplus
extern "C" {
#endif
__attribute__((visibility("default"))) void LibrwBindAnimation(const LibrwAnimationHost *host);
RwBool LibrwRegisterUVSchemes(void);
/* Reset only at host plugin close, never when binding or unbinding services. */
__attribute__((visibility("default"))) void LibrwResetAnimationSchemes(void);
#ifdef __cplusplus
}
#endif
