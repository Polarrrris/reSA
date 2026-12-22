#pragma once
#include <rwcore.h>
#include <rphanim.h>
#define HIERARCHY_ABI __attribute__((visibility("default")))
typedef struct LibrwHierarchyHost {
    RpHAnimHierarchy *(*create)(void);
    void (*recycle)(RpHAnimHierarchy *);
    void *(*allocate)(RwUInt32);
    void (*release)(void *);
    RwLinkList *dirty;
} LibrwHierarchyHost;
HIERARCHY_ABI void LibrwBindHierarchies(const LibrwHierarchyHost *host);
