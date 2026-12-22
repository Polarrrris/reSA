#pragma once
#include <stdint.h>

// Borrowed plugin views; offsets point to the payload in the original clump.
typedef struct LibrwNode {
    int32_t id, index, flags;
} LibrwNode;

typedef struct LibrwHAnim {
    uint32_t offset, bytes, frame;
    int32_t id, count, flags, keySize;
    const LibrwNode *nodes;
} LibrwHAnim;

typedef struct LibrwSkin {
    uint32_t offset, bytes, geometry, vertices, bones, used, weights;
    const void *boneList, *indices, *values, *inverse;
} LibrwSkin;
