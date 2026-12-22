#pragma once
#include "rig.h"

// All offsets are relative to the CLUMP header. The CPU reader owns every
// array until the callback returns. Frame records match the PC wire layout.
struct LibrwFrame {
    float matrix[12];
    int32_t parent;
    uint32_t data;
};
struct LibrwGeometry {
    uint32_t geometryData, geometryEnd, vertices, triangles, uvSets;
    const void *colors, *uv[8], *faces, *sphere, *positions, *normals;
};
struct LibrwAtomic {
    uint32_t offset, frame, geometry, flags;
};
// Sparse payloads in stream order. Empty names and zero IDs are present records.
struct LibrwNodeName {
    uint32_t offset, bytes;
    const char *value;
};
struct LibrwPipelineID {
    uint32_t offset, atomic, value;
};
struct LibrwScene {
    uint32_t frameData, frameCount, geometryCount, atomicCount;
    const LibrwFrame *frames;
    const LibrwGeometry *geometries;
    const LibrwAtomic *atomics;
    uint32_t hierarchyCount, skinCount, collisionOffset;
    const LibrwHAnim *hierarchies;
    const LibrwSkin *skins;
    uint32_t nameCount, pipelineCount;
    const LibrwNodeName *names;
    const LibrwPipelineID *pipelines;
};
using SceneUpload = bool (*)(void *, const LibrwScene &);
extern "C" __attribute__((visibility("default"))) int LibrwReadClump(const uint8_t *data, uint32_t length,
                                                                   void *context, SceneUpload upload);
// Require a new symbol before reading the plugin tail, even with an older DSO on the search path.
extern "C" __attribute__((visibility("default"))) int LibrwReadClumpPlugins(
    const uint8_t *data, uint32_t length, void *context, SceneUpload upload, bool extended);
// 1: imported, 0: unsupported (use PC path), -1: malformed or import failed.
extern "C" __attribute__((visibility("default"))) int LibrwReadStaticClump(const uint8_t *data, uint32_t length,
                                                                         void *context, SceneUpload upload);
