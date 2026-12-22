#pragma once
#include <rwcore.h>
#define MATH_ABI __attribute__((visibility("default")))
/* Legacy layout only: LibrwBindMath ignores these callbacks.
 * Tables, tolerances, allocator lifecycle and errors belong to the reader. */
typedef struct LibrwMathHost {
    RwMatrix *(*allocate)(void);
    void (*release)(RwMatrix *);
    RwReal (*root)(RwReal);
    RwReal (*inverseRoot)(RwReal);
    void (*error)(RwBool zeroLength);
    const RwInt32 *optimizations;
} LibrwMathHost;
RwReal ReaderRoot(RwReal value);
RwReal ReaderInverseRoot(RwReal value);
MATH_ABI void LibrwBindMath(const LibrwMathHost *host);
MATH_ABI void LibrwMatrixOverride(rwMatrixMultFn multiply);
MATH_ABI void LibrwVectorOverride(rwVectorMultFn point, rwVectorsMultFn points,
                                  rwVectorMultFn vector, rwVectorsMultFn vectors);
